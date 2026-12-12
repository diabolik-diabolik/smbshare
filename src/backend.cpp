#include "backend.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QProcess>
#include <QRegularExpression>
#include <QSysInfo>
#include <QTemporaryFile>
#include <QUrl>

#include "filepicker.h"
#include "portalfilepicker.h"

namespace {

// The system file, unless SMBSHARE_CONFIG points at another one (for trying
// the app, or its looks, without touching the real config).
QString defaultConfigPath() {
    const QString fromEnvironment = qEnvironmentVariable("SMBSHARE_CONFIG");
    return fromEnvironment.isEmpty() ? QStringLiteral("/etc/samba/smb.conf") : fromEnvironment;
}

} // namespace

Backend::Backend(const QString &configPath, FilePicker *picker, QObject *parent)
    : QObject(parent),
      m_configPath(configPath.isEmpty() ? defaultConfigPath() : configPath),
      m_userName(qEnvironmentVariable("USER")),
      m_picker(picker ? picker : new PortalFilePicker(this)) {
    if (m_userName.isEmpty())
        m_userName = QFileInfo(QDir::homePath()).fileName();
    if (m_userName.isEmpty())
        m_userName = QStringLiteral("nobody");
    m_picker->setParent(this);

    connect(m_picker, &FilePicker::folderSelected, this, [this](const QUrl &url) {
        const QString path = url.toLocalFile();
        if (!path.isEmpty())
            emit folderPicked(path);
    });
    connect(m_picker, &FilePicker::failed, this, &Backend::setError);

    // Asked once on start and once after each change, never on a timer.
    m_serviceProcess = new QProcess(this);
    connect(m_serviceProcess, &QProcess::finished, this,
            [this](int code, QProcess::ExitStatus status) {
                QString state = QString::fromUtf8(m_serviceProcess->readAllStandardOutput()).trimmed();
                if (state.isEmpty())
                    state = status == QProcess::NormalExit && code == 0 ? QStringLiteral("active")
                                                                       : QStringLiteral("inactive");
                if (state != m_serviceState) {
                    m_serviceState = state;
                    emit serviceChanged();
                }
            });
    connect(m_serviceProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && m_serviceState != QStringLiteral("unknown")) {
            m_serviceState = QStringLiteral("unknown");
            emit serviceChanged();
        }
    });

    load();
}

Backend::~Backend() {
    for (QProcess *process : {m_applyProcess, m_serviceProcess, m_passwordProcess}) {
        if (process && process->state() != QProcess::NotRunning) {
            process->kill();
            process->waitForFinished(1000);
        }
    }
}

void Backend::setApplyCommand(const QString &program, const QStringList &arguments) {
    m_applyProgram = program;
    m_applyArguments = arguments;
}

void Backend::setPasswordCommand(const QString &program, const QStringList &arguments) {
    m_passwordProgram = program;
    m_passwordArguments = arguments;
}

void Backend::refresh() {
    load();
}

void Backend::setStartupFolder(const QString &folder) {
    const QFileInfo info(folder);
    if (!info.isDir())
        return;
    const QString path = info.absoluteFilePath();
    if (path == m_startupFolder)
        return;
    m_startupFolder = path;
    emit startupFolderChanged();
}

void Backend::load() {
    QString text;
    QFile file(m_configPath);
    if (file.exists()) {
        if (!file.open(QIODevice::ReadOnly)) {
            setError(tr("Can't read %1.").arg(m_configPath));
            return;
        }
        text = QString::fromUtf8(file.readAll());
    }
    m_config = SambaConfig::parse(text);
    updateShares();
    queryService();
}

void Backend::updateShares() {
    QVariantList list;
    for (const SambaShare &share : m_config.shares()) {
        QVariantMap map;
        map.insert(QStringLiteral("name"), share.name);
        map.insert(QStringLiteral("path"), share.path);
        map.insert(QStringLiteral("guest"), share.guest);
        map.insert(QStringLiteral("readOnly"), share.readOnly);
        map.insert(QStringLiteral("exists"), !share.path.isEmpty() && QFileInfo(share.path).isDir());
        list.append(map);
    }
    m_shares = list;
    emit sharesChanged();
}

void Backend::queryService() {
    if (m_serviceProcess->state() != QProcess::NotRunning)
        return;
    m_serviceProcess->start(QStringLiteral("systemctl"), {QStringLiteral("is-active"), QStringLiteral("smb")});
}

