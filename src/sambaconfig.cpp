#include "sambaconfig.h"

#include <QRegularExpression>

namespace {

// "   read only = no" as its normalized key and value. Lines that aren't
// settings (comments, blank lines) don't match.
bool splitKeyValue(const QString &line, QString *key, QString *value) {
    const int equal = line.indexOf('=');
    if (equal <= 0)
        return false;
    const QString name = line.left(equal).trimmed().toLower().simplified();
    if (name.isEmpty() || name.startsWith('#') || name.startsWith(';'))
        return false;
    *key = name;
    *value = line.mid(equal + 1).trimmed();
    return true;
}

QString value(const QStringList &lines, const QString &wanted) {
    for (const QString &line : lines) {
        QString key, setting;
        if (splitKeyValue(line, &key, &setting) && key == wanted)
            return setting;
    }
    return {};
}

bool truthy(const QString &setting) {
    const QString value = setting.trimmed().toLower();
    return value == "yes" || value == "true" || value == "1" || value == "on";
}

void setKey(QStringList *lines, const QString &key, const QString &newValue) {
    bool replaced = false;
    for (int i = 0; i < lines->size();) {
        QString name, setting;
        if (splitKeyValue(lines->at(i), &name, &setting) && name == key) {
            if (replaced) {
                lines->removeAt(i);
                continue;
            }
            (*lines)[i] = "   " + key + " = " + newValue;
            replaced = true;
        }
        ++i;
    }
    if (replaced)
        return;
    // Before the trailing blank line, so the section keeps its shape.
    int at = lines->size();
    while (at > 0 && lines->at(at - 1).trimmed().isEmpty())
        --at;
    lines->insert(at, "   " + key + " = " + newValue);
}

void removeKey(QStringList *lines, const QString &key) {
    for (int i = 0; i < lines->size();) {
        QString name, setting;
        if (splitKeyValue(lines->at(i), &name, &setting) && name == key)
            lines->removeAt(i);
        else
            ++i;
    }
}

} // namespace

SambaConfig SambaConfig::parse(const QString &text) {
    SambaConfig config;
    Section *current = nullptr;
    for (QString line : text.split('\n')) {
        if (line.endsWith('\r'))
            line.chop(1);
        const QString trimmed = line.trimmed();
        if (trimmed.size() > 2 && trimmed.startsWith('[') && trimmed.endsWith(']')) {
            config.m_sections.append({trimmed.mid(1, trimmed.size() - 2), {}});
            current = &config.m_sections.last();
        } else if (current) {
            current->lines.append(line);
        } else {
            config.m_preamble.append(line);
        }
    }
    return config;
}

QString SambaConfig::text() const {
    QStringList out = m_preamble;
    for (const Section &section : m_sections) {
        out.append("[" + section.name + "]");
        out.append(section.lines);
    }
    QString text = out.join('\n');
    if (!text.endsWith('\n'))
        text.append('\n');
    return text;
}

QList<SambaShare> SambaConfig::shares() const {
    QList<SambaShare> shares;
    for (const Section &section : m_sections) {
        if (section.name.compare("global", Qt::CaseInsensitive) == 0)
            continue;
        SambaShare share;
        share.name = section.name;
        share.path = value(section.lines, "path");
        if (share.path.isEmpty())
            share.path = value(section.lines, "directory");
        share.guest = truthy(value(section.lines, "guest ok")) || truthy(value(section.lines, "public"));
        const QString readOnly = value(section.lines, "read only");
        if (!readOnly.isEmpty())
            share.readOnly = truthy(readOnly);
        else if (!value(section.lines, "writeable").isEmpty())
            share.readOnly = !truthy(value(section.lines, "writeable"));
        else if (!value(section.lines, "writable").isEmpty())
            share.readOnly = !truthy(value(section.lines, "writable"));
        shares.append(share);
    }
    return shares;
}

bool SambaConfig::contains(const QString &name) const {
    return find(name) != nullptr;
}

