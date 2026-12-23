// MIT License
//
// Copyright (c) 2018-2026 Jakub Melka and Contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#include "pdfupdatechecker.h"

#include <QtTest>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QTcpServer>
#include <QTcpSocket>
#include <QJsonArray>
#include <QJsonObject>
#include <QPushButton>
#include <QApplication>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QLabel>
#include <QCheckBox>
#include <QTextBrowser>
#include <QCryptographicHash>

using namespace pdfviewer;

/// Simple HTTP server, which plays GitHub (API and the download of the assets)
class UpdateTestHttpServer : public QObject
{
public:
    struct Response
    {
        int status = 200;
        QByteArray contentType = "application/json";
        QByteArray body;
    };

    explicit UpdateTestHttpServer(QObject* parent = nullptr) :
        QObject(parent)
    {
        m_server.listen(QHostAddress::LocalHost, 0);
        connect(&m_server, &QTcpServer::newConnection, this, &UpdateTestHttpServer::onNewConnection);
    }

    bool isListening() const { return m_server.isListening(); }
    QString url(const QString& path) const { return QStringLiteral("http://127.0.0.1:%1%2").arg(m_server.serverPort()).arg(path); }
    void setResponse(const QString& path, Response response) { m_responses[path] = std::move(response); }
    int requestCount(const QString& path) const { return m_requestCounts.value(path, 0); }
    QByteArray lastUserAgent() const { return m_lastUserAgent; }

private:
    void onNewConnection()
    {
        while (QTcpSocket* socket = m_server.nextPendingConnection())
        {
            connect(socket, &QTcpSocket::readyRead, this, [this, socket]()
            {
                m_buffers[socket] += socket->readAll();
                const int headerEnd = m_buffers[socket].indexOf("\r\n\r\n");
                if (headerEnd == -1)
                {
                    return;
                }

                const QByteArray header = m_buffers.take(socket).left(headerEnd);
                const QList<QByteArray> lines = header.split('\n');
                const QList<QByteArray> parts = lines.value(0).split(' ');
                const QString path = parts.size() > 1 ? QString::fromLatin1(parts[1]) : QString();
                ++m_requestCounts[path];
                for (const QByteArray& line : lines)
                {
                    if (line.toLower().startsWith("user-agent:"))
                    {
                        m_lastUserAgent = line.mid(11).trimmed();
                    }
                }

                const Response response = m_responses.value(path, Response{ 404, "application/json", "{\"message\":\"Not Found\"}" });
                QByteArray data = "HTTP/1.1 " + QByteArray::number(response.status) + " Status\r\n";
                data += "Content-Type: " + response.contentType + "\r\n";
                data += "Content-Length: " + QByteArray::number(response.body.size()) + "\r\n";
                data += "Connection: close\r\n\r\n";
                data += response.body;
                socket->write(data);
                socket->disconnectFromHost();
            });
            connect(socket, &QTcpSocket::disconnected, this, [this, socket]()
            {
                m_buffers.remove(socket);
                socket->deleteLater();
            });
        }
    }

    QTcpServer m_server;
    QHash<QString, Response> m_responses;
    QHash<QString, int> m_requestCounts;
    QHash<QTcpSocket*, QByteArray> m_buffers;
    QByteArray m_lastUserAgent;
};

class UpdateCheckerTest : public QObject
{
    Q_OBJECT

    static constexpr const char* GITHUB_INSTALLER_URL = "https://github.com/al-zap/pdf4qt/releases/download/build-5/PDF4QT-Setup-1.7.0.0.exe";

private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();

    void test_parseBuildNumber();
    void test_parseRelease();
    void test_parseRelease_invalid();
    void test_automaticCheckDue();
    void test_installerArguments();
    void test_check();
    void test_check_errors();
    void test_download();
    void test_download_damaged();
    void test_notifier_automaticAndSkip();
    void test_notifier_manualUpToDate();
    void test_notifier_manualError();
    void test_notifier_install();
    void test_notifier_installCancelledByUser();
    void test_notifier_downloadError();
    void test_notifier_automaticCheckSetting();

private:
    static QJsonObject createRelease(int build, const QString& installerUrl, const QByteArray& installer, bool withDigest);
    void publish(int build, bool withDigest = true, const QByteArray& installer = QByteArray());
    static QString getSettingsFileName();

    UpdateTestHttpServer* m_server = nullptr;
    QTemporaryDir m_settingsDir;
    QByteArray m_installer;
};