void Backend::setError(const QString &message) {
    m_error = message;
    m_notice.clear();
    emit messageChanged();
}

void Backend::setNotice(const QString &message) {
    m_notice = message;
    m_error.clear();
    emit messageChanged();
}

void Backend::clearMessage() {
    if (m_error.isEmpty() && m_notice.isEmpty())
        return;
    m_error.clear();
    m_notice.clear();
    emit messageChanged();
}

void Backend::chooseFolder() {
    clearMessage();
    m_picker->pickFolder(tr("Share a folder"));
}

QString Backend::defaultNameFor(const QString &folder) const {
    QString name = QFileInfo(folder).fileName();
    name.remove(QRegularExpression(R"([\[\]/\\:*?"<>|])"));
    name = name.trimmed();
    if (name.isEmpty())
        name = QStringLiteral("share");
    return name.left(80);
}

QString Backend::nameErrorText(const QString &code) const {
    if (code == QLatin1String("empty"))
        return tr("Enter a share name.");
    if (code == QLatin1String("spaces"))
        return tr("The share name can't start or end with a space.");
    if (code == QLatin1String("long"))
        return tr("The share name is too long.");
    if (code == QLatin1String("characters"))
        return tr("The share name can't contain any of [ ] / \\ : * ? \" < > |");
    if (code == QLatin1String("reserved"))
        return tr("“global” is reserved");
    if (code == QLatin1String("duplicate"))
        return tr("A share with this name already exists");
    if (code == QLatin1String("missing"))
        return tr("That share no longer exists.");
    return tr("The share couldn't be saved.");
}

bool Backend::validShare(const QString &folder, const QString &name, const QString &exceptName) {
    if (!QFileInfo(folder).isDir()) {
        setError(tr("The folder %1 doesn't exist.").arg(folder));
        return false;
    }
    const QString problem = SambaConfig::nameProblem(name);
    if (!problem.isEmpty()) {
        setError(nameErrorText(problem));
        return false;
    }
    for (const SambaShare &share : m_config.shares()) {
        if (share.name.compare(name, Qt::CaseInsensitive) == 0
            && share.name.compare(exceptName, Qt::CaseInsensitive) != 0) {
            setError(tr("A share named %1 already exists.").arg(share.name));
            return false;
        }
    }
    return true;
}

void Backend::addShare(const QString &folder, const QString &name, bool guest, bool readOnly) {
    clearMessage();
    if (m_busy || !validShare(folder, name, {}))
        return;
    SambaConfig next = m_config;
    QString problem;
    const SambaShare share{name, QFileInfo(folder).absoluteFilePath(), guest, readOnly};
    if (!next.addShare(share, m_userName, &problem)) {
        setError(nameErrorText(problem));
        return;
    }
    apply(next.text(), tr("Shared %1.").arg(name));
}

void Backend::updateShare(const QString &originalName, const QString &folder, const QString &name,
                          bool guest, bool readOnly) {
    clearMessage();
    if (m_busy || !validShare(folder, name, originalName))
        return;
    SambaConfig next = m_config;
    QString problem;
    const SambaShare share{name, QFileInfo(folder).absoluteFilePath(), guest, readOnly};
    if (!next.updateShare(originalName, share, m_userName, &problem)) {
        setError(nameErrorText(problem));
        return;
    }
    apply(next.text(), tr("Updated %1.").arg(name));
}

void Backend::removeShare(const QString &name) {
    clearMessage();
    if (m_busy)
        return;
    SambaConfig next = m_config;
    if (!next.removeShare(name)) {
        setError(tr("There is no share named %1.").arg(name));
        return;
    }
    apply(next.text(), tr("Removed %1.").arg(name));
}

