/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/maszyna/MaszynaPaths.h>
#include <tsre/Game.h>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QSet>
#include <atomic>
#include <cstring>

namespace {

// MaSzyna's own order; .ktx2 (TSRE's, docs/tasks/textures/06-ktx2.md) last,
// so an existing file of any other type wins.
const char *const TextureExtensions[] = {".dds", ".tga", ".ktx", ".png", ".bmp", ".jpg", ".tex", ".ktx2"};

// How the lookup tells whether a file is there (TSRE_MASZYNA_LOOKUP, read
// once; the task's Windows runs choose one): checks, the default, asks the
// file system file by file; listing reads a folder's names the first time
// it is looked in; lazy does that from a folder's 8th lookup. All three find
// the same files.
enum class Mode { Checks, Listing, Lazy };
constexpr int LazyLookups = 8;

// A test's choice over the switch (-1: none).
std::atomic<int> modeForTests{-1};

Mode lookupMode() {
    const int chosen = modeForTests.load();
    if (chosen >= 0)
        return Mode(chosen);
    static const Mode mode = [] {
        const QByteArray value = qgetenv("TSRE_MASZYNA_LOOKUP").trimmed().toLower();
        if (value == "listing")
            return Mode::Listing;
        if (value == "lazy")
            return Mode::Lazy;
        if (!value.isEmpty() && value != "checks")
            qWarning().noquote() << "TSRE_MASZYNA_LOOKUP:" << value << "is not checks, listing or lazy; checks used";
        return Mode::Checks;
    }();
    return mode;
}

// The summary lines: only when the switch is set (the comparison runs).
bool lookupLogged() {
    static const bool logged = qEnvironmentVariableIsSet("TSRE_MASZYNA_LOOKUP");
    return logged;
}

const char *modeName(Mode mode) {
    return mode == Mode::Listing ? "listing" : mode == Mode::Lazy ? "lazy" : "checks";
}

// A name as the file system compares it: ignoring case on Windows and macOS,
// exactly elsewhere, as QFile::exists does.
QString fileSystemName(const QString &name) {
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    return name.toLower();
#else
    return name;
#endif
}

struct Folder {
    int lookups = 0;
    bool listed = false;
    QSet<QString> names;
};

QMutex foldersMutex;
QHash<QString, Folder> folders;
std::atomic<qint64> checksMade{0}, foldersListed{0}, namesListed{0}, listingNs{0}, lookupNs{0},
    lookupsMade{0};

// Every entry's name (files and folders, as QFile::exists sees both),
// without a file-information call for each.
QSet<QString> listFolder(const QString &folder) {
    QSet<QString> names;
    QDirIterator it(folder, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    while (it.hasNext()) {
        it.next();
        names.insert(fileSystemName(it.fileName()));
    }
    return names;
}

bool fileExists(const QString &file) {
    const Mode mode = lookupMode();
    if (mode == Mode::Checks) {
        ++checksMade;
        return QFile::exists(file);
    }
    const qsizetype slash = file.lastIndexOf(QLatin1Char('/'));
    const QString folder = slash >= 0 ? file.left(slash) : QStringLiteral(".");
    const QString name = fileSystemName(slash >= 0 ? file.mid(slash + 1) : file);
    {
        QMutexLocker lock(&foldersMutex);
        Folder &entry = folders[folder];
        if (entry.listed)
            return entry.names.contains(name);
        if (mode == Mode::Lazy && ++entry.lookups < LazyLookups) {
            lock.unlock();
            ++checksMade;
            return QFile::exists(file);
        }
    }
    // Listed outside the lock; a second thread listing the same folder
    // meanwhile finds the same names.
    QElapsedTimer timer;
    timer.start();
    QSet<QString> names = listFolder(folder);
    listingNs += timer.nsecsElapsed();
    ++foldersListed;
    namesListed += names.size();
    QMutexLocker lock(&foldersMutex);
    Folder &entry = folders[folder];
    if (!entry.listed) {
        entry.names = std::move(names);
        entry.listed = true;
    }
    return entry.names.contains(name);
}

// Time spent in the lookups, for the summary lines.
struct Timed {
    QElapsedTimer timer;
    Timed() {
        timer.start();
    }
    ~Timed() {
        lookupNs += timer.nsecsElapsed();
        ++lookupsMade;
    }
};

bool holdsVehicle(const QString &folder) {
    return !folder.isEmpty() && !QDir(folder).entryList(QStringList() << "*.mmd", QDir::Files).isEmpty();
}

}

namespace MaszynaPaths {

QString Lookup::key() const {
    return (rules == Rules::Maszyna ? QLatin1String("maszyna\n") : QLatin1String("tsre\n")) + folder;
}

Name clean(const QString &name) {
    return clean(name, Lookup::Rules::Maszyna);
}

Name clean(const QString &name, Lookup::Rules rules) {
    Name out;
    QString text = rules == Lookup::Rules::Maszyna ? name.toLower() : name;
    text.replace(QLatin1Char('\\'), QLatin1Char('/'));
    const qsizetype traits = text.lastIndexOf(QLatin1Char(':'));
    if (traits >= 0) {
        const QString letters = text.mid(traits + 1);
        out.clampS = letters.contains(QLatin1Char('s'), Qt::CaseInsensitive);
        out.clampT = letters.contains(QLatin1Char('t'), Qt::CaseInsensitive);
        text.truncate(traits);
    }
    while (text.startsWith(QLatin1Char('/')))
        text.remove(0, 1);
    if (text.endsWith(QLatin1String(".mat"), Qt::CaseInsensitive))
        text.chop(4);
    else
        for (const char *extension : TextureExtensions)
            if (text.endsWith(QLatin1String(extension), Qt::CaseInsensitive)) {
                text.chop(qsizetype(strlen(extension)));
                out.ktx2 = strcmp(extension, ".ktx2") == 0;
                break;
            }
    out.text = text;
    return out;
}

QStringList places(const QString &name, const QString &vehicleFolder) {
    QStringList out;
    if (!vehicleFolder.isEmpty())
        out << QDir::cleanPath(vehicleFolder + QLatin1Char('/') + name);
    const QString root = QDir::cleanPath(Game::root);
    if (root.isEmpty())
        return out;
    if (name.startsWith(QLatin1String("dynamic/")))
        out << root + QLatin1String("/TRAINS/TRAINSET/") + name.mid(8);
    else if (name.startsWith(QLatin1String("textures/")))
        out << root + QLatin1String("/TEXTURES/") + name.mid(9);
    else
        out << root + QLatin1String("/TEXTURES/") + name;
    return out;
}

QStringList places(const QString &name, const Lookup &lookup) {
    if (lookup.rules == Lookup::Rules::Maszyna)
        return places(name, lookup.folder);
    if (lookup.folder.isEmpty() || name.startsWith(QLatin1String("dynamic/"), Qt::CaseInsensitive))
        return {};
    const bool shared = name.startsWith(QLatin1String("textures/"), Qt::CaseInsensitive);
    return {QDir::cleanPath(lookup.folder + QLatin1Char('/') + (shared ? name.mid(9) : name))};
}

QString soundFolder() {
    const QString root = QDir::cleanPath(Game::root);
    const QString own = root + QLatin1String("/SOUNDS");
    return QFileInfo(own).isDir() ? own : root + QLatin1String("/SOUND");
}

QString expectedPlace(const QString &name, const QString &vehicleFolder) {
    const QStringList tried = places(name, vehicleFolder);
    const QString first = name.section(QLatin1Char('/'), 0, 0);
    const bool own = !name.contains(QLatin1Char('/')) || QDir(vehicleFolder).exists(first);
    return own || tried.size() < 2 ? tried.first() : tried.last();
}

QString expectedPlace(const QString &name, const Lookup &lookup) {
    if (lookup.rules == Lookup::Rules::Maszyna)
        return expectedPlace(name, lookup.folder);
    const QStringList tried = places(name, lookup);
    return tried.isEmpty() ? QDir::cleanPath(lookup.folder + QLatin1Char('/') + name) : tried.first();
}

QString findMaterial(const QStringList &places) {
    const Timed timed;
    for (const QString &place : places) {
        const QString file = place + QLatin1String(".mat");
        if (fileExists(file))
            return file;
    }
    return QString();
}

QString findTexture(const QStringList &places, bool ktx2First) {
    const Timed timed;
    for (const QString &place : places) {
        if (ktx2First && fileExists(place + QLatin1String(".ktx2")))
            return place + QLatin1String(".ktx2");
        for (const char *extension : TextureExtensions) {
            const QString file = place + QLatin1String(extension);
            if (fileExists(file))
                return file;
        }
    }
    return QString();
}

void forgetFolders() {
    QMutexLocker lock(&foldersMutex);
    folders.clear();
}

bool setLookupModeForTests(const QString &mode) {
    if (mode.isEmpty())
        modeForTests = -1;
    else if (mode == QLatin1String("checks"))
        modeForTests = int(Mode::Checks);
    else if (mode == QLatin1String("listing"))
        modeForTests = int(Mode::Listing);
    else if (mode == QLatin1String("lazy"))
        modeForTests = int(Mode::Lazy);
    else
        return false;
    forgetFolders();
    return true;
}

LookupCounts lookupCounts() {
    return {checksMade.load(), foldersListed.load()};
}

void logLookups(const QString &when) {
    if (!lookupLogged())
        return;
    // Since the last line.
    static std::atomic<qint64> lastChecks{0}, lastListed{0}, lastNames{0}, lastListingNs{0}, lastLookupNs{0},
        lastLookups{0};
    const qint64 checks = checksMade.load(), listed = foldersListed.load(), names = namesListed.load(),
                 listing = listingNs.load(), lookup = lookupNs.load(), lookups = lookupsMade.load();
    qInfo().noquote() << QString("MaSzyna lookup (%1) after %2: %3 lookups in %4 ms, %5 file checks, %6 folders "
                                 "listed (%7 names, %8 ms)")
                             .arg(modeName(lookupMode()), when)
                             .arg(lookups - lastLookups.exchange(lookups))
                             .arg((lookup - lastLookupNs.exchange(lookup)) / 1e6, 0, 'f', 2)
                             .arg(checks - lastChecks.exchange(checks))
                             .arg(listed - lastListed.exchange(listed))
                             .arg(names - lastNames.exchange(names))
                             .arg((listing - lastListingNs.exchange(listing)) / 1e6, 0, 'f', 2);
}

QString vehicleFolder(const QString &modelPath, const QString &texPath) {
    if (holdsVehicle(texPath))
        return QDir::cleanPath(texPath);
    QDir folder = QFileInfo(modelPath).dir();
    const QString own = folder.path();
    for (int up = 0; up <= 2; ++up) {
        if (holdsVehicle(folder.path()))
            return folder.path();
        if (!folder.cdUp())
            break;
    }
    return own;
}

bool besideVehicle(const QString &modelPath) {
    QDir folder = QFileInfo(modelPath).dir();
    for (int up = 0; up <= 2; ++up) {
        if (holdsVehicle(folder.path()))
            return true;
        if (!folder.cdUp())
            break;
    }
    return false;
}

}