void UpdateCheckerTest::initTestCase()
{
    // Settings of the test never go into the profile of the user
    QVERIFY(m_settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
    QCoreApplication::setOrganizationName(QStringLiteral("PDF4QT-UnitTests"));
    QCoreApplication::setApplicationName(QStringLiteral("UpdateCheckerTest"));

    m_server = new UpdateTestHttpServer(this);
    QVERIFY(m_server->isListening());
    qputenv("PDF4QT_UPDATE_URL", m_server->url(QStringLiteral("/repos/al-zap/pdf4qt/releases/latest")).toUtf8());

    m_installer.reserve(300000);
    for (int i = 0; i < 300000; ++i)
    {
        m_installer.append(char((i * 31 + i / 7) & 0xFF));
    }
}

void UpdateCheckerTest::cleanupTestCase()
{
    qunsetenv("PDF4QT_UPDATE_URL");
}

void UpdateCheckerTest::init()
{
    QSettings settings(getSettingsFileName(), QSettings::IniFormat);
    settings.clear();
    settings.sync();
}

QString UpdateCheckerTest::getSettingsFileName()
{
    // The same file as QSettings(IniFormat, UserScope, organization, application) of the notifier
    return QSettings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName()).fileName();
}

QJsonObject UpdateCheckerTest::createRelease(int build, const QString& installerUrl, const QByteArray& installer, bool withDigest)
{
    QJsonObject installerAsset;
    installerAsset["name"] = QStringLiteral("PDF4QT-Setup-1.7.0.0.exe");
    installerAsset["browser_download_url"] = installerUrl;
    installerAsset["size"] = qint64(installer.size());
    if (withDigest)
    {
        installerAsset["digest"] = QStringLiteral("sha256:%1").arg(QString::fromLatin1(QCryptographicHash::hash(installer, QCryptographicHash::Sha256).toHex()));
    }

    QJsonObject archiveAsset;
    archiveAsset["name"] = QStringLiteral("PDF4QT-Windows-1.7.0.0.zip");
    archiveAsset["browser_download_url"] = QStringLiteral("https://example.invalid/archive.zip");
    archiveAsset["size"] = 1000;

    QJsonObject release;
    release["tag_name"] = QStringLiteral("build-%1").arg(build);
    release["name"] = QStringLiteral("Build %1 (2026-12-06)").arg(build);
    release["draft"] = false;
    release["prerelease"] = false;
    release["body"] = QStringLiteral("## Changes\n\n- Update notice (#60)\n");
    release["target_commitish"] = QStringLiteral("3d71b7f0000000000000000000000000000000aa");
    release["published_at"] = QStringLiteral("2026-12-06T03:41:25Z");
    release["html_url"] = QStringLiteral("https://github.com/al-zap/pdf4qt/releases/tag/build-%1").arg(build);
    release["assets"] = QJsonArray({ archiveAsset, installerAsset });
    return release;
}

void UpdateCheckerTest::publish(int build, bool withDigest, const QByteArray& installer)
{
    const QByteArray data = installer.isNull() ? m_installer : installer;
    const QString path = QStringLiteral("/download/build-%1/PDF4QT-Setup-1.7.0.0.exe").arg(build);
    const QJsonObject release = createRelease(build, m_server->url(path), m_installer, withDigest);
    m_server->setResponse(QStringLiteral("/repos/al-zap/pdf4qt/releases/latest"), { 200, "application/json", QJsonDocument(release).toJson() });
    m_server->setResponse(path, { 200, "application/octet-stream", data });
}

void UpdateCheckerTest::test_parseBuildNumber()
{
    QCOMPARE(PDFUpdateChecker::parseBuildNumber("build-1"), 1);
    QCOMPARE(PDFUpdateChecker::parseBuildNumber("build-412"), 412);
    QCOMPARE(PDFUpdateChecker::parseBuildNumber("build-0"), 0);
    QCOMPARE(PDFUpdateChecker::parseBuildNumber("v1.7.0"), 0);
    QCOMPARE(PDFUpdateChecker::parseBuildNumber("build-12a"), 0);
    QCOMPARE(PDFUpdateChecker::parseBuildNumber("xbuild-12"), 0);
    QCOMPARE(PDFUpdateChecker::parseBuildNumber("build-12345678901"), 0);
    QCOMPARE(PDFUpdateChecker::parseBuildNumber(QString()), 0);
}

