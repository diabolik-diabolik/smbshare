#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// One share section of an smb.conf.
struct SambaShare {
    QString name;
    QString path;
    bool guest = false;
    bool readOnly = true;
};

// An smb.conf kept as its own lines, so comments, includes and options the app
// doesn't understand survive every edit. Only the sections and keys the app
// manages are touched.
class SambaConfig {
public:
    static SambaConfig parse(const QString &text);

    QString text() const;
    QList<SambaShare> shares() const;
    bool contains(const QString &name) const;

    // Creates [global] with working defaults when it is missing, and lets
    // anonymous users in as the guest account, which guest ok needs.
    void ensureGlobal();
    void ensureGuestMapping();

    bool addShare(const SambaShare &share, const QString &userName, QString *error = nullptr);
    bool updateShare(const QString &name, const SambaShare &share, const QString &userName,
                     QString *error = nullptr);
    bool removeShare(const QString &name);

    // A code for why the name can't be used ("empty", "spaces", "long",
    // "characters", "reserved"), or empty when it can.
    static QString nameProblem(const QString &name);

private:
    struct Section {
        QString name;
        QStringList lines;
    };

    Section *find(const QString &name);
    const Section *find(const QString &name) const;
    void writeShare(Section &section, const SambaShare &share, const QString &userName);

    QStringList m_preamble;
    QList<Section> m_sections;
};
