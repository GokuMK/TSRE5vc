/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/tests/WorldCellsTestSuite.h>

#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QThread>

#include <algorithm>

#include <tsre/Game.h>
#include <tsre/fileFunctions/ContentPath.h>
#include <tsre/shape/ComplexShape.h>
#include <tsre/shape/NightTextures.h>
#include <tsre/shape/ShapeLib.h>
#include <tsre/trains/EngLib.h>
#include <tsre/world/Route.h>
#include <tsre/world/Tile.h>
#include <tsre/world/WorldCells.h>
#include <tsre/world/objects/WorldObj.h>

namespace {

const char *Log = "[tests:world-cells]";
int failures = 0;

void check(bool ok, const QString &what) {
    if (ok)
        return;
    failures++;
    qWarning().noquote() << Log << "FAIL" << what;
}

// The route's heaviest world tile (x, z as Route keys them).
bool heaviestTile(int &x, int &z) {
    QDir dir(ContentPath::normalize(Game::root + "/ROUTES/" + Game::route + "/WORLD"));
    const QFileInfoList files = dir.entryInfoList({"*.w", "*.W"}, QDir::Files, QDir::Size);
    for (const QFileInfo &file : files) {
        const QString name = file.completeBaseName();
        bool okX = false, okZ = false;
        x = name.mid(1, 7).toInt(&okX);
        z = -name.mid(8, 7).toInt(&okZ);
        if (name.size() == 15 && okX && okZ)
            return true;
    }
    return false;
}

// Frames until no cell bakes (at most a minute).
void settle(Route &route, float *playerT, float *playerW) {
    QElapsedTimer waited;
    waited.start();
    while (waited.elapsed() < 60000) {
        WorldCells::frame(route, playerT, playerW);
        const WorldCells::Report r = WorldCells::report();
        if (r.cells > 0 && r.baking == 0 && r.baked == 0)
            return;
        QThread::msleep(5);
    }
}

} // namespace

