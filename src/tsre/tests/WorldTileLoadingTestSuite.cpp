/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/tests/WorldTileLoadingTestSuite.h>

#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QTextStream>

#include <algorithm>
#include <cstdlib>
#include <vector>

#include <tsre/Game.h>
#include <tsre/fileFunctions/ContentPath.h>
#include <tsre/shape/ShapeLib.h>
#include <tsre/trains/EngLib.h>
#include <tsre/world/Route.h>
#include <tsre/world/Tile.h>
#include <tsre/world/WorldTileLoader.h>
#include <tsre/world/objects/WorldObj.h>

namespace {

const char *Log = "[tests:world-tile-loading]";

int failures = 0;

void check(bool ok, const QString &what) {
    if (ok)
        return;
    failures++;
    qWarning().noquote() << Log << "FAIL" << what;
}

QString saved(WorldObj *obj) {
    QString text;
    QTextStream out(&text);
    obj->save(&out);
    out.flush();
    return text;
}

// Two loads of one tile alike: state, count, UiDs and each object, in order.
void compare(Tile &sync, Tile &made, const QString &name) {
    check(sync.loaded == made.loaded, name + QString(": loaded %1 against %2").arg(made.loaded).arg(sync.loaded));
    check(sync.jestObiektow == made.jestObiektow,
          name + QString(": %1 objects against %2").arg(made.jestObiektow).arg(sync.jestObiektow));
    check(sync.highestUiD(false) == made.highestUiD(false) && sync.highestUiD(true) == made.highestUiD(true),
          name + ": highest UiDs differ");
    check(sync.vDbIdCount == made.vDbIdCount && sync.viewDbSphere.size() == made.viewDbSphere.size(),
          name + ": view spheres differ");
    int differing = 0;
    for (int i = 0; i < std::max(sync.jestObiektow, made.jestObiektow); ++i) {
        WorldObj *a = sync.getObj(i), *b = made.getObj(i);
        if ((a == nullptr) != (b == nullptr)) {
            differing++;
            continue;
        }
        if (a == nullptr)
            continue;
        if (a->typeID != b->typeID || a->UiD != b->UiD || a->loaded != b->loaded || saved(a) != saved(b))
            differing++;
    }
    check(differing == 0, name + QString(": %1 objects differ").arg(differing));
}

// The tiles of the route's WORLD folder (x, z as Route keys them), heaviest
// files first.
std::vector<std::pair<int, int>> heaviestTiles(int count) {
    QDir dir(ContentPath::normalize(Game::root + "/ROUTES/" + Game::route + "/WORLD"));
    QFileInfoList files = dir.entryInfoList({"*.w", "*.W"}, QDir::Files, QDir::Size);
    std::vector<std::pair<int, int>> tiles;
    for (const QFileInfo &file : files) {
        const QString name = file.completeBaseName();
        if (name.size() != 15)
            continue;
        bool okX = false, okZ = false;
        const int x = name.mid(1, 7).toInt(&okX);
        const int z = -name.mid(8, 7).toInt(&okZ);
        if (okX && okZ)
            tiles.emplace_back(x, z);
        if (int(tiles.size()) >= count)
            break;
    }
    return tiles;
}

} // namespace

