#include "applier.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QSaveFile>

namespace {

// Five is enough to undo a mistake without piling up forever.
constexpr int keptBackups = 5;

void pruneBackups(const QString &targetPath) {
    const QFileInfo target(targetPath);
    const QDir directory = target.absoluteDir();
    const QString prefix = target.fileName() + ".bak-";
    const QFileInfoList backups =
        directory.entryInfoList({prefix + "*"}, QDir::Files, QDir::Name | QDir::Reversed);
    for (int i = keptBackups; i < backups.size(); ++i)
        QFile::remove(backups.at(i).absoluteFilePath());
}

} // namespace

bool Applier::applyConfig(const QString &sourcePath, const QString &targetPath, QString *error) {
    QFile source(sourcePath);
    if (!source.open(QIODevice::ReadOnly)) {
        *error = "Can't read " + sourcePath + ": " + source.errorString();
        return false;
    }
    const QByteArray contents = source.readAll();
    source.close();
    if (contents.isEmpty()) {
        *error = "The generated configuration is empty.";
        return false;
    }

    const QFileInfo target(targetPath);
    if (!QDir().mkpath(target.absolutePath())) {
        *error = "Can't create " + target.absolutePath();
        return false;
    }

    if (target.exists()) {
        const QString backup =
            targetPath + ".bak-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
        if (!QFile::copy(targetPath, backup)) {
            *error = "Can't back up " + targetPath;
            return false;
        }
        pruneBackups(targetPath);
    }

    // QSaveFile writes beside the target and renames, so a failure leaves the
    // old config untouched, never truncated.
    QSaveFile destination(targetPath);
    destination.setDirectWriteFallback(false);
    if (!destination.open(QIODevice::WriteOnly)) {
        *error = "Can't write " + targetPath + ": " + destination.errorString();
        return false;
    }
    destination.write(contents);
    if (!destination.commit()) {
        *error = "Can't write " + targetPath + ": " + destination.errorString();
        return false;
    }
    return true;
}

bool Applier::restartSamba(QString *error) {
    QProcess process;
    process.start("systemctl", {"enable", "smb"});
    if (!process.waitForFinished(30000) || process.exitStatus() != QProcess::NormalExit
        || process.exitCode() != 0) {
        *error = "systemctl enable smb: "
            + QString::fromUtf8(process.readAllStandardError()).trimmed();
        return false;
    }
    process.start("systemctl", {"restart", "smb"});
    if (!process.waitForFinished(30000) || process.exitStatus() != QProcess::NormalExit
        || process.exitCode() != 0) {
        *error = "systemctl restart smb: "
            + QString::fromUtf8(process.readAllStandardError()).trimmed();
        return false;
    }
    return true;
}
