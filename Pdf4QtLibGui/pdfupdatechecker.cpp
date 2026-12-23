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
#include "pdfsafemarkdown.h"
#include "pdfbuildinfo.h"
#include "pdfwidgetutils.h"
#include "pdfdbgheap.h"

#include <QDir>
#include <QFile>
#include <QLabel>
#include <QTimer>
#include <QLocale>
#include <QProcess>
#include <QSettings>
#include <QCheckBox>
#include <QFileInfo>
#include <QJsonArray>
#include <QHostAddress>
#include <QPushButton>
#include <QMessageBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QApplication>
#include <QProgressBar>
#include <QTextBrowser>
#include <QJsonDocument>
#include <QNetworkReply>
#include <QStandardPaths>
#include <QDesktopServices>
#include <QCryptographicHash>
#include <QRegularExpression>
#include <QNetworkAccessManager>

namespace pdfviewer
{

class PDFUpdateCheckerHelper
{
public:
    PDFUpdateCheckerHelper() = delete;

    static constexpr const char* SETTINGS_GROUP = "Updates";
    static constexpr const char* SETTINGS_AUTOMATIC = "checkAutomatically";
    static constexpr const char* SETTINGS_LAST_CHECK = "lastCheck";
    static constexpr const char* SETTINGS_SKIPPED_BUILD = "skippedBuild";

    /// Minimal time between two automatic checks
    static constexpr qint64 AUTOMATIC_CHECK_INTERVAL_SECONDS = 20 * 3600;

    /// The request is aborted, when no data come for this time
    static constexpr int TRANSFER_TIMEOUT_MILLISECONDS = 60000;

    /// The JSON of a release is small, a larger answer is not a release
    static constexpr qint64 MAXIMAL_RELEASE_SIZE = 4 * 1024 * 1024;

    static QVariant getValue(const QSettings& settings, const char* key, const QVariant& defaultValue)
    {
        return settings.value(QStringLiteral("%1/%2").arg(QLatin1String(SETTINGS_GROUP), QLatin1String(key)), defaultValue);
    }

    static void setValue(QSettings& settings, const char* key, const QVariant& value)
    {
        settings.setValue(QStringLiteral("%1/%2").arg(QLatin1String(SETTINGS_GROUP), QLatin1String(key)), value);
    }

    static bool isLoopback(const QUrl& url)
    {
        const QHostAddress address(url.host());
        return address.isLoopback() || url.host().compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0;
    }

    /// Path of the installers of the releases of the repository of getLatestReleaseUrl()
    /// (/<owner>/<repository>/releases/download/), empty when the address is not an address of the GitHub API
    static QString getReleaseDownloadPath()
    {
        static const QRegularExpression expression(QStringLiteral("^/repos/([A-Za-z0-9_.-]+)/([A-Za-z0-9_.-]+)/releases/latest$"));
        const QRegularExpressionMatch match = expression.match(PDFUpdateChecker::getLatestReleaseUrl().path());
        return match.hasMatch() ? QStringLiteral("/%1/%2/releases/download/").arg(match.captured(1), match.captured(2)) : QString();
    }

    /// Returns true, if the installer belongs to the releases of the repository of the updates (another GitHub
    /// repository is not trusted), an address of this computer is checked by isTrustedUrl only (tests)
    static bool isReleaseInstallerUrl(const QUrl& url)
    {
        if (isLoopback(url))
        {
            return true;
        }

        const QString path = getReleaseDownloadPath();
        return !path.isEmpty() && url.host().compare(QLatin1String("github.com"), Qt::CaseInsensitive) == 0 &&
               url.path().startsWith(path, Qt::CaseInsensitive);
    }

    static QString getNetworkErrorMessage(QNetworkReply* reply)
    {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 403 || status == 429)
        {
            return PDFUpdateChecker::tr("GitHub refused the request (too many checks from this network). Try again in an hour.");
        }
        if (status == 404)
        {
            return PDFUpdateChecker::tr("No build has been published on GitHub yet.");
        }
        if (reply->error() == QNetworkReply::OperationCanceledError)
        {
            return PDFUpdateChecker::tr("The connection to GitHub timed out or was cancelled.");
        }
        return PDFUpdateChecker::tr("Can't connect to GitHub: %1").arg(reply->errorString());
    }
};