void UpdateCheckerTest::test_parseRelease()
{
    const QJsonObject release = createRelease(57, "https://github.com/al-zap/pdf4qt/releases/download/build-57/PDF4QT-Setup-1.7.0.0.exe", m_installer, true);
    QString errorMessage;
    std::optional<PDFUpdateInfo> info = PDFUpdateChecker::parseRelease(QJsonDocument(release).toJson(), &errorMessage);
    QVERIFY2(info.has_value(), qPrintable(errorMessage));
    QCOMPARE(info->buildNumber, 57);
    QCOMPARE(info->tagName, QStringLiteral("build-57"));
    QCOMPARE(info->name, QStringLiteral("Build 57 (2026-12-06)"));
    QVERIFY(info->notes.contains("Update notice"));
    QCOMPARE(info->installerName, QStringLiteral("PDF4QT-Setup-1.7.0.0.exe"));
    QCOMPARE(info->installerUrl, QUrl("https://github.com/al-zap/pdf4qt/releases/download/build-57/PDF4QT-Setup-1.7.0.0.exe"));
    QCOMPARE(info->installerSize, qint64(m_installer.size()));
    QCOMPARE(info->installerSha256, QCryptographicHash::hash(m_installer, QCryptographicHash::Sha256));
    QCOMPARE(info->publishedAt, QDateTime(QDate(2026, 12, 6), QTime(3, 41, 25), QTimeZone::UTC));
    QCOMPARE(info->pageUrl, QUrl("https://github.com/al-zap/pdf4qt/releases/tag/build-57"));

    info = PDFUpdateChecker::parseRelease(QJsonDocument(createRelease(58, GITHUB_INSTALLER_URL, m_installer, true)).toJson(), &errorMessage);
    QVERIFY(info.has_value());

    PDFUpdateChecker checker(56);
    QVERIFY(checker.isNewer(*info));
    PDFUpdateChecker sameChecker(58);
    QVERIFY(!sameChecker.isNewer(*info));
    PDFUpdateChecker localChecker(0);
    QVERIFY(localChecker.isNewer(*info));
}

void UpdateCheckerTest::test_parseRelease_invalid()
{
    QString errorMessage;
    QVERIFY(!PDFUpdateChecker::parseRelease("garbage", &errorMessage));
    QVERIFY(!errorMessage.isEmpty());
    QVERIFY(!PDFUpdateChecker::parseRelease("[1, 2]", &errorMessage));

    // Not a build of the daily build
    QJsonObject release = createRelease(5, GITHUB_INSTALLER_URL, m_installer, true);
    release["tag_name"] = QStringLiteral("v1.7.0");
    QVERIFY(!PDFUpdateChecker::parseRelease(QJsonDocument(release).toJson(), &errorMessage));
    QVERIFY(errorMessage.contains("v1.7.0"));

    // Draft
    release = createRelease(5, GITHUB_INSTALLER_URL, m_installer, true);
    release["draft"] = true;
    QVERIFY(!PDFUpdateChecker::parseRelease(QJsonDocument(release).toJson(), &errorMessage));

    // No installer, only the archive
    release = createRelease(5, GITHUB_INSTALLER_URL, m_installer, true);
    QJsonArray assets = release["assets"].toArray();
    assets.removeLast();
    release["assets"] = assets;
    QVERIFY(!PDFUpdateChecker::parseRelease(QJsonDocument(release).toJson(), &errorMessage));
    QVERIFY(errorMessage.contains("installer"));

    // Name of the installer with a path, or an empty asset, is never used
    for (const QString& name : { QStringLiteral("../PDF4QT-Setup-1.exe"), QStringLiteral("PDF4QT-Setup-1.exe.bat"), QStringLiteral("other.exe") })
    {
        release = createRelease(5, GITHUB_INSTALLER_URL, m_installer, true);
        assets = release["assets"].toArray();
        QJsonObject asset = assets.last().toObject();
        asset["name"] = name;
        assets.replace(assets.size() - 1, asset);
        release["assets"] = assets;
        QVERIFY2(!PDFUpdateChecker::parseRelease(QJsonDocument(release).toJson(), &errorMessage), qPrintable(name));
    }

    release = createRelease(5, GITHUB_INSTALLER_URL, QByteArray(), true);
    QVERIFY(!PDFUpdateChecker::parseRelease(QJsonDocument(release).toJson(), &errorMessage));

    // An installer, which can't be verified, is refused
    release = createRelease(5, GITHUB_INSTALLER_URL, m_installer, false);
    QVERIFY(!PDFUpdateChecker::parseRelease(QJsonDocument(release).toJson(), &errorMessage));
    QVERIFY2(errorMessage.contains("checksum"), qPrintable(errorMessage));

    // Only installers stored on GitHub
    for (const QString url : { "https://example.com/a.exe", "http://github.com/a.exe", "https://github.com.example.com/a.exe", "file:///a.exe", "" })
    {
        release = createRelease(5, url, m_installer, true);
        QVERIFY2(!PDFUpdateChecker::parseRelease(QJsonDocument(release).toJson(), &errorMessage), qPrintable(url));
    }

    // Only installers of the releases of the repository of the updates, not of another repository on GitHub
    for (const QString url : { "https://github.com/someone/pdf4qt/releases/download/build-5/PDF4QT-Setup-1.7.0.0.exe",
                               "https://github.com/al-zap/pdf4qt-other/releases/download/build-5/PDF4QT-Setup-1.7.0.0.exe",
                               "https://github.com/al-zap/pdf4qt/raw/master/PDF4QT-Setup-1.7.0.0.exe" })
    {
        release = createRelease(5, url, m_installer, true);
        QVERIFY2(!PDFUpdateChecker::parseRelease(QJsonDocument(release).toJson(), &errorMessage), qPrintable(url));
        QVERIFY2(errorMessage.contains("not a release"), qPrintable(errorMessage));
    }

    // The owner and the repository are compared without the case, as GitHub does
    release = createRelease(5, "https://github.com/Al-Zap/PDF4QT/releases/download/build-5/PDF4QT-Setup-1.7.0.0.exe", m_installer, true);
    QVERIFY(PDFUpdateChecker::parseRelease(QJsonDocument(release).toJson(), &errorMessage).has_value());

    // A foreign page is not opened
    release = createRelease(5, GITHUB_INSTALLER_URL, m_installer, true);
    release["html_url"] = QStringLiteral("https://example.com/download");
    const std::optional<PDFUpdateInfo> info = PDFUpdateChecker::parseRelease(QJsonDocument(release).toJson(), &errorMessage);
    QVERIFY(info.has_value());
    QVERIFY(info->pageUrl.isEmpty());

    // The address of the releases can be replaced only by an address of this computer
    const QByteArray testUrl = qgetenv("PDF4QT_UPDATE_URL");
    qputenv("PDF4QT_UPDATE_URL", "https://example.com/latest");
    QCOMPARE(PDFUpdateChecker::getLatestReleaseUrl().host(), QStringLiteral("api.github.com"));
    QVERIFY(!PDFUpdateChecker::isTrustedUrl(QUrl("http://127.0.0.1/a.exe")));
    qputenv("PDF4QT_UPDATE_URL", testUrl);
}