void Backend::apply(const QString &configText, const QString &successMessage) {
    m_pendingFile = new QTemporaryFile(QDir::tempPath() + "/smbshare-XXXXXX.conf", this);
    m_pendingFile->setAutoRemove(true);
    if (!m_pendingFile->open()) {
        setError(tr("Can't write a temporary file: %1").arg(m_pendingFile->errorString()));
        delete m_pendingFile;
        m_pendingFile = nullptr;
        return;
    }
    m_pendingFile->write(configText.toUtf8());
    m_pendingFile->flush();
    m_pendingFile->close();

    QString program;
    QStringList arguments;
    if (m_applyProgram.isEmpty()) {
        program = QStringLiteral("pkexec");
        arguments = {QCoreApplication::applicationFilePath(), QStringLiteral("--apply"),
                     m_pendingFile->fileName()};
    } else {
        program = m_applyProgram;
        for (const QString &argument : std::as_const(m_applyArguments))
            arguments.append(argument == QLatin1String("%1") ? m_pendingFile->fileName() : argument);
    }

    m_pendingMessage = successMessage;
    m_busy = true;
    emit busyChanged();

    m_applyProcess = new QProcess(this);
    connect(m_applyProcess, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finishApply(-1, QProcess::CrashExit);
    });
    connect(m_applyProcess, &QProcess::finished, this,
            [this](int exitCode, QProcess::ExitStatus status) { finishApply(exitCode, status); });
    m_applyProcess->start(program, arguments);
}

void Backend::finishApply(int exitCode, QProcess::ExitStatus status) {
    if (!m_applyProcess)
        return;
    const QString program = m_applyProcess->program();
    const QString errors = QString::fromUtf8(m_applyProcess->readAllStandardError()).trimmed();
    m_applyProcess->deleteLater();
    m_applyProcess = nullptr;
    if (m_pendingFile) {
        m_pendingFile->deleteLater();
        m_pendingFile = nullptr;
    }
    m_busy = false;
    emit busyChanged();

    if (exitCode == 0 && status == QProcess::NormalExit) {
        setNotice(m_pendingMessage);
        load();
    } else if (exitCode == -1) {
        setError(tr("Couldn't run %1.").arg(program));
    } else if (errors.isEmpty()) {
        setError(tr("The changes were not applied (exit code %1).").arg(exitCode));
    } else {
        setError(errors);
    }
    m_pendingMessage.clear();
}

void Backend::setSambaPassword(const QString &password) {
    clearMessage();
    if (m_busy)
        return;
    if (password.isEmpty()) {
        setError(tr("The password can't be empty."));
        return;
    }
    QString program = m_passwordProgram;
    QStringList arguments = m_passwordArguments;
    if (program.isEmpty()) {
        program = QStringLiteral("pkexec");
        arguments = {QStringLiteral("smbpasswd"), QStringLiteral("-s"), QStringLiteral("-a"), m_userName};
    }

    m_busy = true;
    emit busyChanged();
    m_passwordProcess = new QProcess(this);
    connect(m_passwordProcess, &QProcess::started, this, [this, password] {
        m_passwordProcess->write(password.toUtf8() + '\n' + password.toUtf8() + '\n');
        m_passwordProcess->closeWriteChannel();
    });
    connect(m_passwordProcess, &QProcess::errorOccurred, this,
            [this](QProcess::ProcessError error) {
                if (error != QProcess::FailedToStart)
                    return;
                m_passwordProcess->deleteLater();
                m_passwordProcess = nullptr;
                m_busy = false;
                emit busyChanged();
                setError(tr("Couldn't run smbpasswd."));
            });
    connect(m_passwordProcess, &QProcess::finished, this,
            [this](int code, QProcess::ExitStatus status) {
                const QString errors =
                    QString::fromUtf8(m_passwordProcess->readAllStandardError()).trimmed();
                m_passwordProcess->deleteLater();
                m_passwordProcess = nullptr;
                m_busy = false;
                emit busyChanged();
                if (code == 0 && status == QProcess::NormalExit)
                    setNotice(tr("Samba password set for %1.").arg(m_userName));
                else
                    setError(errors.isEmpty() ? tr("The password was not set.") : errors);
            });
    m_passwordProcess->start(program, arguments);
}

void Backend::openFolder(const QString &path) const {
    if (QFileInfo(path).isDir())
        QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

void Backend::copyToClipboard(const QString &text) const {
    if (auto *clipboard = QGuiApplication::clipboard())
        clipboard->setText(text);
}

QString Backend::shareAddress(const QString &name) const {
    QString host = QSysInfo::machineHostName();
    const QList<QHostAddress> addresses = QNetworkInterface::allAddresses();
    for (const QHostAddress &address : addresses) {
        if (address.protocol() == QAbstractSocket::IPv4Protocol && !address.isLoopback()
            && !address.toString().startsWith(QLatin1String("169.254."))) {
            host = address.toString();
            break;
        }
    }
    QUrl url;
    url.setScheme(QStringLiteral("smb"));
    url.setHost(host);
    url.setPath("/" + name);
    return url.toString();
}