PDFUpdateChecker::PDFUpdateChecker(int currentBuild, QObject* parent) :
    BaseClass(parent),
    m_currentBuild(currentBuild),
    m_networkAccessManager(new QNetworkAccessManager(this))
{

}

PDFUpdateChecker::~PDFUpdateChecker()
{
    cancel();
}

int PDFUpdateChecker::getApplicationBuildNumber()
{
    return PDF4QT_BUILD_NUMBER;
}

QString PDFUpdateChecker::getApplicationBuildCommit()
{
    return QStringLiteral(PDF4QT_BUILD_COMMIT);
}

QUrl PDFUpdateChecker::getLatestReleaseUrl()
{
    const QUrl url(qEnvironmentVariable("PDF4QT_UPDATE_URL"));
    if (url.isValid() && PDFUpdateCheckerHelper::isLoopback(url))
    {
        return url;
    }
    return QUrl(QStringLiteral(PDF4QT_UPDATE_RELEASE_URL));
}

bool PDFUpdateChecker::isTrustedUrl(const QUrl& url)
{
    if (!url.isValid())
    {
        return false;
    }

    if (PDFUpdateCheckerHelper::isLoopback(url))
    {
        return PDFUpdateCheckerHelper::isLoopback(getLatestReleaseUrl());
    }

    const QString host = url.host().toLower();
    return url.scheme() == QLatin1String("https") &&
           (host == QLatin1String("github.com") || host.endsWith(QLatin1String(".github.com")) || host.endsWith(QLatin1String(".githubusercontent.com")));
}

int PDFUpdateChecker::parseBuildNumber(const QString& tagName)
{
    static const QRegularExpression expression(QStringLiteral("^build-([0-9]{1,9})$"));
    const QRegularExpressionMatch match = expression.match(tagName);
    return match.hasMatch() ? match.captured(1).toInt() : 0;
}

std::optional<PDFUpdateInfo> PDFUpdateChecker::parseRelease(const QByteArray& data, QString* errorMessage)
{
    auto fail = [errorMessage](const QString& message) -> std::optional<PDFUpdateInfo>
    {
        if (errorMessage)
        {
            *errorMessage = message;
        }
        return std::nullopt;
    };

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject())
    {
        return fail(tr("GitHub returned an invalid answer."));
    }

    const QJsonObject release = document.object();
    PDFUpdateInfo info;
    info.tagName = release.value(QStringLiteral("tag_name")).toString();
    info.buildNumber = parseBuildNumber(info.tagName);
    if (info.buildNumber <= 0)
    {
        return fail(tr("The latest release '%1' is not a build of the editor.").arg(info.tagName));
    }
    if (release.value(QStringLiteral("draft")).toBool())
    {
        return fail(tr("The latest release is a draft."));
    }

    info.name = release.value(QStringLiteral("name")).toString();
    if (info.name.isEmpty())
    {
        info.name = info.tagName;
    }
    info.notes = release.value(QStringLiteral("body")).toString();
    info.commit = release.value(QStringLiteral("target_commitish")).toString();
    info.publishedAt = QDateTime::fromString(release.value(QStringLiteral("published_at")).toString(), Qt::ISODate);
    const QUrl pageUrl(release.value(QStringLiteral("html_url")).toString());
    if (isTrustedUrl(pageUrl))
    {
        info.pageUrl = pageUrl;
    }

    static const QRegularExpression installerName(QStringLiteral("^PDF4QT-Setup-[0-9A-Za-z._-]+\\.exe$"));
    static const QRegularExpression sha256Digest(QStringLiteral("^sha256:([0-9a-fA-F]{64})$"));
    const QJsonArray assets = release.value(QStringLiteral("assets")).toArray();
    for (const QJsonValue& assetValue : assets)
    {
        const QJsonObject asset = assetValue.toObject();
        const QString name = asset.value(QStringLiteral("name")).toString();
        if (!installerName.match(name).hasMatch())
        {
            continue;
        }

        const QUrl url(asset.value(QStringLiteral("browser_download_url")).toString());
        const qint64 size = asset.value(QStringLiteral("size")).toInteger();
        if (size <= 0)
        {
            continue;
        }

        if (!isTrustedUrl(url))
        {
            return fail(tr("The installer of the build %1 is not stored on GitHub.").arg(info.buildNumber));
        }

        if (!PDFUpdateCheckerHelper::isReleaseInstallerUrl(url))
        {
            return fail(tr("The installer of the build %1 is not a release of PDF4QT.").arg(info.buildNumber));
        }

        // The installer runs without questions, so it must be verified after the download
        const QRegularExpressionMatch match = sha256Digest.match(asset.value(QStringLiteral("digest")).toString());
        if (!match.hasMatch())
        {
            return fail(tr("GitHub has no checksum of the installer of the build %1, so the installer can't be verified.").arg(info.buildNumber));
        }

        info.installerName = name;
        info.installerUrl = url;
        info.installerSize = size;
        info.installerSha256 = QByteArray::fromHex(match.captured(1).toLatin1());
        break;
    }

    if (info.installerUrl.isEmpty())
    {
        return fail(tr("The build %1 has no installer.").arg(info.buildNumber));
    }

    return info;
}

