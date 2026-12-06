// Omadisk test suite: the backend in OMADISK_DEMO mode (no system bus needed),
// the theme and translator against temp files, and the i18n catalogs and
// resources against the sources.

#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "theme.h"
#include "translator.h"

namespace {

QString writeFile(QTemporaryDir &dir, const QString &name, const QByteArray &content) {
    const QString path = dir.filePath(name);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return {};
    file.write(content);
    return path;
}

QJsonObject loadCatalog(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

QStringList placeholders(const QString &text) {
    static const QRegularExpression re(QStringLiteral("%[0-9]+"));
    QStringList found;
    auto it = re.globalMatch(text);
    while (it.hasNext())
        found << it.next().captured(0);
    found.removeDuplicates();
    found.sort();
    return found;
}

} // namespace

class OmadiskTests : public QObject {
    Q_OBJECT

private slots:
    void backendDemoMode();
    void themeReadsColorsToml();
    void translatorStatics();
    void translatorCatalog();
    void catalogParity();
    void resourcesCoverSources();
};

void OmadiskTests::backendDemoMode() {
    qputenv("OMADISK_DEMO", "1");
    Backend backend;
    qunsetenv("OMADISK_DEMO");

    QVERIFY(backend.demoMode());
    QCOMPARE(backend.drives().size(), 1);

    const QVariantMap drive = backend.drives().constFirst().toMap();
    QCOMPARE(drive.value(QStringLiteral("model")).toString(), QStringLiteral("Omarchy Demo Drive"));
    QCOMPARE(drive.value(QStringLiteral("device")).toString(), QStringLiteral("/dev/sdb"));
    QCOMPARE(backend.selectedPath(), drive.value(QStringLiteral("objectPath")).toString());

    const QVariantMap selected = backend.selectedDrive();
    QCOMPARE(selected.value(QStringLiteral("model")).toString(), QStringLiteral("Omarchy Demo Drive"));

    const QVariantList partitions = backend.partitions();
    QCOMPARE(partitions.size(), 2);
    QCOMPARE(partitions.constFirst().toMap().value(QStringLiteral("label")).toString(), QStringLiteral("Archive"));
    QCOMPARE(partitions.constLast().toMap().value(QStringLiteral("filesystem")).toString(), QStringLiteral("btrfs"));

    // Selecting the same path again is a no-op, not an error.
    backend.setSelectedPath(backend.selectedPath());
    QCOMPARE(backend.selectedPath(), drive.value(QStringLiteral("objectPath")).toString());

    QVERIFY(!backend.busy());
    QVERIFY(!backend.status().isEmpty());
}

void OmadiskTests::themeReadsColorsToml() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(QDir().mkpath(dir.path() + QStringLiteral("/theme")));
    writeFile(dir, QStringLiteral("theme/colors.toml"),
              "mode = \"light\"\n"
              "accent = \"#FFD60A\"\n"
              "background = \"#FFFFFF\" # trailing comments parse too\n"
              "foreground = \"#101010\"\n");

    Theme theme(dir.path());
    QCOMPARE(theme.accent(), QColor("#FFD60A"));
    QCOMPARE(theme.background(), QColor("#FFFFFF"));
    QCOMPARE(theme.foreground(), QColor("#101010"));
    QVERIFY(theme.light());

    // Without a mode line the theme reads as dark.
    QTemporaryDir dark;
    QVERIFY(dark.isValid());
    QVERIFY(QDir().mkpath(dark.path() + QStringLiteral("/theme")));
    writeFile(dark, QStringLiteral("theme/colors.toml"), "accent = \"#8AB4F8\"\n");
    Theme darkTheme(dark.path());
    QVERIFY(!darkTheme.light());
    QCOMPARE(darkTheme.accent(), QColor("#8AB4F8"));
}