SambaConfig::Section *SambaConfig::find(const QString &name) {
    for (Section &section : m_sections)
        if (section.name.compare(name, Qt::CaseInsensitive) == 0)
            return &section;
    return nullptr;
}

const SambaConfig::Section *SambaConfig::find(const QString &name) const {
    for (const Section &section : m_sections)
        if (section.name.compare(name, Qt::CaseInsensitive) == 0)
            return &section;
    return nullptr;
}

void SambaConfig::ensureGlobal() {
    if (find("global"))
        return;
    Section global;
    global.name = "global";
    global.lines = {
        "   workgroup = WORKGROUP",
        "   server string = Samba Server",
        "   server role = standalone server",
        "   log file = /var/log/samba/log.%m",
        "   max log size = 50",
    };
    m_sections.prepend(global);
}

void SambaConfig::ensureGuestMapping() {
    ensureGlobal();
    Section *global = find("global");
    setKey(&global->lines, "map to guest", "Bad User");
}

QString SambaConfig::nameProblem(const QString &name) {
    if (name.isEmpty())
        return "empty";
    if (name != name.trimmed())
        return "spaces";
    if (name.size() > 80)
        return "long";
    static const QRegularExpression forbidden(R"([\[\]/\\:*?"<>|])");
    if (name.contains(forbidden))
        return "characters";
    if (name.compare("global", Qt::CaseInsensitive) == 0)
        return "reserved";
    return {};
}

void SambaConfig::writeShare(Section &section, const SambaShare &share, const QString &userName) {
    setKey(&section.lines, "path", share.path);
    setKey(&section.lines, "browseable", "yes");
    setKey(&section.lines, "read only", share.readOnly ? "yes" : "no");
    removeKey(&section.lines, "writeable");
    removeKey(&section.lines, "writable");
    if (share.guest) {
        setKey(&section.lines, "guest ok", "yes");
        removeKey(&section.lines, "public");
        removeKey(&section.lines, "valid users");
        setKey(&section.lines, "force user", userName);
    } else {
        setKey(&section.lines, "guest ok", "no");
        removeKey(&section.lines, "public");
        removeKey(&section.lines, "force user");
        setKey(&section.lines, "valid users", userName);
    }
}

bool SambaConfig::addShare(const SambaShare &share, const QString &userName, QString *error) {
    const QString problem = nameProblem(share.name);
    if (!problem.isEmpty()) {
        if (error)
            *error = problem;
        return false;
    }
    if (contains(share.name)) {
        if (error)
            *error = "duplicate";
        return false;
    }
    ensureGlobal();
    if (share.guest)
        ensureGuestMapping();
    Section section;
    section.name = share.name;
    writeShare(section, share, userName);
    if (!m_sections.isEmpty() && !m_sections.last().lines.isEmpty()
        && !m_sections.last().lines.last().trimmed().isEmpty())
        m_sections.last().lines.append(QString());
    m_sections.append(section);
    return true;
}

bool SambaConfig::updateShare(const QString &name, const SambaShare &share, const QString &userName,
                              QString *error) {
    const QString problem = nameProblem(share.name);
    if (!problem.isEmpty()) {
        if (error)
            *error = problem;
        return false;
    }
    if (!contains(name)) {
        if (error)
            *error = "missing";
        return false;
    }
    // Before find(): creating [global] moves the list.
    if (share.guest)
        ensureGuestMapping();
    Section *section = find(name);
    const Section *clash = find(share.name);
    if (clash && clash != section) {
        if (error)
            *error = "duplicate";
        return false;
    }
    section->name = share.name;
    writeShare(*section, share, userName);
    return true;
}

bool SambaConfig::removeShare(const QString &name) {
    for (int i = 0; i < m_sections.size(); ++i) {
        if (m_sections.at(i).name.compare(name, Qt::CaseInsensitive) == 0) {
            m_sections.removeAt(i);
            return true;
        }
    }
    return false;
}