QStringList PDFUpdateChecker::getInstallerArguments()
{
    // /SILENT shows only the progress, /RELAUNCH starts the editor after the
    // installation (see installer/pdf4qt.iss), the installer closes other
    // running instances of the editor by itself (CloseApplications).
    return { QStringLiteral("/SILENT"), QStringLiteral("/SUPPRESSMSGBOXES"), QStringLiteral("/NORESTART"), QStringLiteral("/RELAUNCH") };
}

bool PDFUpdateChecker::isAutomaticCheckDue(const QSettings& settings, int currentBuild, const QDateTime& now)
{
    if (currentBuild <= 0 || !isAutomaticCheckEnabled(settings))
    {
        return false;
    }

    const QDateTime lastCheck = PDFUpdateCheckerHelper::getValue(settings, PDFUpdateCheckerHelper::SETTINGS_LAST_CHECK, QDateTime()).toDateTime();
    if (!lastCheck.isValid() || lastCheck > now)
    {
        // Never checked, or the clock was moved back
        return true;
    }

    return lastCheck.secsTo(now) >= PDFUpdateCheckerHelper::AUTOMATIC_CHECK_INTERVAL_SECONDS;
}

bool PDFUpdateChecker::isAutomaticCheckEnabled(const QSettings& settings)
{
    return PDFUpdateCheckerHelper::getValue(settings, PDFUpdateCheckerHelper::SETTINGS_AUTOMATIC, true).toBool();
}

void PDFUpdateChecker::setAutomaticCheckEnabled(QSettings& settings, bool enabled)
{
    PDFUpdateCheckerHelper::setValue(settings, PDFUpdateCheckerHelper::SETTINGS_AUTOMATIC, enabled);
}

int PDFUpdateChecker::getSkippedBuild(const QSettings& settings)
{
    return PDFUpdateCheckerHelper::getValue(settings, PDFUpdateCheckerHelper::SETTINGS_SKIPPED_BUILD, 0).toInt();
}

void PDFUpdateChecker::setSkippedBuild(QSettings& settings, int buildNumber)
{
    PDFUpdateCheckerHelper::setValue(settings, PDFUpdateCheckerHelper::SETTINGS_SKIPPED_BUILD, buildNumber);
}

void PDFUpdateChecker::setLastCheck(QSettings& settings, const QDateTime& dateTime)
{
    PDFUpdateCheckerHelper::setValue(settings, PDFUpdateCheckerHelper::SETTINGS_LAST_CHECK, dateTime);
}

QNetworkReply* PDFUpdateChecker::get(const QUrl& url)
{
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("PDF4QT/%1 (build %2)").arg(QCoreApplication::applicationVersion()).arg(m_currentBuild));
    request.setRawHeader("Accept", "application/vnd.github+json, application/octet-stream");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(PDFUpdateCheckerHelper::TRANSFER_TIMEOUT_MILLISECONDS);
    return m_networkAccessManager->get(request);
}

