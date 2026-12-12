#pragma once

#include <QString>

// What `smbshare --apply <file>` does as root: put the generated smb.conf in
// place (keeping a backup) and restart Samba. The GUI never writes to /etc
// itself; it asks pkexec to run this.
namespace Applier {

// Backs up targetPath when it exists, then atomically replaces it with the
// contents of sourcePath. Returns false with a reason in error.
bool applyConfig(const QString &sourcePath, const QString &targetPath, QString *error);

// Enables and restarts smb.service, so Samba picks up the new config.
bool restartSamba(QString *error);

} // namespace Applier
