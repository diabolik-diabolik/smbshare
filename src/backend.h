#pragma once

#include <QObject>
#include <QProcess>
#include <QStringList>
#include <QVariantList>

#include "sambaconfig.h"

class FilePicker;
class QTemporaryFile;

// The app's state and work: the shares in smb.conf, the service status, and
// applying edits through pkexec. QML shows it and calls it.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList shares READ shares NOTIFY sharesChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(QString error READ error NOTIFY messageChanged)
    Q_PROPERTY(QString notice READ notice NOTIFY messageChanged)
    Q_PROPERTY(QString serviceState READ serviceState NOTIFY serviceChanged)
    Q_PROPERTY(bool serviceActive READ serviceActive NOTIFY serviceChanged)
    Q_PROPERTY(QString userName READ userName CONSTANT)
    Q_PROPERTY(QString configPath READ configPath CONSTANT)
    Q_PROPERTY(QString startupFolder READ startupFolder WRITE setStartupFolder NOTIFY startupFolderChanged)

public:
    explicit Backend(const QString &configPath = {}, FilePicker *picker = nullptr,
                     QObject *parent = nullptr);
    ~Backend() override;

    QVariantList shares() const { return m_shares; }
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }
    QString notice() const { return m_notice; }
    QString serviceState() const { return m_serviceState; }
    bool serviceActive() const { return m_serviceState == QLatin1String("active"); }
    QString userName() const { return m_userName; }
    QString configPath() const { return m_configPath; }
    // A folder to start the share dialog with, from `smbshare <folder>` or a
    // file manager's custom action.
    QString startupFolder() const { return m_startupFolder; }
    void setStartupFolder(const QString &folder);

    // Tests apply the generated config without pkexec: arguments replace %1
    // with the generated file, e.g. a script that copies it into place.
    void setApplyCommand(const QString &program, const QStringList &arguments);
    // Tests capture the password sent to smbpasswd, which reads it on stdin.
    void setPasswordCommand(const QString &program, const QStringList &arguments);

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void chooseFolder();
    Q_INVOKABLE QString defaultNameFor(const QString &folder) const;
    Q_INVOKABLE void addShare(const QString &folder, const QString &name, bool guest, bool readOnly);
    Q_INVOKABLE void updateShare(const QString &originalName, const QString &folder, const QString &name,
                                 bool guest, bool readOnly);
    Q_INVOKABLE void removeShare(const QString &name);
    Q_INVOKABLE void setSambaPassword(const QString &password);
    Q_INVOKABLE void openFolder(const QString &path) const;
    Q_INVOKABLE void copyToClipboard(const QString &text) const;
    Q_INVOKABLE QString shareAddress(const QString &name) const;
    Q_INVOKABLE void clearMessage();

signals:
    void sharesChanged();
    void busyChanged();
    void messageChanged();
    void serviceChanged();
    void folderPicked(const QString &path);
    void startupFolderChanged();

private:
    void load();
    void updateShares();
    void queryService();
    void setError(const QString &message);
    void setNotice(const QString &message);
    void apply(const QString &configText, const QString &successMessage);
    void finishApply(int exitCode, QProcess::ExitStatus status);
    QString nameErrorText(const QString &code) const;
    bool validShare(const QString &folder, const QString &name, const QString &exceptName);

    QString m_configPath;
    SambaConfig m_config;
    QVariantList m_shares;
    QString m_userName;
    QString m_startupFolder;
    FilePicker *m_picker = nullptr;
    QString m_error;
    QString m_notice;
    QString m_serviceState = QStringLiteral("unknown");
    bool m_busy = false;

    QString m_applyProgram;
    QStringList m_applyArguments;
    QTemporaryFile *m_pendingFile = nullptr;
    QProcess *m_applyProcess = nullptr;
    QString m_pendingMessage;

    QProcess *m_serviceProcess = nullptr;

    QString m_passwordProgram;
    QStringList m_passwordArguments;
    QProcess *m_passwordProcess = nullptr;
};
