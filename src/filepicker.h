#pragma once

#include <QObject>
#include <QUrl>

// The one thing the app needs from the desktop: picking a folder. The portal
// implementation is the real one; tests inject a fake.
class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    ~FilePicker() override = default;

    virtual void pickFolder(const QString &title) = 0;

signals:
    void folderSelected(const QUrl &url);
    void failed(const QString &message);
};