void PDFUpdateChecker::check()
{
    cancel();
    m_latestInfo.reset();

    QNetworkReply* reply = get(getLatestReleaseUrl());
    m_reply = reply;
    connect(reply, &QNetworkReply::downloadProgress, this, [reply](qint64 received, qint64)
    {
        if (received > PDFUpdateCheckerHelper::MAXIMAL_RELEASE_SIZE)
        {
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply]()
    {
        reply->deleteLater();
        if (m_reply == reply)
        {
            m_reply = nullptr;
        }

        if (reply->error() != QNetworkReply::NoError)
        {
            Q_EMIT checkFinished(false, PDFUpdateCheckerHelper::getNetworkErrorMessage(reply));
            return;
        }

        QString errorMessage;
        m_latestInfo = parseRelease(reply->readAll(), &errorMessage);
        Q_EMIT checkFinished(m_latestInfo.has_value(), errorMessage);
    });
}

void PDFUpdateChecker::download(const PDFUpdateInfo& info, const QString& directory)
{
    cancel();

    // The name is checked by parseRelease, it contains no path
    const QString fileName = QDir(directory).absoluteFilePath(QFileInfo(info.installerName).fileName());
    const QString partFileName = fileName + QStringLiteral(".part");

    if (!QDir().mkpath(directory))
    {
        Q_EMIT downloadFinished(QString(), tr("Can't create the folder '%1'.").arg(QDir::toNativeSeparators(directory)));
        return;
    }

    auto file = std::make_shared<QFile>(partFileName);
    if (!file->open(QFile::WriteOnly | QFile::Truncate))
    {
        Q_EMIT downloadFinished(QString(), tr("Can't write the file '%1': %2").arg(QDir::toNativeSeparators(partFileName), file->errorString()));
        return;
    }

    auto hash = std::make_shared<QCryptographicHash>(QCryptographicHash::Sha256);
    auto writeError = std::make_shared<QString>();

    QNetworkReply* reply = get(info.installerUrl);
    m_reply = reply;

    connect(reply, &QNetworkReply::readyRead, this, [reply, file, hash, writeError, info]()
    {
        const QByteArray data = reply->readAll();
        if (!writeError->isEmpty())
        {
            return;
        }
        if (file->size() + data.size() > info.installerSize)
        {
            *writeError = tr("The installer is larger than announced by GitHub.");
            reply->abort();
            return;
        }
        hash->addData(data);
        if (file->write(data) != data.size())
        {
            *writeError = tr("Can't write the file '%1': %2").arg(QDir::toNativeSeparators(file->fileName()), file->errorString());
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::downloadProgress, this, [this, info](qint64 received, qint64)
    {
        Q_EMIT downloadProgress(received, info.installerSize);
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, file, hash, writeError, info, fileName]()
    {
        reply->deleteLater();
        if (m_reply == reply)
        {
            m_reply = nullptr;
        }

        QString errorMessage = *writeError;
        if (errorMessage.isEmpty() && reply->error() != QNetworkReply::NoError)
        {
            errorMessage = PDFUpdateCheckerHelper::getNetworkErrorMessage(reply);
        }
        if (errorMessage.isEmpty() && file->size() != info.installerSize)
        {
            errorMessage = tr("The download of the installer is incomplete.");
        }
        if (errorMessage.isEmpty() && hash->result() != info.installerSha256)
        {
            errorMessage = tr("The downloaded installer is damaged (its checksum differs from GitHub).");
        }

        file->close();
        if (errorMessage.isEmpty())
        {
            QFile::remove(fileName);
            if (!file->rename(fileName))
            {
                errorMessage = tr("Can't write the file '%1': %2").arg(QDir::toNativeSeparators(fileName), file->errorString());
            }
        }

        if (!errorMessage.isEmpty())
        {
            file->remove();
            Q_EMIT downloadFinished(QString(), errorMessage);
            return;
        }

        Q_EMIT downloadFinished(fileName, QString());
    });
}

void PDFUpdateChecker::cancel()
{
    if (m_reply)
    {
        m_reply->abort();
    }
}

PDFUpdateDialog::PDFUpdateDialog(const PDFUpdateInfo& info, int currentBuild, bool automaticCheck, bool installerSupported, QWidget* parent) :
    BaseClass(parent)
{
    setObjectName(QStringLiteral("PDFUpdateDialog"));
    setWindowTitle(tr("Update Available"));

    QVBoxLayout* layout = new QVBoxLayout(this);

    QString dateText;
    if (info.publishedAt.isValid())
    {
        dateText = QLocale().toString(info.publishedAt.toLocalTime(), QLocale::LongFormat);
    }

    const QString currentText = currentBuild > 0 ? tr("You have build %1.").arg(currentBuild)
                                                 : tr("This copy of the editor was not made by the daily build.");
    QLabel* headerLabel = new QLabel(this);
    headerLabel->setObjectName(QStringLiteral("headerLabel"));
    headerLabel->setWordWrap(true);
    headerLabel->setText(QStringLiteral("<b>%1</b><br>%2 %3")
                         .arg(tr("A newer build of PDF4QT is available: build %1.").arg(info.buildNumber).toHtmlEscaped(),
                              dateText.isEmpty() ? QString() : tr("Published %1.").arg(dateText).toHtmlEscaped(),
                              currentText.toHtmlEscaped()));
    layout->addWidget(headerLabel);

    QLabel* notesLabel = new QLabel(tr("Changes:"), this);
    layout->addWidget(notesLabel);

    m_notesBrowser = new QTextBrowser(this);
    m_notesBrowser->setObjectName(QStringLiteral("notesBrowser"));
    m_notesBrowser->setOpenLinks(false);
    connect(m_notesBrowser, &QTextBrowser::anchorClicked, this, [](const QUrl& url)
    {
        if (url.scheme() == QLatin1String("https"))
        {
            QDesktopServices::openUrl(url);
        }
    });
    PDFSafeMarkdown::setMarkdown(m_notesBrowser->document(), info.notes.isEmpty() ? tr("No description of the changes.") : info.notes);
    layout->addWidget(m_notesBrowser, 1);

    QLabel* installNoteLabel = new QLabel(this);
    installNoteLabel->setObjectName(QStringLiteral("installNoteLabel"));
    installNoteLabel->setWordWrap(true);
    if (installerSupported)
    {
        installNoteLabel->setText(tr("The editor is closed during the installation and started again afterwards. You are asked to save changed documents first."));
    }
    else
    {
        installNoteLabel->setText(tr("The installer is made for Windows. The download page of the build is opened in the browser."));
    }
    layout->addWidget(installNoteLabel);

    m_automaticCheckBox = new QCheckBox(tr("Check for updates when the editor starts"), this);
    m_automaticCheckBox->setObjectName(QStringLiteral("automaticCheckBox"));
    m_automaticCheckBox->setChecked(automaticCheck);
    layout->addWidget(m_automaticCheckBox);

    m_progressBar = new QProgressBar(this);
    m_progressBar->setObjectName(QStringLiteral("progressBar"));
    m_progressBar->setVisible(false);
    layout->addWidget(m_progressBar);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setObjectName(QStringLiteral("statusLabel"));
    m_statusLabel->setWordWrap(true);
    m_statusLabel->setVisible(false);
    layout->addWidget(m_statusLabel);

    QHBoxLayout* buttonLayout = new QHBoxLayout();
    m_skipButton = new QPushButton(tr("Skip This Build"), this);
    m_skipButton->setObjectName(QStringLiteral("skipButton"));
    m_skipButton->setAutoDefault(false);
    m_laterButton = new QPushButton(tr("Later"), this);
    m_laterButton->setObjectName(QStringLiteral("laterButton"));
    m_laterButton->setAutoDefault(false);
    m_installButton = new QPushButton(installerSupported ? tr("Install Now") : tr("Open Download Page"), this);
    m_installButton->setObjectName(QStringLiteral("installButton"));
    m_installButton->setDefault(true);
    buttonLayout->addWidget(m_skipButton);
    buttonLayout->addStretch(1);
    buttonLayout->addWidget(m_laterButton);
    buttonLayout->addWidget(m_installButton);
    layout->addLayout(buttonLayout);

    connect(m_skipButton, &QPushButton::clicked, this, [this]()
    {
        m_choice = Skip;
        reject();
    });
    connect(m_laterButton, &QPushButton::clicked, this, [this]()
    {
        if (m_downloading)
        {
            Q_EMIT downloadCancelRequested();
            return;
        }
        m_choice = Later;
        reject();
    });
    connect(m_installButton, &QPushButton::clicked, this, [this]()
    {
        m_choice = Install;
        Q_EMIT installRequested();
    });

    resize(pdf::PDFWidgetUtils::scaleDPI(this, QSize(520, 420)));
}

PDFUpdateDialog::~PDFUpdateDialog()
{

}

bool PDFUpdateDialog::isAutomaticCheckChecked() const
{
    return m_automaticCheckBox->isChecked();
}

void PDFUpdateDialog::setDownloadProgress(qint64 received, qint64 total)
{
    m_downloading = true;
    m_installButton->setEnabled(false);
    m_skipButton->setEnabled(false);
    m_laterButton->setText(tr("Cancel"));
    m_progressBar->setVisible(true);
    m_statusLabel->setVisible(true);

    // Progress in kilobytes, so it fits into int
    m_progressBar->setRange(0, total > 0 ? int(total / 1024) : 0);
    m_progressBar->setValue(int(received / 1024));
    m_statusLabel->setText(tr("Downloading the installer (%1 of %2 MB)...")
                           .arg(QLocale().toString(double(received) / (1024.0 * 1024.0), 'f', 1),
                                QLocale().toString(double(total) / (1024.0 * 1024.0), 'f', 1)));
}

void PDFUpdateDialog::setDownloadError(const QString& errorMessage)
{
    m_downloading = false;
    m_choice = Later;
    m_installButton->setEnabled(true);
    m_skipButton->setEnabled(true);
    m_laterButton->setText(tr("Later"));
    m_progressBar->setVisible(false);
    m_statusLabel->setVisible(true);
    m_statusLabel->setText(errorMessage);
}

PDFUpdateNotifier::PDFUpdateNotifier(QWidget* window, int currentBuild) :
    BaseClass(window),
    m_window(window),
    m_checker(new PDFUpdateChecker(currentBuild, this))
{
    connect(m_checker, &PDFUpdateChecker::checkFinished, this, &PDFUpdateNotifier::onCheckFinished);
    connect(m_checker, &PDFUpdateChecker::downloadFinished, this, &PDFUpdateNotifier::onDownloadFinished);
    connect(m_checker, &PDFUpdateChecker::downloadProgress, this, [this](qint64 received, qint64 total)
    {
        if (m_dialog)
        {
            m_dialog->setDownloadProgress(received, total);
        }
    });

    m_installerLauncher = [](const QString& program, const QStringList& arguments)
    {
        return QProcess::startDetached(program, arguments);
    };

    m_applicationCloser = [this]()
    {
        // The application must not quit before the installer is started
        QWidget* window = m_window->window();
        QApplication::setQuitOnLastWindowClosed(false);
        window->close();
        if (window->isVisible())
        {
            QApplication::setQuitOnLastWindowClosed(true);
            return false;
        }
        return true;
    };

    m_applicationQuitter = []()
    {
        QCoreApplication::quit();
    };

    m_messageHandler = [this](const QString& text, bool isError)
    {
        QWidget* parent = (m_window && m_window->isVisible()) ? m_window.data() : nullptr;
        if (isError)
        {
            QMessageBox::warning(parent, tr("Check for Updates"), text);
        }
        else
        {
            QMessageBox::information(parent, tr("Check for Updates"), text);
        }
    };
}

PDFUpdateNotifier::~PDFUpdateNotifier()
{

}

bool PDFUpdateNotifier::isInstallerSupported()
{
#ifdef Q_OS_WIN
    return true;
#else
    return false;
#endif
}

void PDFUpdateNotifier::checkOnStartup(int delayMilliseconds)
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
    if (!PDFUpdateChecker::isAutomaticCheckDue(settings, m_checker->getCurrentBuild(), QDateTime::currentDateTimeUtc()))
    {
        return;
    }

    QTimer::singleShot(delayMilliseconds, this, [this]() { startCheck(true); });
}

void PDFUpdateNotifier::checkNow()
{
    if (m_dialog)
    {
        m_dialog->raise();
        m_dialog->activateWindow();
        return;
    }

    startCheck(false);
}

void PDFUpdateNotifier::startCheck(bool automatic)
{
    if (m_checker->isBusy() || m_dialog)
    {
        return;
    }

    m_automatic = automatic;
    m_checker->check();
}

void PDFUpdateNotifier::onCheckFinished(bool success, QString errorMessage)
{
    QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());

    if (!success)
    {
        if (!m_automatic)
        {
            showMessage(tr("Can't check for updates. %1").arg(errorMessage), true);
        }
        Q_EMIT finished();
        return;
    }

    PDFUpdateChecker::setLastCheck(settings, QDateTime::currentDateTimeUtc());
    const PDFUpdateInfo info = *m_checker->getLatestInfo();

    if (!m_checker->isNewer(info))
    {
        if (!m_automatic)
        {
            showMessage(tr("You have the latest build of PDF4QT (build %1).").arg(m_checker->getCurrentBuild()), false);
        }
        Q_EMIT finished();
        return;
    }

    if (m_automatic && PDFUpdateChecker::getSkippedBuild(settings) >= info.buildNumber)
    {
        Q_EMIT finished();
        return;
    }

    m_dialog = new PDFUpdateDialog(info, m_checker->getCurrentBuild(), PDFUpdateChecker::isAutomaticCheckEnabled(settings), m_installerSupported, m_window);
    m_dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(m_dialog, &PDFUpdateDialog::installRequested, this, &PDFUpdateNotifier::onInstallRequested);
    connect(m_dialog, &PDFUpdateDialog::downloadCancelRequested, m_checker, &PDFUpdateChecker::cancel);
    connect(m_dialog, &QDialog::finished, this, [this]()
    {
        QSettings settings(QSettings::IniFormat, QSettings::UserScope, QCoreApplication::organizationName(), QCoreApplication::applicationName());
        PDFUpdateChecker::setAutomaticCheckEnabled(settings, m_dialog->isAutomaticCheckChecked());
        if (m_dialog->getChoice() == PDFUpdateDialog::Skip)
        {
            PDFUpdateChecker::setSkippedBuild(settings, m_checker->getLatestInfo()->buildNumber);
        }
        m_checker->cancel();
        Q_EMIT finished();
    });
    m_dialog->show();
}

void PDFUpdateNotifier::onInstallRequested()
{
    const std::optional<PDFUpdateInfo>& info = m_checker->getLatestInfo();
    if (!info)
    {
        return;
    }

    if (!m_installerSupported)
    {
        if (info->pageUrl.isValid())
        {
            QDesktopServices::openUrl(info->pageUrl);
        }
        if (m_dialog)
        {
            m_dialog->accept();
        }
        return;
    }

    if (m_dialog)
    {
        m_dialog->setDownloadProgress(0, info->installerSize);
    }

    const QString directory = QDir(QStandardPaths::writableLocation(QStandardPaths::TempLocation)).absoluteFilePath(QStringLiteral("PDF4QT-Update"));
    m_checker->download(*info, directory);
}

void PDFUpdateNotifier::onDownloadFinished(QString fileName, QString errorMessage)
{
    if (fileName.isEmpty())
    {
        if (m_dialog)
        {
            m_dialog->setDownloadError(tr("The installer was not downloaded. %1").arg(errorMessage));
        }
        return;
    }

    if (m_dialog)
    {
        m_dialog->accept();
    }

    if (!m_applicationCloser())
    {
        showMessage(tr("The update was not installed, because the editor stays open. Choose Help > Check for Updates to install it later."), false);
        return;
    }

    if (!m_installerLauncher(fileName, PDFUpdateChecker::getInstallerArguments()))
    {
        showMessage(tr("Can't start the installer '%1'.").arg(QDir::toNativeSeparators(fileName)), true);
    }

    m_applicationQuitter();
}

void PDFUpdateNotifier::showMessage(const QString& text, bool isError)
{
    m_messageHandler(text, isError);
}

}   // namespace pdfviewer