void OmadiskTests::translatorStatics() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString lang = writeFile(dir, QStringLiteral("language"), "it\n");
    QCOMPARE(Translator::readLanguage(lang), QStringLiteral("it"));
    QCOMPARE(Translator::readLanguage(dir.filePath(QStringLiteral("missing"))), QStringLiteral("en"));
    QCOMPARE(Translator::readLanguage(writeFile(dir, QStringLiteral("bad"), "not a code!\n")), QStringLiteral("en"));
    QCOMPARE(Translator::readLanguage(writeFile(dir, QStringLiteral("br"), "pt-BR\n")), QStringLiteral("pt-BR"));

    QCOMPARE(Translator::pluralCategory(QStringLiteral("en"), 1), QStringLiteral("one"));
    QCOMPARE(Translator::pluralCategory(QStringLiteral("en"), 2), QStringLiteral("other"));
    QCOMPARE(Translator::pluralCategory(QStringLiteral("it"), 1), QStringLiteral("one"));
    QCOMPARE(Translator::pluralCategory(QStringLiteral("ar"), 0), QStringLiteral("zero"));
    QCOMPARE(Translator::pluralCategory(QStringLiteral("ar"), 2), QStringLiteral("two"));
    QCOMPARE(Translator::pluralCategory(QStringLiteral("ar"), 5), QStringLiteral("few"));
    QCOMPARE(Translator::pluralCategory(QStringLiteral("ar"), 11), QStringLiteral("many"));
}

void OmadiskTests::translatorCatalog() {
    const QString i18n = QStringLiteral(OMADISK_SOURCE_DIR) + QStringLiteral("/src/i18n");
    const QJsonObject italian = loadCatalog(i18n + QStringLiteral("/it.json"));
    QVERIFY(!italian.isEmpty());
    const QString source = italian.constBegin().key();

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString langFile = writeFile(dir, QStringLiteral("language"), "it\n");
    Translator translator(langFile, i18n);
    QCOMPARE(translator.language(), QStringLiteral("it"));
    QCOMPARE(translator.translate("Backend", source.toUtf8().constData()), italian.value(source).toString());

    // English has no translation loaded, so the source text comes back.
    const QString enFile = writeFile(dir, QStringLiteral("en-language"), "en\n");
    Translator english(enFile, i18n);
    QCOMPARE(english.translate("Backend", source.toUtf8().constData()), source);
}

void OmadiskTests::catalogParity() {
    const QString i18n = QStringLiteral(OMADISK_SOURCE_DIR) + QStringLiteral("/src/i18n");
    const QJsonObject english = loadCatalog(i18n + QStringLiteral("/en.json"));
    QVERIFY(!english.isEmpty());

    const QDir dir(i18n);
    const QStringList catalogs = dir.entryList({QStringLiteral("*.json")}, QDir::Files);
    QVERIFY(catalogs.size() >= 2);
    for (const QString &name : catalogs) {
        if (name == QStringLiteral("en.json"))
            continue;
        const QJsonObject catalog = loadCatalog(dir.filePath(name));
        QVERIFY2(!catalog.isEmpty(), qPrintable(name + " is not valid JSON"));
        // Every catalog translates exactly what en.json lists.
        QCOMPARE(catalog.keys(), english.keys());
        for (auto it = english.constBegin(); it != english.constEnd(); ++it) {
            const QJsonValue translated = catalog.value(it.key());
            if (it.value().isObject()) {
                // A counted string keeps its plural forms, "other" included.
                QVERIFY2(translated.isObject(), qPrintable(name + ": " + it.key()));
                QVERIFY2(translated.toObject().contains(QStringLiteral("other")),
                         qPrintable(name + ": " + it.key() + " lacks an other form"));
            } else {
                QVERIFY2(translated.isString(), qPrintable(name + ": " + it.key()));
                QCOMPARE(placeholders(translated.toString()), placeholders(it.value().toString()));
            }
        }
    }
}

void OmadiskTests::resourcesCoverSources() {
    const QString root = QStringLiteral(OMADISK_SOURCE_DIR);
    QFile qrc(root + QStringLiteral("/src/resources.qrc"));
    QVERIFY(qrc.open(QIODevice::ReadOnly));
    const QString listed = QString::fromUtf8(qrc.readAll());

    const QDir src(root + QStringLiteral("/src"));
    QStringList missing;
    for (const QString &name : src.entryList({QStringLiteral("*.qml")}, QDir::Files))
        if (!listed.contains(name))
            missing << name;
    const QDir i18n(root + QStringLiteral("/src/i18n"));
    for (const QString &name : i18n.entryList({QStringLiteral("*.json")}, QDir::Files))
        if (!listed.contains(name))
            missing << QStringLiteral("i18n/") + name;
    QVERIFY2(missing.isEmpty(), qPrintable("not in resources.qrc: " + missing.join(QStringLiteral(", "))));
}

QTEST_MAIN(OmadiskTests)
#include "omadisk_tests.moc"