void UpdateCheckerTest::test_automaticCheckDue()
{
    QSettings settings(getSettingsFileName(), QSettings::IniFormat);
    const QDateTime now(QDate(2026, 12, 6), QTime(12, 0), QTimeZone::UTC);

    // Builds made outside of the CI never check by themselves
    QVERIFY(!PDFUpdateChecker::isAutomaticCheckDue(settings, 0, now));

    // Never checked
    QVERIFY(PDFUpdateChecker::isAutomaticCheckEnabled(settings));
    QVERIFY(PDFUpdateChecker::isAutomaticCheckDue(settings, 50, now));

    PDFUpdateChecker::setLastCheck(settings, now.addSecs(-3600));
    QVERIFY(!PDFUpdateChecker::isAutomaticCheckDue(settings, 50, now));

    PDFUpdateChecker::setLastCheck(settings, now.addSecs(-21 * 3600));
    QVERIFY(PDFUpdateChecker::isAutomaticCheckDue(settings, 50, now));

    // Clock moved back
    PDFUpdateChecker::setLastCheck(settings, now.addDays(3));
    QVERIFY(PDFUpdateChecker::isAutomaticCheckDue(settings, 50, now));

    PDFUpdateChecker::setAutomaticCheckEnabled(settings, false);
    QVERIFY(!PDFUpdateChecker::isAutomaticCheckDue(settings, 50, now));
    QVERIFY(!PDFUpdateChecker::isAutomaticCheckEnabled(settings));

    QCOMPARE(PDFUpdateChecker::getSkippedBuild(settings), 0);
    PDFUpdateChecker::setSkippedBuild(settings, 61);
    QCOMPARE(PDFUpdateChecker::getSkippedBuild(settings), 61);
}

void UpdateCheckerTest::test_installerArguments()
{
    // The installer (installer/pdf4qt.iss) shows only its progress and starts the editor again
    const QStringList arguments = PDFUpdateChecker::getInstallerArguments();
    QVERIFY(arguments.contains("/SILENT"));
    QVERIFY(arguments.contains("/RELAUNCH"));
    QVERIFY(arguments.contains("/SUPPRESSMSGBOXES"));
    QVERIFY(!arguments.contains("/VERYSILENT"));

    QFile script(QFINDTESTDATA("../installer/pdf4qt.iss"));
    if (script.open(QFile::ReadOnly))
    {
        const QByteArray text = script.readAll();
        QVERIFY(text.contains("Check: IsRelaunchRequested"));
        QVERIFY(text.contains("'/RELAUNCH'"));
    }
}

