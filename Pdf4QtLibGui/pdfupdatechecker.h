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

#ifndef PDFUPDATECHECKER_H
#define PDFUPDATECHECKER_H

#include "pdfviewerglobal.h"

#include <QUrl>
#include <QObject>
#include <QDialog>
#include <QDateTime>
#include <QPointer>

#include <optional>
#include <functional>

class QLabel;
class QCheckBox;
class QSettings;
class QProgressBar;
class QTextBrowser;
class QNetworkReply;
class QPushButton;
class QDialogButtonBox;
class QNetworkAccessManager;

namespace pdfviewer
{

/// Build of the application published as a release on GitHub. Every green
/// build of the master branch is published by the Windows build workflow as
/// the release with the tag build-<number>, where the number is the run number
/// of the workflow (it never decreases), with the installer as its asset.
struct PDF4QTLIBGUILIBSHARED_EXPORT PDFUpdateInfo
{
    int buildNumber = 0;
    QString tagName;
    QString name;
    QString notes;
    QString commit;
    QDateTime publishedAt;
    QUrl pageUrl;
    QUrl installerUrl;
    QString installerName;
    qint64 installerSize = 0;
    QByteArray installerSha256; ///< Raw digest (a release without the digest is refused)
};

/// Checks GitHub for a newer build and downloads its installer. The installer
/// is verified by its size and by the SHA-256 digest, which GitHub computes
/// for each asset of a release. Without a network, all of it fails quietly
/// with an error message.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFUpdateChecker : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// \param currentBuild Build number of the running application
    explicit PDFUpdateChecker(int currentBuild, QObject* parent = nullptr);
    virtual ~PDFUpdateChecker() override;

    /// Build number compiled into the application (0 for a build made outside of the CI)
    static int getApplicationBuildNumber();

    /// Commit of the build compiled into the application (empty outside of the CI)
    static QString getApplicationBuildCommit();

    /// Url of the latest release (GitHub API). It can be replaced by the environment
    /// variable PDF4QT_UPDATE_URL with an address of this computer (tests).
    static QUrl getLatestReleaseUrl();

    /// Returns true, if an installer can be downloaded from the address: an encrypted
    /// connection to GitHub, or this computer, when the tests play GitHub
    static bool isTrustedUrl(const QUrl& url);

    /// Returns the build number of a tag build-<number>, or 0, if the tag is not a build tag
    static int parseBuildNumber(const QString& tagName);

    /// Parses the release of the GitHub API
    /// \param data JSON of the release
    /// \param errorMessage Error message, if the release can't be used
    static std::optional<PDFUpdateInfo> parseRelease(const QByteArray& data, QString* errorMessage);

    /// Arguments of the installer (Inno Setup): installs without questions, only
    /// the progress is shown, and the editor is started again afterwards.
    static QStringList getInstallerArguments();

    /// Returns true, if the automatic check should run now. It runs only in builds
    /// of the CI, when it is enabled, at most once in 20 hours.
    static bool isAutomaticCheckDue(const QSettings& settings, int currentBuild, const QDateTime& now);

    static bool isAutomaticCheckEnabled(const QSettings& settings);
    static void setAutomaticCheckEnabled(QSettings& settings, bool enabled);
    static int getSkippedBuild(const QSettings& settings);
    static void setSkippedBuild(QSettings& settings, int buildNumber);
    static void setLastCheck(QSettings& settings, const QDateTime& dateTime);

    int getCurrentBuild() const { return m_currentBuild; }
    bool isNewer(const PDFUpdateInfo& info) const { return info.buildNumber > m_currentBuild; }

    /// Starts the check, the result is signalled by checkFinished
    void check();

    /// Starts the download of the installer into the directory, the result
    /// is signalled by downloadFinished. An unfinished or invalid file is removed.
    void download(const PDFUpdateInfo& info, const QString& directory);

    /// Cancels the running request (the signal of the request reports the cancellation)
    void cancel();

    bool isBusy() const { return m_reply != nullptr; }

    /// Latest build read by the last successful check
    const std::optional<PDFUpdateInfo>& getLatestInfo() const { return m_latestInfo; }

signals:
    /// Result of the check, the latest build is returned by getLatestInfo
    /// \param success True, if the latest build was read
    /// \param errorMessage Error message
    void checkFinished(bool success, QString errorMessage);
    void downloadProgress(qint64 received, qint64 total);
    /// \param fileName Downloaded and verified installer, empty on error
    void downloadFinished(QString fileName, QString errorMessage);

private:
    QNetworkReply* get(const QUrl& url);

