#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include <unistd.h>

#include "applier.h"
#include "backend.h"
#include "filepicker.h"
#include "sambaconfig.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

QString readFile(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

// An executable that copies the generated config (%1) over the real one, as
// pkexec and --apply would.
QString fakeApply(const QString &directory) {
    const QString script = directory + "/apply.sh";
    write(script, "#!/bin/sh\ncp \"$1\" \"$2\"\n");
    QFile::setPermissions(script, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return script;
}

// The folder picker, answered by the test instead of the desktop portal.
class FakePicker : public FilePicker {
public:
    void pickFolder(const QString &) override {
        emit folderSelected(QUrl::fromLocalFile(picked));
    }
    QString picked;
};

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

} // namespace

class SambaSharesTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Material");
        // The shares' force user and valid users come from the local account.
        qputenv("USER", "tester");
    }

    void configParsesShares() {
        const SambaConfig config = SambaConfig::parse("# a comment\n"
                                                      "[global]\n"
                                                      "   workgroup = WORKGROUP\n"
                                                      "\n"
                                                      "[Documents]\n"
                                                      "   path = /home/tester/Documents\n"
                                                      "   guest ok = yes\n"
                                                      "   read only = no\n"
                                                      "\n"
                                                      "[Media]\n"
                                                      "   path = /srv/media\n"
                                                      "   public = yes\n"
                                                      "   writeable = yes\n"
                                                      "\n"
                                                      "[Private]\n"
                                                      "   path = /srv/private\n");
        QCOMPARE(config.shares().size(), 3);
        QCOMPARE(config.shares()[0].name, QString("Documents"));
        QCOMPARE(config.shares()[0].path, QString("/home/tester/Documents"));
        QVERIFY(config.shares()[0].guest);
        QVERIFY(!config.shares()[0].readOnly);
        QCOMPARE(config.shares()[1].path, QString("/srv/media"));
        QVERIFY(config.shares()[1].guest);
        QVERIFY(!config.shares()[1].readOnly);
        // Samba's default is read-only.
        QVERIFY(config.shares()[2].readOnly);
        QVERIFY(!config.shares()[2].guest);
    }

    void configKeepsItsLines() {
        const QString text = "# a comment\n"
                             "[global]\n"
                             "   workgroup = WORKGROUP\n"
                             "\n"
                             "[Share]\n"
                             "   path = /srv/share\n"
                             "   ; keep me\n"
                             "   veto files = /lost+found/\n";
        QCOMPARE(SambaConfig::parse(text).text(), text);
    }

    void configAddsAShare() {
        SambaConfig config;
        QString error;
        QVERIFY2(config.addShare({"Photos", "/home/tester/Pictures", true, false}, "tester", &error),
                 qPrintable(error));
        QVERIFY(error.isEmpty());
        const QString text = config.text();
        QVERIFY(text.contains("[global]"));
        QVERIFY(text.contains("map to guest = Bad User"));
        QVERIFY(text.contains("[Photos]"));
        QVERIFY(text.contains("path = /home/tester/Pictures"));
        QVERIFY(text.contains("guest ok = yes"));
        QVERIFY(text.contains("read only = no"));
        QVERIFY(text.contains("force user = tester"));
        QVERIFY(!text.contains("valid users"));

        const SambaConfig reparsed = SambaConfig::parse(text);
        QCOMPARE(reparsed.shares().size(), 1);
        QVERIFY(reparsed.shares()[0].guest);
        QVERIFY(!reparsed.shares()[0].readOnly);
    }

    void configAddsAPasswordShare() {
        SambaConfig config = SambaConfig::parse("[global]\n"
                                                "   map to guest = Bad User\n");
        QVERIFY(config.addShare({"Work", "/srv/work", false, true}, "tester"));
        const QString text = config.text();
        QVERIFY(text.contains("valid users = tester"));
        QVERIFY(!text.contains("force user"));
        QVERIFY(text.contains("read only = yes"));
        QVERIFY(text.contains("guest ok = no"));
    }

    void configUpdatesAShare() {
        SambaConfig config = SambaConfig::parse("[Photos]\n"
                                                "   path = /old\n"
                                                "   guest ok = yes\n"
                                                "   force user = tester\n"
                                                "   read only = no\n");
        QVERIFY(config.updateShare("Photos", {"Images", "/new", false, true}, "tester"));
        const QString text = config.text();
        QVERIFY(text.contains("[Images]"));
        QVERIFY(!text.contains("[Photos]"));
        QVERIFY(text.contains("path = /new"));
        QVERIFY(text.contains("valid users = tester"));
        QVERIFY(!text.contains("force user"));
        QVERIFY(text.contains("read only = yes"));
    }

    void configRemovesAShare() {
        SambaConfig config = SambaConfig::parse("[One]\n"
                                                "   path = /one\n"
                                                "\n"
                                                "[Two]\n"
                                                "   path = /two\n");
        QVERIFY(config.removeShare("one"));
        QVERIFY(!config.contains("One"));
        QVERIFY(config.contains("Two"));
        QVERIFY(config.text().contains("path = /two"));
        QVERIFY(!config.text().contains("path = /one"));
        QVERIFY(!config.removeShare("One"));
    }

    void configRejectsBadNames() {
        QCOMPARE(SambaConfig::nameProblem(""), QString("empty"));
        QCOMPARE(SambaConfig::nameProblem(" padded"), QString("spaces"));
        QCOMPARE(SambaConfig::nameProblem("a/b"), QString("characters"));
        QCOMPARE(SambaConfig::nameProblem(QString(81, 'a')), QString("long"));
        QCOMPARE(SambaConfig::nameProblem("Global"), QString("reserved"));
        QVERIFY(SambaConfig::nameProblem("Photos 2026").isEmpty());

        SambaConfig config;
        QVERIFY(config.addShare({"A", "/a", false, true}, "tester"));
        QString error;
        QVERIFY(!config.addShare({"a", "/b", false, true}, "tester", &error));
        QCOMPARE(error, QString("duplicate"));
    }

    void applierWritesAndBacksUp() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/generated.conf", "[global]\n   workgroup = TEST\n"));
        QVERIFY(write(dir.path() + "/smb.conf", "[global]\n   workgroup = OLD\n"));
        QFile::setPermissions(dir.path() + "/smb.conf",
                              QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup);

        QString error;
        QVERIFY2(Applier::applyConfig(dir.path() + "/generated.conf", dir.path() + "/smb.conf", &error),
                 qPrintable(error));
        QCOMPARE(readFile(dir.path() + "/smb.conf"), QString("[global]\n   workgroup = TEST\n"));
        // The replaced file keeps its permissions (Qt spells the user bits
        // twice, as Owner and User, so check the meaningful classes).
        const QFile::Permissions permissions = QFileInfo(dir.path() + "/smb.conf").permissions();
        QVERIFY(permissions.testFlag(QFile::ReadGroup));
        QVERIFY(!permissions.testFlag(QFile::WriteGroup));
        QVERIFY(!permissions.testFlag(QFile::ReadOther));

        const QFileInfoList backups = QDir(dir.path()).entryInfoList({"smb.conf.bak-*"}, QDir::Files);
        QCOMPARE(backups.size(), 1);
        QCOMPARE(readFile(backups.first().filePath()), QString("[global]\n   workgroup = OLD\n"));
    }

    void applierRefusesAMissingSource() {
        QTemporaryDir dir;
        QString error;
        QVERIFY(!Applier::applyConfig(dir.path() + "/nope.conf", dir.path() + "/smb.conf", &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!QFile::exists(dir.path() + "/smb.conf"));
    }

    void applierKeepsTheOldConfigWhenTheBackupFails() {
        // Root can write anywhere, so there is nothing to refuse.
        if (geteuid() == 0)
            QSKIP("permissions don't stop root");
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/generated.conf", "new\n"));
        QVERIFY(write(dir.path() + "/smb.conf", "old\n"));
        QVERIFY(QFile::setPermissions(dir.path(), QFile::ReadOwner | QFile::ExeOwner));

        QString error;
        QVERIFY(!Applier::applyConfig(dir.path() + "/generated.conf", dir.path() + "/smb.conf", &error));
        QVERIFY(!error.isEmpty());

        QVERIFY(QFile::setPermissions(dir.path(),
                                      QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
        QCOMPARE(readFile(dir.path() + "/smb.conf"), QString("old\n"));
    }

    void backendListsShares() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/smb.conf", "[global]\n"
                                                "\n"
                                                "[Photos]\n"
                                                "   path = /tmp\n"
                                                "   guest ok = yes\n"));
        Backend backend(dir.path() + "/smb.conf");
        QCOMPARE(backend.shares().size(), 1);
        const QVariantMap share = backend.shares().first().toMap();
        QCOMPARE(share.value("name").toString(), QString("Photos"));
        QVERIFY(share.value("guest").toBool());
        QVERIFY(share.value("exists").toBool());
        QCOMPARE(backend.userName(), QString("tester"));
    }

    void backendAddsShareThroughTheApplyCommand() {
        QTemporaryDir dir;
        const QString configPath = dir.path() + "/smb.conf";
        QVERIFY(write(configPath, "[global]\n   workgroup = WORKGROUP\n"));
        QVERIFY(QDir(dir.path()).mkpath("Shared folder"));

        Backend backend(configPath);
        backend.setApplyCommand(fakeApply(dir.path()), {"%1", configPath});
        backend.addShare(dir.path() + "/Shared folder", "Shared", false, false);
        QTRY_VERIFY(!backend.busy());

        QVERIFY2(backend.error().isEmpty(), qPrintable(backend.error()));
        QVERIFY(!backend.notice().isEmpty());
        QCOMPARE(backend.shares().size(), 1);
        const QVariantMap share = backend.shares().first().toMap();
        QCOMPARE(share.value("name").toString(), QString("Shared"));
        QCOMPARE(share.value("path").toString(), dir.path() + "/Shared folder");
        QVERIFY(!share.value("guest").toBool());
        QVERIFY(!share.value("readOnly").toBool());
        QVERIFY(readFile(configPath).contains("[Shared]"));
        QVERIFY(readFile(configPath).contains("valid users = tester"));
    }

    void backendRemovesAShare() {
        QTemporaryDir dir;
        const QString configPath = dir.path() + "/smb.conf";
        QVERIFY(write(configPath, "[global]\n\n[Old]\n   path = /tmp\n"));

        Backend backend(configPath);
        backend.setApplyCommand(fakeApply(dir.path()), {"%1", configPath});
        backend.removeShare("Old");
        QTRY_VERIFY(!backend.busy());

        QVERIFY2(backend.error().isEmpty(), qPrintable(backend.error()));
        QVERIFY(backend.shares().isEmpty());
        QVERIFY(!readFile(configPath).contains("[Old]"));
    }

    void backendRefusesAMissingFolder() {
        QTemporaryDir dir;
        Backend backend(dir.path() + "/smb.conf");
        backend.addShare(dir.path() + "/nope", "Nope", false, true);
        QVERIFY(!backend.error().isEmpty());
        QVERIFY(backend.shares().isEmpty());
    }

    void backendTakesTheConfigPathFromTheEnvironment() {
        QTemporaryDir dir;
        qputenv("SMBSHARE_CONFIG", (dir.path() + "/smb.conf").toUtf8());
        Backend backend;
        qunsetenv("SMBSHARE_CONFIG");
        QCOMPARE(backend.configPath(), dir.path() + "/smb.conf");
    }

    void backendPicksAFolder() {
        QTemporaryDir dir;
        auto *picker = new FakePicker;
        picker->picked = "/tmp/picked";
        Backend backend(dir.path() + "/smb.conf", picker);
        QSignalSpy spy(&backend, &Backend::folderPicked);
        backend.chooseFolder();
        QCOMPARE(spy.count(), 1);
        QCOMPARE(spy.first().first().toString(), QString("/tmp/picked"));
    }

    void backendTakesAStartupFolder() {
        QTemporaryDir dir;
        Backend backend(dir.path() + "/smb.conf");
        QCOMPARE(backend.startupFolder(), QString());
        backend.setStartupFolder(dir.path());
        QCOMPARE(backend.startupFolder(), QDir(dir.path()).absolutePath());
        // Not a folder: the startup folder stays as it was.
        backend.setStartupFolder(dir.path() + "/missing");
        QCOMPARE(backend.startupFolder(), QDir(dir.path()).absolutePath());
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowLoadsAndAnswersTheKeyboard() {
        // A temp language, theme and config, so the test never depends on the
        // desktop's.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/smb.conf", "[global]\n"
                                                "\n"
                                                "[Photos]\n"
                                                "   path = /tmp\n"
                                                "   guest ok = yes\n"
                                                "   read only = no\n"));
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        Backend backend(dir.path() + "/smb.conf");
        backend.setStartupFolder(dir.path());

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));

        auto *list = item(window->contentItem(), "shareList");
        QVERIFY(list);
        QCOMPARE(list->property("count").toInt(), 1);
        list->setProperty("currentIndex", 0);

        auto *title = item(window->contentItem(), "shareTitle");
        QVERIFY(title);
        QCOMPARE(title->property("text").toString(), QString("Photos"));

        auto *address = item(window->contentItem(), "shareAddress");
        QVERIFY(address);
        QVERIFY(address->property("text").toString().startsWith("smb://"));
        QVERIFY(address->property("text").toString().endsWith("/Photos"));

        // N opens the share dialog, Escape closes it.
        auto *shareDialog = window->findChild<QObject *>("shareDialog");
        QVERIFY(shareDialog);
        // The startup folder already has the dialog open, ready to share it.
        QTRY_VERIFY(shareDialog->property("opened").toBool());
        QCOMPARE(shareDialog->property("folderPath").toString(), dir.path());
        QCOMPARE(shareDialog->property("suggestedName").toString(), backend.defaultNameFor(dir.path()));
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!shareDialog->property("visible").toBool());

        // N opens it again, empty.
        QTest::keyClick(window, Qt::Key_N);
        QTRY_VERIFY(shareDialog->property("opened").toBool());
        QCOMPARE(shareDialog->property("folderPath").toString(), QString());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!shareDialog->property("visible").toBool());

        // ? shows the shortcuts.
        auto *help = window->findChild<QObject *>("help");
        QVERIFY(help);
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }
};

QTEST_MAIN(SambaSharesTests)
#include "smbshare_tests.moc"