void UpdateCheckerTest::test_check()
{
    publish(64);

    PDFUpdateChecker checker(60);
    QSignalSpy spy(&checker, &PDFUpdateChecker::checkFinished);
    checker.check();
    QVERIFY(checker.isBusy());
    QVERIFY(spy.wait(10000));
    QCOMPARE(spy.count(), 1);
    QVERIFY2(spy.at(0).at(0).toBool(), qPrintable(spy.at(0).at(1).toString()));
    QVERIFY(!checker.isBusy());
    QVERIFY(checker.getLatestInfo().has_value());
    QCOMPARE(checker.getLatestInfo()->buildNumber, 64);
    QVERIFY(checker.isNewer(*checker.getLatestInfo()));
    QVERIFY(m_server->lastUserAgent().startsWith("PDF4QT/"));
    QVERIFY(m_server->lastUserAgent().contains("build 60"));

    PDFUpdateChecker newestChecker(64);
    QSignalSpy newestSpy(&newestChecker, &PDFUpdateChecker::checkFinished);
    newestChecker.check();
    QVERIFY(newestSpy.wait(10000));
    QVERIFY(newestSpy.at(0).at(0).toBool());
    QVERIFY(!newestChecker.isNewer(*newestChecker.getLatestInfo()));
}

void UpdateCheckerTest::test_check_errors()
{
    const QString path = QStringLiteral("/repos/al-zap/pdf4qt/releases/latest");
    auto check = [](QString* errorMessage)
    {
        PDFUpdateChecker checker(60);
        QSignalSpy spy(&checker, &PDFUpdateChecker::checkFinished);
        checker.check();
        if (!spy.wait(10000) || spy.count() != 1)
        {
            *errorMessage = QStringLiteral("no answer");
            return true;
        }
        *errorMessage = spy.at(0).at(1).toString();
        return spy.at(0).at(0).toBool() || checker.getLatestInfo().has_value();
    };

    QString errorMessage;

    // No release yet
    m_server->setResponse(path, { 404, "application/json", "{\"message\":\"Not Found\"}" });
    QVERIFY(!check(&errorMessage));
    QVERIFY2(errorMessage.contains("No build"), qPrintable(errorMessage));

    // Rate limit of the GitHub API
    m_server->setResponse(path, { 403, "application/json", "{\"message\":\"API rate limit exceeded\"}" });
    QVERIFY(!check(&errorMessage));
    QVERIFY2(errorMessage.contains("hour"), qPrintable(errorMessage));

    m_server->setResponse(path, { 200, "text/html", "<html>captive portal</html>" });
    QVERIFY(!check(&errorMessage));
    QVERIFY(!errorMessage.isEmpty());

    // Server, which does not listen
    {
        QTcpServer closedServer;
        QVERIFY(closedServer.listen(QHostAddress::LocalHost, 0));
        const quint16 port = closedServer.serverPort();
        closedServer.close();
        qputenv("PDF4QT_UPDATE_URL", QStringLiteral("http://127.0.0.1:%1/latest").arg(port).toUtf8());
        QVERIFY(!check(&errorMessage));
        QVERIFY(!errorMessage.isEmpty());
        qputenv("PDF4QT_UPDATE_URL", m_server->url(path).toUtf8());
    }
}

void UpdateCheckerTest::test_download()
{
    publish(65);
    PDFUpdateChecker checker(60);
    QSignalSpy checkSpy(&checker, &PDFUpdateChecker::checkFinished);
    checker.check();
    QVERIFY(checkSpy.wait(10000));
    QVERIFY(checker.getLatestInfo().has_value());

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString downloadDirectory = directory.filePath("update");

    QSignalSpy progressSpy(&checker, &PDFUpdateChecker::downloadProgress);
    QSignalSpy spy(&checker, &PDFUpdateChecker::downloadFinished);
    checker.download(*checker.getLatestInfo(), downloadDirectory);
    QVERIFY(spy.wait(10000));
    const QString fileName = spy.at(0).at(0).toString();
    QVERIFY2(!fileName.isEmpty(), qPrintable(spy.at(0).at(1).toString()));
    QCOMPARE(QFileInfo(fileName).fileName(), QStringLiteral("PDF4QT-Setup-1.7.0.0.exe"));
    QCOMPARE(QFileInfo(fileName).absolutePath(), QDir(downloadDirectory).absolutePath());
    QVERIFY(!progressSpy.isEmpty());
    QCOMPARE(progressSpy.last().at(1).toLongLong(), qint64(m_installer.size()));

    QFile file(fileName);
    QVERIFY(file.open(QFile::ReadOnly));
    QCOMPARE(file.readAll(), m_installer);
    file.close();
    QVERIFY(!QFile::exists(fileName + ".part"));

    // A second download replaces the previous file
    QSignalSpy secondSpy(&checker, &PDFUpdateChecker::downloadFinished);
    checker.download(*checker.getLatestInfo(), downloadDirectory);
    QVERIFY(secondSpy.wait(10000));
    QCOMPARE(secondSpy.at(0).at(0).toString(), fileName);
    QCOMPARE(QDir(downloadDirectory).entryList(QDir::Files), QStringList({ "PDF4QT-Setup-1.7.0.0.exe" }));
}