int TsreTests::runWorldTileLoadingSuite(const TestRunOptions &opts) {
    Q_UNUSED(opts);
    failures = 0;
    if (!Game::checkRoot(Game::root) || !Game::checkRoute(Game::route)) {
        qWarning() << Log << "a route is needed (--game-root, --route)";
        return 1;
    }
    Game::gui = false;
    Game::loadAllWFiles = false;
    if (Game::currentShapeLib == nullptr)
        Game::currentShapeLib = new ShapeLib();
    if (Game::currentEngLib == nullptr)
        Game::currentEngLib = new EngLib();
    Route *route = new Route();
    route->load();
    if (!route->loaded) {
        qWarning() << Log << "the route did not load";
        return 1;
    }

    // 1. Read (here, then on the loader's worker) and made in slices: as
    // loaded at once.
    const auto tiles = heaviestTiles(8);
    check(!tiles.empty(), "no world files");
    WorldTileLoader loader;
    int objects = 0, slicesMost = 0;
    for (size_t k = 0; k < tiles.size(); ++k) {
        const int x = tiles[k].first, z = tiles[k].second;
        const QString name = QString("tile %1 %2").arg(x).arg(-z);
        Tile sync(x, z);
        Tile *made = nullptr;
        if (k % 2 == 0) {
            made = Tile::read(x, z, Tile::filePath(x, z, false), Tile::filePath(x, z, true));
        } else {
            loader.request(x, z, Tile::filePath(x, z, false), Tile::filePath(x, z, true), 0);
            made = loader.takeNow(x, z);
        }
        check(made != nullptr && made->loaded == 0, name + ": not read");
        if (made == nullptr)
            continue;
        // Out of time at once: the fewest objects a slice makes.
        QElapsedTimer clock;
        clock.start();
        int slices = 0;
        while (!made->adopt(clock, 0) && slices < 100000)
            slices++;
        slicesMost = std::max(slicesMost, made->madeSlices);
        compare(sync, *made, name);
        objects += made->jestObiektow;
    }
    qInfo().noquote() << Log << tiles.size() << "tiles," << objects << "objects alike; at most"
                      << slicesMost << "slices a tile";
    check(slicesMost > 1, "no tile was made in more than one slice");

    // 2. The route: the ring asked for and made over frames, as the gather
    // asks (the render radius and one beyond).
    if (!tiles.empty()) {
        float playerT[2] = {float(tiles[0].first), float(tiles[0].second)};
        route->advanceTileLoading(playerT, false);
        check(route->tilesLoading() > 0, "the ring was not asked for");
        QElapsedTimer waited;
        waited.start();
        int frames = 0;
        while (route->tilesLoading() > 0 && waited.elapsed() < 120000) {
            route->advanceTileLoading(playerT, false);
            frames++;
        }
        check(route->tilesLoading() == 0, "the ring did not finish loading");
        const int reach = Game::tileLod + 1;
        int present = 0, missing = 0;
        for (int i = -reach; i <= reach; ++i)
            for (int j = -reach; j <= reach; ++j) {
                Tile *tile = route->tile.value((tiles[0].first + i) * 10000 + tiles[0].second + j, nullptr);
                if (tile != nullptr && (tile->loaded == 1 || tile->loaded == -2))
                    present++;
                else
                    missing++;
            }
        check(missing == 0, QString("%1 tiles of the ring missing").arg(missing));
        Tile sync(tiles[0].first, tiles[0].second);
        Tile *made = route->tile.value(tiles[0].first * 10000 + tiles[0].second, nullptr);
        if (made != nullptr)
            compare(sync, *made, "the route's tile");
        qInfo().noquote() << Log << "ring of" << present << "tiles made over" << frames << "frames";
    }

    // 3. A tile wanted while it loads: finished at once (read or waited
    // for, made), once. One far from the first ring.
    const int reach = Game::tileLod + 1;
    const std::pair<int, int> *far = nullptr;
    for (const auto &t : tiles)
        if (!tiles.empty() && std::max(std::abs(t.first - tiles[0].first), std::abs(t.second - tiles[0].second)) > 2 * reach)
            far = &t;
    if (far != nullptr) {
        float playerT[2] = {float(far->first), float(far->second)};
        route->advanceTileLoading(playerT, false);
        const int before = route->tilesLoading();
        check(before > 0, "the far ring was not asked for");
        Tile *tile = route->requestTile(far->first, far->second, false);
        check(tile != nullptr && tile->loaded == 1, "the wanted tile was not finished");
        check(route->tilesLoading() < before, "the wanted tile still counted as loading");
        if (tile != nullptr) {
            Tile sync(far->first, far->second);
            compare(sync, *tile, "the wanted tile");
        }
        // Finished again by the frames: not made twice (Route::tileMade warns).
        for (int frame = 0; frame < 3; ++frame)
            route->advanceTileLoading(playerT, false);
        check(route->tile.value(far->first * 10000 + far->second, nullptr) == tile, "the wanted tile was replaced");
    } else {
        qInfo().noquote() << Log << "no tile far from the first: the wanted-tile check skipped";
    }
    // 4. Stopped: nothing loading.
    route->stopTileLoading();
    check(route->tilesLoading() == 0, "tiles still loading after stopping");

    if (failures == 0)
        qInfo() << Log << "passed";
    return failures == 0 ? 0 : 1;
}
