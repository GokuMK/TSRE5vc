/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/humans/HumanSet.h>

#include <QDir>
#include <QFile>
#include <tsre/fileFunctions/RouteFiles.h>
#include <QFileInfo>
#include <algorithm>
#include <memory>
#include <tsre/Game.h>
#include <tsre/fileFunctions/FileBuffer.h>
#include <tsre/fileFunctions/ParserX.h>
#include <tsre/fileFunctions/ReadFile.h>

namespace Humans {

namespace {

// A file named in the list: in the folder's SHAPES, as written.
QString shapeFile(const QString &folder, const QString &name) {
    return QDir(folder).filePath("SHAPES/" + name.trimmed());
}

void readList(FileBuffer *data, const QString &folder, HumanSet &out) {
    HumanSet::List list;
    QString token;
    while (!(token = ParserX::NextTokenInside(data).toLower()).isEmpty()) {
        if (token == "name") {
            list.name = ParserX::GetString(data);
        } else if (token == "animations") {
            const QString name = ParserX::GetString(data);
            list.clips = shapeFile(folder, name);
            if (!QFileInfo::exists(list.clips)) {
                out.problems << QString("%1: clips file %2 not found").arg(out.file, list.clips);
                list.clips.clear();
            }
        } else if (token == "human") {
            // Its own fields (more come later: colours, heights, kinds;
            // those not known yet are skipped).
            HumanSet::Human human;
            QString name, field;
            while (!(field = ParserX::NextTokenInside(data).toLower()).isEmpty()) {
                if (field == "name")
                    name = ParserX::GetString(data);
                else if (field == "weight")
                    human.weight = ParserX::GetNumber(data);
                else if (field == "temperature") {
                    const float a = ParserX::GetNumber(data), b = ParserX::GetNumber(data);
                    human.lowest = std::min(a, b);
                    human.highest = std::max(a, b);
                }
                ParserX::SkipToken(data);
            }
            human.path = shapeFile(folder, name);
            if (name.trimmed().isEmpty())
                out.problems << QString("%1: a human without its Name").arg(out.file);
            else if (!QFileInfo::exists(human.path))
                out.problems << QString("%1: human %2 not found").arg(out.file, human.path);
            else if (human.weight > 0.0f)
                list.humans.push_back(human);
        }
        ParserX::SkipToken(data);
    }
    if (list.humans.empty())
        out.problems << QString("%1: list %2 has no humans").arg(out.file, list.name);
    else
        out.lists.push_back(list);
}

}

bool HumanSet::read(const QString &humansDat, const QString &folder, HumanSet &out) {
    // Through the route's files: a server client's are its server's (TSRE's
    // default people are read from the disk).
    QByteArray bytes;
    if (!RouteFiles::read(humansDat, bytes))
        return false;
    // MSTS's header line (SIMISA...) when there is one, in UTF-8 or UTF-16.
    const QByteArray head = bytes.left(64);
    const bool header = head.contains("SIMISA") || head.contains(QByteArray("S\0I\0M\0I\0S\0A\0", 12));
    std::unique_ptr<FileBuffer> data(ReadFile::read(bytes));
    if (!data)
        return false;
    data->toUtf16();
    if (header)
        ParserX::NextLine(data.get());
    out.file = humansDat;
    out.shapes = QDir(folder).filePath("SHAPES");
    out.textures = QDir(folder).filePath("TEXTURES");
    QString token;
    while (!(token = ParserX::NextTokenInside(data.get()).toLower()).isEmpty()) {
        if (token == "humanlist")
            readList(data.get(), folder, out);
        ParserX::SkipToken(data.get());
    }
    return true;
}

HumanSet HumanSet::forRoute(const QString &routeFolder, int mode, const QString &assetsFolder,
                            const QString &basicFolder) {
    HumanSet set;
    if (mode == Never)
        return set;
    // Each in turn: its humans.dat read, with someone in it.
    const struct {
        const QString &folder;
        Source source;
    } order[] = {{routeFolder, Source::Route}, {assetsFolder, Source::Assets}, {basicFolder, Source::Basic}};
    QStringList problems;
    for (const auto &from : order) {
        if (mode == RouteDefined && from.source != Source::Route)
            break;
        set = HumanSet();
        if (from.folder.isEmpty() || !read(QDir(from.folder).filePath("humans.dat"), from.folder, set))
            continue;
        problems << set.problems;
        if (!set.empty()) {
            set.source = from.source;
            set.problems = problems;
            return set;
        }
    }
    set = HumanSet();
    set.problems = problems;
    return set;
}

QString HumanSet::assetsHumansFolder() {
    return QStringLiteral("assets/humans");
}

QString HumanSet::basicHumansFolder() {
    return QStringLiteral("appdata/") + Game::AppDataVersion + QStringLiteral("/humans");
}

QString HumanSet::appdataHuman(const QString &wanted, const QString &forName) {
    HumanSet set;
    if (!read(basicHumansFolder() + QStringLiteral("/humans.dat"), basicHumansFolder(), set) || set.empty())
        return QString();
    const std::vector<Human> &humans = set.lists.front().humans;
    for (const Human &human : humans)
        if (!wanted.isEmpty() && QFileInfo(human.path).fileName() == wanted)
            return wanted;
    float total = 0.0f;
    for (const Human &human : humans)
        total += human.weight;
    float pick = float(qHash(forName) % 1000u) / 1000.0f * total;
    for (const Human &human : humans) {
        pick -= human.weight;
        if (pick <= 0.0f)
            return QFileInfo(human.path).fileName();
    }
    return QFileInfo(humans.back().path).fileName();
}

}