void UpdateCheckerTest::test_download_damaged()
{
    QTemporaryDir directory;
    QVERIFY(directory.isValid());

    auto download = [&](const QByteArray& served, bool withDigest, QString* errorMessage)
    {
        publish(66, withDigest, served);
        PDFUpdateChecker checker(60);
        QSignalSpy checkSpy(&checker, &PDFUpdateChecker::checkFinished);
        checker.check();
        if (!checkSpy.wait(10000) || !checker.getLatestInfo())
        {
            *errorMessage = QStringLiteral("check failed");
            return QStringLiteral("check failed");
        }
        QSignalSpy spy(&checker, &PDFUpdateChecker::downloadFinished);
        checker.download(*checker.getLatestInfo(), directory.path());
        if (!spy.wait(10000))
        {
            *errorMessage = QStringLiteral("timeout");
            return QStringLiteral("timeout");
        }
        *errorMessage = spy.at(0).at(1).toString();
        return spy.at(0).at(0).toString();
    };

    QString errorMessage;

    // Same size, other content: the digest of GitHub differs
    QByteArray changed = m_installer;
    changed[1000] = char(changed[1000] ^ 0x55);
    QVERIFY(download(changed, true, &errorMessage).isEmpty());
    QVERIFY2(errorMessage.contains("damaged"), qPrintable(errorMessage));
    QVERIFY(QDir(directory.path()).entryList(QDir::Files).isEmpty());

    QVERIFY(download(m_installer.left(1000), true, &errorMessage).isEmpty());
    QVERIFY2(errorMessage.contains("incomplete"), qPrintable(errorMessage));
    QVERIFY(QDir(directory.path()).entryList(QDir::Files).isEmpty());

    QVERIFY(download(m_installer + QByteArray(5000, 'x'), true, &errorMessage).isEmpty());
    QVERIFY2(errorMessage.contains("larger"), qPrintable(errorMessage));
    QVERIFY(QDir(directory.path()).entryList(QDir::Files).isEmpty());

    // Missing file
    publish(67);
    m_server->setResponse(QStringLiteral("/download/build-67/PDF4QT-Setup-1.7.0.0.exe"), { 404, "text/html", "missing" });
    PDFUpdateChecker checker(60);
    QSignalSpy checkSpy(&checker, &PDFUpdateChecker::checkFinished);
    checker.check();
    QVERIFY(checkSpy.wait(10000));
    QSignalSpy spy(&checker, &PDFUpdateChecker::downloadFinished);
    checker.download(*checker.getLatestInfo(), directory.path());
    QVERIFY(spy.wait(10000));
    QVERIFY(spy.at(0).at(0).toString().isEmpty());
    QVERIFY(QDir(directory.path()).entryList(QDir::Files).isEmpty());
}

void UpdateCheckerTest::test_notifier_automaticAndSkip()
{
    publish(70);
    QWidget window;
    window.show();

    {
        PDFUpdateNotifier notifier(&window, 69);
        QStringList messages;
        notifier.setMessageHandler([&](const QString& text, bool) { messages << text; });
        QSignalSpy finishedSpy(&notifier, &PDFUpdateNotifier::finished);
        notifier.checkOnStartup(0);
        QTRY_VERIFY_WITH_TIMEOUT(notifier.getDialog() != nullptr, 10000);
        QVERIFY(messages.isEmpty());

        PDFUpdateDialog* dialog = notifier.getDialog();
        QVERIFY(dialog->isVisible());
        QVERIFY(!dialog->isModal());
        QVERIFY(dialog->findChild<QLabel*>("headerLabel")->text().contains("70"));
        QVERIFY(dialog->findChild<QLabel*>("headerLabel")->text().contains("69"));
        QVERIFY(dialog->findChild<QTextBrowser*>("notesBrowser")->toPlainText().contains("Update notice"));

        dialog->getSkipButton()->click();
        QTRY_COMPARE(finishedSpy.count(), 1);
        QTRY_VERIFY(notifier.getDialog() == nullptr);
    }

    QSettings settings(getSettingsFileName(), QSettings::IniFormat);
    QCOMPARE(PDFUpdateChecker::getSkippedBuild(settings), 70);
    QVERIFY(PDFUpdateChecker::isAutomaticCheckEnabled(settings));

    // The automatic check ran today, it does not run again
    QVERIFY(!PDFUpdateChecker::isAutomaticCheckDue(settings, 69, QDateTime::currentDateTimeUtc()));

    // The skipped build is not offered again by the automatic check...
    PDFUpdateChecker::setLastCheck(settings, QDateTime());
    settings.sync();
    {
        PDFUpdateNotifier notifier(&window, 69);
        QSignalSpy finishedSpy(&notifier, &PDFUpdateNotifier::finished);
        notifier.checkOnStartup(0);
        QVERIFY(finishedSpy.wait(10000));
        QVERIFY(notifier.getDialog() == nullptr);
    }

    // ...but a newer build is
    publish(71);
    PDFUpdateChecker::setLastCheck(settings, QDateTime());
    settings.sync();
    {
        PDFUpdateNotifier notifier(&window, 69);
        notifier.checkOnStartup(0);
        QTRY_VERIFY_WITH_TIMEOUT(notifier.getDialog() != nullptr, 10000);
        notifier.getDialog()->getLaterButton()->click();
        QTRY_VERIFY(notifier.getDialog() == nullptr);
    }
    settings.sync();
    QCOMPARE(PDFUpdateChecker::getSkippedBuild(settings), 70);

    // The user always sees the skipped build
    publish(70);
    {
        PDFUpdateNotifier notifier(&window, 69);
        notifier.checkNow();
        QTRY_VERIFY_WITH_TIMEOUT(notifier.getDialog() != nullptr, 10000);
        notifier.getDialog()->getLaterButton()->click();
        QTRY_VERIFY(notifier.getDialog() == nullptr);
    }

    // Local builds never check by themselves
    PDFUpdateChecker::setLastCheck(settings, QDateTime());
    settings.sync();
    {
        PDFUpdateNotifier notifier(&window, 0);
        notifier.checkOnStartup(0);
        QTest::qWait(300);
        QVERIFY(notifier.getDialog() == nullptr);
        QVERIFY(!notifier.getChecker()->isBusy());
    }
}

