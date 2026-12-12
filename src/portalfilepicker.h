#pragma once

#include <QVariantMap>

#include "filepicker.h"

class QDBusPendingCallWatcher;

// The XDG desktop portal's folder chooser over D-Bus, so the dialog is the
// desktop's own. Adapted from Omacut's portalfilepicker (MIT, David Heinemeier
// Hansson): it listens for the response before asking, survives a portal that
// stops answering, and ignores a late reply for a request already replaced.
class PortalFilePicker : public FilePicker {
    Q_OBJECT

public:
    explicit PortalFilePicker(QObject *parent = nullptr);
    ~PortalFilePicker() override;

    void pickFolder(const QString &title) override;

private slots:
    void handleResponse(uint response, const QVariantMap &results);

private:
    bool connectToRequestPath(const QString &path);
    void clearPending();
    void closePendingRequest();

    QString m_pendingPath;
    bool m_pending = false;
    int m_pendingGeneration = 0;
    QDBusPendingCallWatcher *m_pendingWatcher = nullptr;
};