    int m_currentBuild = 0;
    QNetworkAccessManager* m_networkAccessManager = nullptr;
    QPointer<QNetworkReply> m_reply;
    std::optional<PDFUpdateInfo> m_latestInfo;
};

/// Notice of a newer build: build, date, changes, and the choice to install it
/// now, later, or to skip the build.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFUpdateDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    enum Choice
    {
        Later,
        Install,
        Skip
    };

    /// \param installerSupported True, if the installer can run here (Windows), otherwise the download page is opened
    explicit PDFUpdateDialog(const PDFUpdateInfo& info, int currentBuild, bool automaticCheck, bool installerSupported, QWidget* parent);
    virtual ~PDFUpdateDialog() override;

    Choice getChoice() const { return m_choice; }
    bool isAutomaticCheckChecked() const;

    QPushButton* getInstallButton() const { return m_installButton; }
    QPushButton* getSkipButton() const { return m_skipButton; }
    QPushButton* getLaterButton() const { return m_laterButton; }

    /// Shows the progress of the download instead of the buttons
    void setDownloadProgress(qint64 received, qint64 total);

    /// Shows an error of the download, the buttons are enabled again
    void setDownloadError(const QString& errorMessage);

signals:
    void installRequested();
    void downloadCancelRequested();

private:
    Choice m_choice = Later;
    QTextBrowser* m_notesBrowser = nullptr;
    QCheckBox* m_automaticCheckBox = nullptr;
    QProgressBar* m_progressBar = nullptr;
    QLabel* m_statusLabel = nullptr;
    QPushButton* m_installButton = nullptr;
    QPushButton* m_skipButton = nullptr;
    QPushButton* m_laterButton = nullptr;
    bool m_downloading = false;
};

/// The whole update flow of a window: check, notice, download and the start
/// of the installer. The automatic check is silent on errors and when the build
/// is up to date, the check by the user reports both.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFUpdateNotifier : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// \param window Window of the application, which is closed before the installer runs
    explicit PDFUpdateNotifier(QWidget* window, int currentBuild = PDFUpdateChecker::getApplicationBuildNumber());
    virtual ~PDFUpdateNotifier() override;

    /// Checks for an update a few seconds after the start, if the automatic check is due
    void checkOnStartup(int delayMilliseconds = 10000);

    /// Check of the user (Help > Check for Updates)
    void checkNow();

    PDFUpdateChecker* getChecker() const { return m_checker; }

    /// True, if the installer can run here (Windows). Otherwise the download page of the build is opened.
    static bool isInstallerSupported();
    void setInstallerSupported(bool installerSupported) { m_installerSupported = installerSupported; }
    PDFUpdateDialog* getDialog() const { return m_dialog; }

    /// Function, which starts the installer, can be replaced (tests). Returns true on success.
    using InstallerLauncher = std::function<bool(const QString&, const QStringList&)>;
    void setInstallerLauncher(InstallerLauncher launcher) { m_installerLauncher = std::move(launcher); }

    /// Function, which closes the application before the installer starts. Returns
    /// false, if the user has cancelled it (unsaved documents).
    using ApplicationCloser = std::function<bool()>;
    void setApplicationCloser(ApplicationCloser closer) { m_applicationCloser = std::move(closer); }

    /// Function, which quits the application after the installer has started
    using ApplicationQuitter = std::function<void()>;
    void setApplicationQuitter(ApplicationQuitter quitter) { m_applicationQuitter = std::move(quitter); }

    /// Function, which shows a message to the user (message box by default)
    using MessageHandler = std::function<void(const QString&, bool)>;
    void setMessageHandler(MessageHandler handler) { m_messageHandler = std::move(handler); }

signals:
    /// Emitted when the flow ends (no update, error, choice of the user)
    void finished();

private:
    void startCheck(bool automatic);
    void onCheckFinished(bool success, QString errorMessage);
    void onInstallRequested();
    void onDownloadFinished(QString fileName, QString errorMessage);
    void showMessage(const QString& text, bool isError);

    QPointer<QWidget> m_window;
    PDFUpdateChecker* m_checker;
    QPointer<PDFUpdateDialog> m_dialog;
    bool m_automatic = false;
    bool m_installerSupported = isInstallerSupported();
    InstallerLauncher m_installerLauncher;
    ApplicationCloser m_applicationCloser;
    ApplicationQuitter m_applicationQuitter;
    MessageHandler m_messageHandler;
};

}   // namespace pdfviewer

#endif // PDFUPDATECHECKER_H