void UpdateCheckerTest::test_notifier_manualUpToDate()
{
    publish(72);
    QWidget window;
    window.show();
    PDFUpdateNotifier notifier(&window, 72);
    QStringList messages;
    bool errorShown = false;
    notifier.setMessageHandler([&](const QString& text, bool isError) { messages << text; errorShown = errorShown || isError; });
    QSignalSpy finishedSpy(&notifier, &PDFUpdateNotifier::finished);
    notifier.checkNow();
    QVERIFY(finishedSpy.wait(10000));
    QCOMPARE(messages.size(), 1);
    QVERIFY(!errorShown);
    QVERIFY2(messages.front().contains("latest build") && messages.front().contains("72"), qPrintable(messages.front()));
    QVERIFY(notifier.getDialog() == nullptr);
}

void UpdateCheckerTest::test_notifier_manualError()
{
    m_server->setResponse(QStringLiteral("/repos/al-zap/pdf4qt/releases/latest"), { 500, "text/html", "error" });
    QWidget window;
    window.show();

    // The user is told about the error...
    {
        PDFUpdateNotifier notifier(&window, 50);
        QStringList messages;
        bool errorShown = false;
        notifier.setMessageHandler([&](const QString& text, bool isError) { messages << text; errorShown = isError; });
        QSignalSpy finishedSpy(&notifier, &PDFUpdateNotifier::finished);
        notifier.checkNow();
        QVERIFY(finishedSpy.wait(10000));
        QCOMPARE(messages.size(), 1);
        QVERIFY(errorShown);
    }

    // ...the automatic check stays quiet
    {
        PDFUpdateNotifier notifier(&window, 50);
        QStringList messages;
        notifier.setMessageHandler([&](const QString& text, bool) { messages << text; });
        QSignalSpy finishedSpy(&notifier, &PDFUpdateNotifier::finished);
        notifier.checkOnStartup(0);
        QVERIFY(finishedSpy.wait(10000));
        QVERIFY(messages.isEmpty());
    }
}

void UpdateCheckerTest::test_notifier_install()
{
    publish(73);
    QWidget window;
    window.show();
    PDFUpdateNotifier notifier(&window, 60);
    notifier.setInstallerSupported(true);

    QStringList messages;
    QString launchedProgram;
    QStringList launchedArguments;
    bool closed = false;
    bool quit = false;
    notifier.setMessageHandler([&](const QString& text, bool) { messages << text; });
    notifier.setApplicationCloser([&]() { closed = true; return true; });
    bool closedBeforeLaunch = false;
    notifier.setInstallerLauncher([&](const QString& program, const QStringList& arguments)
    {
        // The application is closed before the installer starts
        closedBeforeLaunch = closed;
        launchedProgram = program;
        launchedArguments = arguments;
        return true;
    });
    notifier.setApplicationQuitter([&]() { quit = !launchedProgram.isEmpty(); });

    notifier.checkNow();
    QTRY_VERIFY_WITH_TIMEOUT(notifier.getDialog() != nullptr, 10000);
    QCOMPARE(notifier.getDialog()->getInstallButton()->text(), QStringLiteral("Install Now"));
    notifier.getDialog()->getInstallButton()->click();
    QTRY_VERIFY_WITH_TIMEOUT(quit, 10000);

    QVERIFY(messages.isEmpty());
    QVERIFY(closedBeforeLaunch);
    QCOMPARE(launchedArguments, PDFUpdateChecker::getInstallerArguments());
    QFile installer(launchedProgram);
    QVERIFY(installer.open(QFile::ReadOnly));
    QCOMPARE(installer.readAll(), m_installer);
    installer.close();
    QFile::remove(launchedProgram);
    QTRY_VERIFY(notifier.getDialog() == nullptr);
}