int TsreTests::runWorldCellsSuite(const TestRunOptions &opts) {
    Q_UNUSED(opts);
    failures = 0;
    // The cells on (the switch is read at its first use).
    qputenv("TSRE_CELLS", "1");
    if (!WorldCells::enabled()) {
        qWarning() << Log << "TSRE_CELLS was read before the suite";
        return 1;
    }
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
    int x = 0, z = 0;
    if (!route->loaded || !heaviestTile(x, z)) {
        qWarning() << Log << "the route or its world files did not load";
        return 1;
    }
    WorldCells::drawWithoutRenderer(true);

    // 1. A shape's last level read for a bake: triangles, its textures named.
    {
        Tile *tile = route->requestTile(x, z, false);
        check(tile != nullptr && tile->loaded == 1, "the heaviest tile did not load");
        WorldObj *staticObject = nullptr;
        for (const auto &entry : tile->obiekty)
            if (entry.second != nullptr && entry.second->typeID == WorldObj::sstatic && entry.second->loaded
                    && entry.second->fileName.endsWith(".s", Qt::CaseInsensitive)) {
                staticObject = entry.second;
                break;
            }
        check(staticObject != nullptr, "no static object on the tile");
        if (staticObject != nullptr) {
            ComplexShape::BakeShape shape;
            const QString file = ContentPath::normalize(staticObject->resPath + "/" + staticObject->fileName);
            const bool read = ComplexShape::readBakeShape(file, ContentPath::normalize(Game::root + "/ROUTES/"
                                                                                       + Game::route + "/TEXTURES"),
                                                          -1, shape);
            check(read && shape.levels > 0 && !shape.parts.empty(), "a static shape's last level not read: " + file);
            bool whole = true;
            for (const auto &part : shape.parts)
                whole = whole && part.vertices.size() % 24 == 0;
            check(whole, "a part's vertices are not whole triangles");
        }
    }

    // 2. The cells around the tile's middle baked and drawn: each baked
    // object marked, nothing left baking.
    float playerT[2] = {float(x), float(z)};
    float playerW[3] = {0.0f, 0.0f, 0.0f};
    for (int i = -2; i <= 2; ++i)
        for (int j = -2; j <= 2; ++j)
            route->requestTile(x + i, z + j, false);
    settle(*route, playerT, playerW);
    WorldCells::Report r = WorldCells::report();
    qInfo().noquote() << Log << r.cells << "cells," << r.ready << "ready," << r.bakedObjects << "of" << r.objects
                      << "objects baked," << r.triangles << "triangles," << r.layers << "layers";
    check(r.cells > 0 && r.ready == r.cells, "cells not all ready");
    check(r.bakedObjects > 0 && r.bakedObjects >= r.objects * 9 / 10, "fewer than 9 in 10 of the objects baked");
    int marked = 0;
    WorldObj *edited = nullptr;
    Tile *tile = route->requestTile(x, z, false);
    for (const auto &entry : tile->obiekty)
        if (entry.second != nullptr && entry.second->cellBaked) {
            marked++;
            edited = edited == nullptr ? entry.second : edited;
        }
    check(marked > 0, "no object of the tile marked as drawn by its cell");
    // One item a page: the light kinds in the vertices (and parts without a
    // night layer drawn with a page's that has).
    const int pagePairs = std::max(1, r.pages) * std::max(1, r.nightPages);
    check(r.items >= r.cellsWithItems && r.items <= r.cellsWithItems * pagePairs,
          QString("%1 items in %2 cells with items, %3 pages, %4 night pages")
                  .arg(r.items).arg(r.cellsWithItems).arg(r.pages).arg(r.nightPages));
    if (r.pages <= 1 && r.nightPages <= 1)
        check(r.items == r.cellsWithItems, QString("%1 items in %2 cells: not one a cell")
                                                   .arg(r.items).arg(r.cellsWithItems));

    // 2b. Night textures (task 35): their layers asked for by the bakes, not
    // built by day; built by night, and each cell with any drawing them
    // once all its are in.
    qInfo().noquote() << Log << r.nightLayers << "night layers in" << r.nightCells << "cells";
    if (r.nightLayers > 0) {
        check(r.nightLayersIn == 0 && r.nightShown == 0, "night layers built by day");
        NightTextures::Frame night;
        night.wanted = true;
        night.scale = 1.0f;
        night.enclosedScale = 1.0f;
        NightTextures::setFrame(night);
        QElapsedTimer waited;
        waited.start();
        while (waited.elapsed() < 60000) {
            WorldCells::frame(*route, playerT, playerW);
            r = WorldCells::report();
            if (r.nightLayersIn >= r.nightLayers && r.nightShown >= r.nightCells)
                break;
            QThread::msleep(5);
        }
        qInfo().noquote() << Log << r.nightLayersIn << "of" << r.nightLayers << "night layers in," << r.nightShown
                          << "of" << r.nightCells << "cells drawing theirs after" << waited.elapsed() << "ms";
        check(r.nightLayersIn >= r.nightLayers, "night layers not all built by night");
        check(r.nightShown == r.nightCells, "cells with night layers not drawing them");
        NightTextures::setFrame({});
    } else {
        qWarning().noquote() << Log << "no night textures around the tile: the night checks skipped";
    }

    // 3. An edited object: its cell dropped (its objects drawn as before),
    // baked again once the edit has settled; the edited object left out
    // while it is being edited.
    if (edited != nullptr) {
        const quint64 bakesBefore = r.bakes;
        edited->setModified();
        WorldCells::frame(*route, playerT, playerW);
        check(!edited->cellBaked, "an edited object still marked as drawn by its cell");
        settle(*route, playerT, playerW);
        r = WorldCells::report();
        check(r.bakes > bakesBefore, "the edited object's cell not baked again");
        check(!edited->cellBaked, "an object being edited baked");
        // Settled (a second after the edit): baked with it again.
        QThread::msleep(1100);
        for (int frame = 0; frame < 3; ++frame)
            WorldCells::frame(*route, playerT, playerW);
        settle(*route, playerT, playerW);
        check(edited->cellBaked, "the edited object not baked again once settled");

        // 4. A deleted object: its cell baked again.
        const quint64 bakesBeforeDelete = WorldCells::report().bakes;
        tile->deleteObject(edited);
        WorldCells::frame(*route, playerT, playerW);
        settle(*route, playerT, playerW);
        check(WorldCells::report().bakes > bakesBeforeDelete, "a deleted object's cell not baked again");
    }

    // 5. Far away: freed. Cleared: nothing left.
    float farT[2] = {float(x + 40), float(z + 40)};
    WorldCells::frame(*route, farT, playerW);
    r = WorldCells::report();
    check(r.ready == 0, QString("%1 cells still ready far away").arg(r.ready));
    WorldCells::clear();
    r = WorldCells::report();
    check(r.cells == 0 && r.layers == 0, "cells or layers left after clearing");
    int stillMarked = 0;
    for (const auto &entry : tile->obiekty)
        stillMarked += entry.second != nullptr && entry.second->cellBaked ? 1 : 0;
    check(stillMarked == 0, "objects still marked after clearing");

    if (failures == 0)
        qInfo() << Log << "passed";
    return failures == 0 ? 0 : 1;
}