void UpdateCheckerTest::test_notifier_installCancelledByUser()
{
    publish(74);
    QWidget window;
    window.show();
    PDFUpdateNotifier notifier(&window, 60);
    notifier.setInstallerSupported(true);

    QStringList messages;
    bool launched = false;
    bool quit = false;
    notifier.setMessageHandler([&](const QString& text, bool) { messages << text; });
    notifier.setApplicationCloser([]() { return false; }); // the user cancelled the closing of a changed document
    notifier.setInstallerLauncher([&](const QString& program, const QStringList&) { launched = true; QFile::remove(program); return true; });
    notifier.setApplicationQuitter([&]() { quit = true; });

    notifier.checkNow();
    QTRY_VERIFY_WITH_TIMEOUT(notifier.getDialog() != nullptr, 10000);
    notifier.getDialog()->getInstallButton()->click();
    QTRY_VERIFY_WITH_TIMEOUT(!messages.isEmpty(), 10000);
    QVERIFY2(messages.front().contains("not installed"), qPrintable(messages.front()));
    QVERIFY(!launched);
    QVERIFY(!quit);
}

void UpdateCheckerTest::test_notifier_downloadError()
{
    publish(75);
    m_server->setResponse(QStringLiteral("/download/build-75/PDF4QT-Setup-1.7.0.0.exe"), { 200, "application/octet-stream", m_installer.left(100) });
    QWidget window;
    window.show();
    PDFUpdateNotifier notifier(&window, 60);
    notifier.setInstallerSupported(true);
    bool launched = false;
    notifier.setApplicationCloser([]() { return true; });
    notifier.setInstallerLauncher([&](const QString&, const QStringList&) { launched = true; return true; });
    notifier.setApplicationQuitter([]() { });

    notifier.checkNow();
    QTRY_VERIFY_WITH_TIMEOUT(notifier.getDialog() != nullptr, 10000);
    PDFUpdateDialog* dialog = notifier.getDialog();
    dialog->getInstallButton()->click();
    QLabel* statusLabel = dialog->findChild<QLabel*>("statusLabel");
    QTRY_VERIFY_WITH_TIMEOUT(statusLabel->text().contains("not downloaded"), 10000);
    QVERIFY(dialog->isVisible());
    QVERIFY(dialog->getInstallButton()->isEnabled());
    QCOMPARE(dialog->getLaterButton()->text(), QStringLiteral("Later"));
    QVERIFY(!launched);

    // During a download, Later cancels the download
    dialog->setDownloadProgress(10, 100);
    QCOMPARE(dialog->getLaterButton()->text(), QStringLiteral("Cancel"));
    QVERIFY(!dialog->getInstallButton()->isEnabled());
    dialog->setDownloadError("x");
    dialog->getLaterButton()->click();
    QTRY_VERIFY(notifier.getDialog() == nullptr);
}

void UpdateCheckerTest::test_notifier_automaticCheckSetting()
{
    publish(76);
    QWidget window;
    window.show();
    {
        PDFUpdateNotifier notifier(&window, 60);
        notifier.setInstallerSupported(false);
        notifier.checkNow();
        QTRY_VERIFY_WITH_TIMEOUT(notifier.getDialog() != nullptr, 10000);
        QCOMPARE(notifier.getDialog()->getInstallButton()->text(), QStringLiteral("Open Download Page"));
        QCheckBox* checkBox = notifier.getDialog()->findChild<QCheckBox*>("automaticCheckBox");
        QVERIFY(checkBox->isChecked());
        checkBox->setChecked(false);
        notifier.getDialog()->getLaterButton()->click();
        QTRY_VERIFY(notifier.getDialog() == nullptr);
    }

    QSettings settings(getSettingsFileName(), QSettings::IniFormat);
    QVERIFY(!PDFUpdateChecker::isAutomaticCheckEnabled(settings));
    QVERIFY(!PDFUpdateChecker::isAutomaticCheckDue(settings, 60, QDateTime::currentDateTimeUtc().addDays(7)));
}

QTEST_MAIN(UpdateCheckerTest)

#include "tst_updatecheckertest.moc"
