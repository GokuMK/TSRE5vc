/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <QDebug>
#include <QFile>
#include <QDir>
#include <QSet>
#include <QElapsedTimer>
#include <algorithm>
#include <cmath>
#include <memory>
#include <tsre/world/Route.h>
#include <routeEditor/RouteEditorClient.h>
#include <tsre/world/TerrainBrushProfiler.h>
#include <tsre/texture/Brush.h>
#include <tsre/texture/Texture.h>
#include <tsre/tdb/TSectionDAT.h>
#include <tsre/ogl/GLUU.h>
#include <tsre/world/Tile.h>
#include <tsre/math3d/GLMatrix.h>
#include <tsre/world/TerrainLib.h>
#include <tsre/world/TerrainLibQt.h>
#include <tsre/Game.h>
#include <settings/SettingsAccess.h>
#include <tsre/world/objects/TrackObj.h>
#include <tsre/trains/Path.h>
#include <tsre/world/Terrain.h>
#include <tsre/world/TerrainGridLayout.h>
#include <tsre/fileFunctions/ParserX.h>
#include <tsre/fileFunctions/ReadFile.h>
#include <tsre/fileFunctions/RouteFiles.h>
#include <tsre/world/objects/DynTrackObj.h>
#include <tsre/world/objects/PlatformObj.h>
#include <tsre/world/objects/CarSpawnerObj.h>
#include <tsre/math3d/Flex.h>
#include <tsre/world/objects/ForestObj.h>
#include <tsre/coords/Coords.h>
#include <tsre/coords/CoordsMkr.h>
#include <tsre/coords/CoordsKml.h>
#include <tsre/coords/CoordsGpx.h>
#include <tsre/coords/CoordsCountryPlaces.h>
#include <tsre/coords/CoordsRoutePlaces.h>
#include <tsre/world/SoundList.h>
#include <tsre/trains/ActLib.h>
#include <tsre/world/Trk.h>
#include <routeEditor/AboutWindow.h>
#include <routeEditor/TrkWindow.h>
#include <tsre/world/objects/PlatformObj.h>
#include <tsre/world/objects/GroupObj.h>
#include <tsre/Undo.h>
#include <tsre/trains/Activity.h>
#include <tsre/trains/Eng.h>
#include <tsre/trains/EngLib.h>
#include <tsre/trains/OrTimetable.h>
#include <tsre/trains/VehiclePreload.h>
#include <tsre/trains/Service.h>
#include <tsre/trains/Traffic.h>
#include <tsre/trains/Path.h>
#include <tsre/world/Environment.h>
#include <tsre/world/OrtsWeatherChange.h>
#include <tsre/geo/GeoCoordinates.h>
#include <tsre/trains/Consist.h>
#include <tsre/world/Skydome.h>
#include <tsre/tdb/TRitem.h>
#include <tsre/tdb/TRnode.h>
#include <tsre/gui/ActionChooseDialog.h>
#include <tsre/ErrorMessagesLib.h>
#include <tsre/ErrorMessage.h>
#include <tsre/renderer/Renderer.h>
#include <tsre/renderer/RenderItem.h>
#include <tsre/tdb/SpeedPostDAT.h>
#include <tsre/tdb/SigCfg.h>
#include <tsre/tdb/TDBClient.h>
#include <tsre/humans/StationWalkAreas.h>
#include <tsre/humans/StationPeople.h>
#include <tsre/characters/Cast.h>
#include <tsre/world/WorldTileLoader.h>
#include <tsre/world/WorldCells.h>
#include <tsre/world/GroundCover.h>
#include <tsre/renderer/FrameLog.h>
#include <QElapsedTimer>
#include <limits>

namespace {
void snapshotRouteSettings() {
    Game::season = Settings::string("core.startup.season", SettingType::Enum);
    Game::soundEnabled = Settings::boolean("core.system.soundEnabled");
    Game::snapableOnlyRot = Settings::boolean("core.track.snapRotationOnly");
    Game::snapableRadius = float(Settings::floating("core.track.snapRadius"));
    Game::proceduralTracks = ProceduralTrackPolicy::modeFromSetting(
                Settings::string("core.track.proceduralMode", SettingType::Enum));
    Game::seasonalEditing = Settings::boolean("core.terrain.seasonalEditing");
}

static TrackObj* getGroupTrackAnchor(GroupObj* group) {
    if(group == NULL)
        return NULL;
    for(int i = 0; i < group->objects.size(); i++){
        if(group->objects[i] == NULL)
            continue;
        if(group->objects[i]->typeID == WorldObj::trackobj)
            return (TrackObj*)group->objects[i];
    }
    return NULL;
}
}

Route::Route() {

}

void Route::load(){
    snapshotRouteSettings();
    Game::currentRoute = this;
    trkName = Game::trkName;
    trkFileName = Game::trkFileName;
    routeDir = Game::route;
    
    qDebug() << "# Load Route";
    
    QFile file(Game::root + "/ROUTES");
    if (!file.exists()){ 
        qDebug() << "Route dir not exist " << file.fileName();
        return;
    }
    file.setFileName(Game::root + "/GLOBAL");
    if (!file.exists()){ 
        qDebug() << "Global dir not exist " << file.fileName();
        return;
    }

    const QString routePath = Game::root + "/ROUTES/" + Game::route;
    if (!Game::checkRoute(Game::route)) {
        qWarning() << "Route loading aborted: no valid TRK in"
                   << routePath;
        return;
    }
    trkName = Game::trkName;
    trkFileName = Game::trkFileName;

    terrainLib = new TerrainLibQt();
    Game::terrainLib = terrainLib;

    trk = new Trk();
    trk->load();
    
    qDebug() << "Geo Projection:" << GeoProjectionTypeToString(trk->geoProjectionType);
    Game::GeoCoordConverter = GeoWorldCoordinateConverter::Create(
            trk->geoProjectionType,
            trk->geoProjection.has_value() ? &*trk->geoProjection : nullptr);
    if (Game::GeoCoordConverter == nullptr) {
        qWarning() << "Route loading aborted: invalid geographic projection";
        return;
    }

    env = new Environment(Game::root + "/ROUTES/" + Game::route + "/ENVFILES/editor.env");
    Game::routeName = trk->routeName;
    routeName = Game::routeName;
    qDebug() << Game::routeName;

    this->tsection = new TSectionDAT();
    // Check Track Section Databaase
    if(!checkTrackSectionDatabase())
        return;
    
    if(Settings::boolean("core.route.loading.preloadAllWorldFiles")){
        preloadWFiles(Game::gui);
    }

    this->trackDB = new TDB(tsection, false);
    this->trackDB->loadTdb();
    this->roadDB = new TDB(tsection, true);
    this->roadDB->loadTdb();
    Game::trackDB = this->trackDB;
    Game::roadDB = this->roadDB;
    computeTrackCant();
    
    loadAddons();

    loadMkrList();
    createMkrPlaces();
    loadServices();
    loadTraffic();
    loadPaths();
    loadActivities();
    loadTimetableSets();

    loadRouteLists();
    
    Game::terrainLib->loadQuadTree();
    OrtsWeatherChange::LoadList();

    if(Settings::boolean("core.route.loading.preloadAllWorldFiles")){
        preloadWFilesInit();
    }
    
    checkRouteDatabase();
    
    loaded = true;
    
    Vec3::set(placementAutoTranslationOffset, 0, 0, 0);
    Vec3::set(placementAutoRotationOffset, 0, 0, 0);
    
    skydome = new Skydome();

    // Route Merge. 
    if(Game::routeMergeString.length() > 0){
        QStringList args = Game::routeMergeString.split(":");
        if(args.size() == 4){
            float offsetX = args[1].toFloat();
            float offsetY = args[2].toFloat();
            float offsetZ = args[3].toFloat();
            mergeRoute(args[0], offsetX, offsetY, offsetZ);
            setAsCurrentGameRoute();
        }
    }

}

void Route::load(QString name){
    snapshotRouteSettings();
    terrainLib = new TerrainLibQt();
    
    QFile file(Game::root + "/ROUTES");
    if (!file.exists()){ 
        qDebug() << "Route dir not exist " << file.fileName();
        return;
    }
    file.setFileName(Game::root + "/GLOBAL");
    if (!file.exists()){ 
        qDebug() << "Global dir not exist " << file.fileName();
        return;
    }

    file.setFileName(Game::root + "/ROUTES/" + name);
    if (!file.exists()) {
        qDebug() << "Route does not exist.";
        return;
    }
    Game::route = name;
    Game::checkRoute(Game::route);
    routeDir = Game::route;
    trkName = Game::trkName;
    trkFileName = Game::trkFileName;
    trk = new Trk();
    trk->load();
    
    
    Game::routeName = trk->routeName;
    routeName = Game::routeName;
    qDebug() << Game::routeName;

    this->tsection = new TSectionDAT();
    
    if(Settings::boolean("core.route.loading.preloadAllWorldFiles")){
        preloadWFiles(true);
    }

    this->trackDB = new TDB(tsection, false);
    this->trackDB->loadTdb();
    this->roadDB = new TDB(tsection, true);
    this->roadDB->loadTdb();
    //Game::trackDB = this->trackDB;
    //Game::roadDB = this->roadDB;
    
    //loadAddons();

    //loadMkrList();
    //createMkrPlaces();
    //loadServices();
    //loadTraffic();
    //loadPaths();
    //loadActivities();

    //soundList = new SoundList();
    //soundList->loadSoundSources(Game::root + "/ROUTES/" + Game::route + "/ssource.dat");
    //soundList->loadSoundRegions(Game::root + "/ROUTES/" + Game::route + "/ttype.dat");
    //Game::soundList = soundList;
    
    terrainLib->loadQuadTree();
    //OrtsWeatherChange::LoadList();
    //ForestObj::LoadForestList();
    //ForestObj::ForestClearDistance = trk->forestClearDistance;
    //CarSpawnerObj::LoadCarSpawnerList();

    //if(Game::loadAllWFiles){
    //    preloadWFilesInit();
    //}
    
    //checkRouteDatabase();
    
    loaded = true;
    
    //Vec3::set(placementAutoTranslationOffset, 0, 0, 0);
    //Vec3::set(placementAutoRotationOffset, 0, 0, 0);
    
    //skydome = new Skydome();
    
}

void Route::setAsCurrentGameRoute(){
    Game::route = routeDir;
    Game::routeName = routeName;
    Game::trkName = trkName;
    Game::trkFileName = trkFileName;
    Game::currentRoute = this;
}

void Route::mergeRoute(QString route2Name, float offsetX, float offsetY, float offsetZ){
    finishAllTileLoading();
    // The experimental ID plane has no route-merge remapping yet. Refuse before
    // touching either TDB or world objects, not midway through terrain copying.
    bool proceduralTerrain = false;
    for (const QString &routeName : {Game::route, route2Name}) {
        for (const QString &tilesDir : {QString("TILES"),QString("LO_TILES")}) {
            const QDir directory(Game::root+"/ROUTES/"+routeName+"/"+tilesDir);
            proceduralTerrain |= !directory.entryList({"*.pmap"},QDir::Files).isEmpty();
        }
    }
    // Also catch an enabled-but-not-yet-saved tile in the current editor session.
    for (Tile *worldTile : tile) {
        if (!worldTile || !terrainLib) continue;
        Terrain *terrain = terrainLib->getTerrainByXY(worldTile->x,worldTile->z,false);
        if (terrain && terrain->usesProceduralMaterial()) { proceduralTerrain=true; break; }
    }
    if (proceduralTerrain) {
        const QString message = "Route merge is unavailable for the procedural terrain demo. "
                "This conservative check also includes retained .pmap sidecars. "
                "Use a separate static-only copy for merging.";
        qWarning().noquote() << message;
        QMessageBox::warning(nullptr,
            //% "Procedural terrain"
            qtTrId("tsre.world.route.dialog.title.procedural.terrain"),message);
        return;
    }
    QProgressDialog *progress = NULL;
    bool gui = true;
    
    Route *route2 = new Route();
    route2->load(route2Name);
    float mOffset[3];
    mOffset[0] = offsetX;// (-4*2048) - 256;
    mOffset[1] = offsetY;//81.47992;
    mOffset[2] = offsetZ;//(-5*2048) + 640;
    
    // Merge TDB
    qDebug() << "## Merge TDB";
    unsigned int trackNodeOffset = 0; 
    unsigned int trackItemOffset = 0;
    unsigned int roadNodeOffset = 0; 
    unsigned int roadItemOffset = 0;
    QHash<unsigned int, unsigned int> fixedSectionIds;
    QHash<unsigned int, unsigned int> fixedShapeIds;
    unsigned int oldTrackNodeCount = this->trackDB->iTRnodes; 
    unsigned int oldRoadNodeCount = this->roadDB->iTRnodes;
    this->trackDB->mergeTDB(route2->trackDB, mOffset, trackNodeOffset, trackItemOffset, fixedSectionIds, fixedShapeIds);
    this->roadDB->mergeTDB(route2->roadDB, mOffset, roadNodeOffset, roadItemOffset, fixedSectionIds, fixedShapeIds);
    
    // Merge world objects
    if(gui){
        progress = new QProgressDialog("Merging World Objects ...", "", 0, route2->tile.size());
        progress->setWindowModality(Qt::WindowModal);
        progress->setCancelButton(NULL);
        progress->setWindowFlags(Qt::CustomizeWindowHint);
        progress->show();
    }
    qDebug() << "## Merge World Objects";
    QHash<int, Tile*> modifiedWorldTiles;
    Tile *t2Tile;
    QVector<int*> trackObjUpdates;
    int pi = 0;
    foreach (Tile* tTile, route2->tile){
        if(progress != NULL){
            progress->setValue((++pi));
            QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        }
        if (tTile == NULL) 
            continue;
        if (tTile->loaded == 1) {
            tTile->updateTrackSectionInfo(fixedShapeIds, fixedSectionIds);
        }
        
        for(int i = 0; i < tTile->jestObiektow; i++){
            WorldObj *wObj = tTile->obiekty[i];
            if(wObj == NULL) continue;
            //if(wObj->isTrackItem()) continue;
            wObj->addTrackItemIdOffset(trackItemOffset, roadItemOffset);
            int x, z, uid, oldx, oldz, olduid;
            oldx = wObj->x;
            oldz = wObj->y;
            olduid = wObj->UiD;
            wObj->position[0] += mOffset[0];
            wObj->position[1] += mOffset[1];
            wObj->position[2] -= mOffset[2];
            //qDebug() << "old tile" << wObj->x << wObj->y;
            while(wObj->position[0] > 1024 || wObj->position[0] < -1024 || wObj->position[2] > 1024 || wObj->position[2] < -1024 ){
                Game::check_coords(wObj->x, wObj->y, wObj->position);
            }
            //qDebug() << "new tile" << wObj->x << wObj->y;
            //qDebug() << "";
            x = wObj->x;
            z = wObj->y;
            
            t2Tile = tile[((x)*10000 + z)];
            if (t2Tile == NULL){
                tile[(x)*10000 + z] = new Tile(x, z);
                t2Tile = tile[((x)*10000 + z)];
                t2Tile->initNew();
            }
            if (modifiedWorldTiles[((x)*10000 + z)] == NULL)
                modifiedWorldTiles[((x)*10000 + z)] = t2Tile;
            //
            t2Tile->placeObject(wObj);
            if(wObj->typeID == wObj->trackobj || wObj->typeID == wObj->dyntrack){
                int *u = new int[6];
                u[0] = oldx;
                u[1] = oldz;
                u[2] = olduid;
                u[3] = x;
                u[4] = z;
                u[5] = wObj->UiD;
                trackObjUpdates.push_back(u);
            }
        }
        
    }
    
    this->trackDB->updateUiDs(trackObjUpdates, oldTrackNodeCount);
    this->roadDB->updateUiDs(trackObjUpdates, oldRoadNodeCount);
    
    if(progress != NULL)
        delete progress;
    
    qDebug() << "## Create MKR Places";
    createMkrPlaces();
    
    // Merge terrain
    if(gui){
        progress = new QProgressDialog("Merging Terrain ...", "", 0, route2->tile.size() + modifiedWorldTiles.size());
        progress->setWindowModality(Qt::WindowModal);
        progress->setCancelButton(NULL);
        progress->setWindowFlags(Qt::CustomizeWindowHint);
        progress->show();
    }
    pi = 0;
    qDebug() << "Load all route2 terrain tiles";
    foreach (Tile* wTile, route2->tile){
        if(progress != NULL){
            progress->setValue((++pi));
            QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        }
       if (wTile == NULL) 
           continue;
       Terrain *t = route2->terrainLib->getTerrainByXY(wTile->x, wTile->z, true);
       if (t == NULL)
           qDebug() << "FAIL terrain NULL";
       else if (!t->loaded)
           qDebug() << "FAIL terrain not loaded";
       else
           qDebug() << t->mojex << t->mojez;
    }
    
    setAsCurrentGameRoute();
    
    qDebug() << "Fill Terrain data";
    Terrain *tTile;
    foreach (Tile* wTile, modifiedWorldTiles){
        if(progress != NULL){
            progress->setValue((++pi));
            QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        }
        if (wTile == NULL) 
            continue;
        tTile = terrainLib->getTerrainByXY(wTile->x, wTile->z, false);
        if(tTile == NULL){
            terrainLib->saveEmpty(wTile->x, -wTile->z);
            if(!terrainLib->reload(wTile->x, wTile->z)){
                qDebug() << "reload terrain fail";
            }
            tTile = terrainLib->getTerrainByXY(wTile->x, wTile->z, false);
            
        }
        if (!tTile->loaded)
           qDebug() << "FAIL main terrain not loaded";
        
        qDebug() << "fill";
        route2->terrainLib->fillTerrainData(tTile, mOffset);
        
    }
    if(progress != NULL)
        delete progress;
    // Other
    

}

void Route::selectObjectsByXYRange(int mojex, int mojez, int minx, int maxx, int minz, int maxz){
    Tile *tTile = tile[mojex*10000 + mojez];
    if (tTile == NULL)
        return;
    QVector<GameObj*> objs;
    tTile->selectObjectsByXYRange(objs, minx, maxx, minz, maxz);
    this->objectSelected(objs);
}

Route::Route(const Route& orig) {
}

Route::~Route() {
    VehiclePreload::cancel();
    stopTileLoading();
    delete tileLoader;
}

namespace {
// Developer switches (task world tile-streaming), read once.
bool tilesOnWorker() {
    static const bool on = qEnvironmentVariable("TSRE_TILE_WORKER") != QLatin1String("0");
    return on;
}
double tileMakeBudgetMs() {
    static const double ms = [] {
        bool ok = false;
        const double value = qEnvironmentVariable("TSRE_TILE_MAKE_MS").toDouble(&ok);
        return ok && value > 0.0 ? value : 2.0;
    }();
    return ms;
}
}

Tile *Route::gatherTile(int x, int z, bool atOnce) {
    Tile *found = tile.value(x * 10000 + z, NULL);
    if (found != NULL)
        return found;
    if (atOnce || !tilesOnWorker())
        return requestTile(x, z, false);
    // Asked for by advanceTileLoading's ring; made later.
    return NULL;
}

void Route::advanceTileLoading(float *playerT, bool atOnce) {
    if (!tilesOnWorker() || !readsOwnTiles())
        return;
    if (tileLoader == NULL)
        tileLoader = new WorldTileLoader();
    // The render radius and one tile beyond, nearest ring first.
    const int cx = (int)playerT[0], cz = (int)playerT[1];
    const int reach = Game::tileLod + 1;
    for (int ring = 0; ring <= reach; ++ring) {
        for (int i = -ring; i <= ring; ++i) {
            for (int j = -ring; j <= ring; ++j) {
                if (std::max(std::abs(i), std::abs(j)) != ring)
                    continue;
                const int x = cx + i, z = cz + j, key = x * 10000 + z;
                if (tile.value(key, NULL) != NULL)
                    continue;
                bool making = false;
                for (Tile *t : tilesMaking)
                    making = making || (t->x == x && t->z == z);
                if (making)
                    continue;
                if (atOnce && ring <= Game::tileLod) {
                    requestTile(x, z, false);
                    continue;
                }
                tileLoader->request(x, z, Tile::filePath(x, z, false), Tile::filePath(x, z, true), reach - ring);
            }
        }
    }
    // Read tiles made within the frame's budget.
    QElapsedTimer clock;
    clock.start();
    const qint64 deadline = qint64(tileMakeBudgetMs() * 1e6);
    while (clock.nsecsElapsed() < deadline) {
        if (tilesMaking.isEmpty()) {
            Tile *read = tileLoader->takeRead();
            if (read == NULL)
                break;
            tilesMaking.append(read);
        }
        Tile *making = tilesMaking.first();
        if (!making->adopt(clock, deadline))
            break;
        tilesMaking.removeFirst();
        tileMade(making);
    }
    if (FrameLog::active())
        FrameLog::add(FrameLog::WorldTileMs, clock.nsecsElapsed() / 1e6);
}

void Route::tileMade(Tile *made) {
    const int key = made->x * 10000 + made->z;
    if (tile.value(key, NULL) != NULL) {
        // Made the old way meanwhile (every such path finishes a loading
        // tile first: this is not expected).
        qWarning() << "World tile" << made->x << -made->z << "made twice; the read one is dropped";
        if (!made->adoptionStarted())
            Tile::discard(made);
        return;
    }
    tile[key] = made;
    if (made->loaded == 1)
        qInfo().noquote() << "World tile" << made->x << -made->z << ":" << made->obiekty.size()
                          << "objects, read in" << made->readMs << "ms on the worker, made in"
                          << qRound(made->madeMs) << "ms over" << made->madeSlices << "frames";
    if (FrameLog::active())
        FrameLog::add(FrameLog::WorldTiles, 1);
}

Tile *Route::finishLoadingTile(int x, int z) {
    for (int i = 0; i < tilesMaking.size(); ++i) {
        Tile *making = tilesMaking[i];
        if (making->x != x || making->z != z)
            continue;
        tilesMaking.removeAt(i);
        QElapsedTimer clock;
        clock.start();
        making->adopt(clock, std::numeric_limits<qint64>::max());
        return making;
    }
    if (tileLoader == NULL)
        return NULL;
    Tile *read = tileLoader->takeNow(x, z);
    if (read == NULL)
        return NULL;
    QElapsedTimer clock;
    clock.start();
    read->adopt(clock, std::numeric_limits<qint64>::max());
    return read;
}

void Route::finishAllTileLoading() {
    QElapsedTimer clock;
    clock.start();
    while (!tilesMaking.isEmpty()) {
        Tile *making = tilesMaking.takeFirst();
        making->adopt(clock, std::numeric_limits<qint64>::max());
        tileMade(making);
    }
    if (tileLoader == NULL)
        return;
    tileLoader->clear();
}

int Route::tilesLoading() const {
    return tilesMaking.size() + (tileLoader != NULL ? tileLoader->pending() : 0);
}

void Route::stopTileLoading() {
    if (tileLoader != NULL)
        tileLoader->clear();
    // The world cells baked from its tiles (renderer task 55).
    WorldCells::clear();
    GroundCover::clear();
    // Those not started are freed; one partly made stays (its objects
    // made: as the route's other tiles, kept).
    for (Tile *making : tilesMaking)
        if (!making->adoptionStarted())
            Tile::discard(making);
    tilesMaking.clear();
}

void Route::loadAddons(){
    this->ref = new Ref((Game::root + "/ROUTES/" + Game::route + "/" + Game::routeName + ".ref"));
    
    QString dirFile = Game::root + "/ROUTES/" + Game::route + "/ADDONS";
    QDir aDir(dirFile);
    if(!aDir.exists()){
        qDebug() << dirFile;
        qDebug() << "# No Addons";
    } else {
        aDir.setFilter(QDir::Files);
        aDir.setNameFilters(QStringList()<<"*.ref");
        foreach(QString file, aDir.entryList()){
            //qDebug()<< dirFile + "/" + file;
            this->ref->loadFile(dirFile + "/" + file);
        }
    }

    if(this->ref != NULL)
        this->ref->expandTemplates();
    this->ref->ensureDynTrackItems();

}

void Route::loadRouteLists(){
    soundList = new SoundList();
    soundList->loadSoundSources(Game::root + "/ROUTES/" + Game::route + "/ssource.dat");
    soundList->loadSoundRegions(Game::root + "/ROUTES/" + Game::route + "/ttype.dat");
    Game::soundList = soundList;
    ForestObj::LoadForestList();
    ForestObj::ForestClearDistance = trk->forestClearDistance;
    CarSpawnerObj::LoadCarSpawnerList();
}

void Route::checkRouteDatabase(){
    trackDB->checkDatabase();
    roadDB->checkDatabase();
    
}

bool Route::checkTrackSectionDatabase(){
    if(!this->tsection->dataOutOfSync)
        return true;
    
    qDebug() << "tsection out of sync !!!";
    if(Game::exploreMode)
        return true;
    if(!Game::writeEnabled)
        return true;
    if(!Game::writeTDB || !Game::writeTDBSessionAllowed)
        return true;
    
    // Edit mode. Make an action regarding not synced tsection data
    ActionChooseDialog dialog(4);
    dialog.setWindowTitle(
        //% "TDB Error"
        qtTrId("tsre.world.route.title.tdb.error"));
    dialog.setInfoText("Route Track Section database is out of sync with your Global database.\n"
                       "Choose action:");
    dialog.pushAction("FIX", "Convert route database to current Global now");
    dialog.pushAction("VIEW", "Disable writing to TDB - avoid editing tracks and interactives");
    dialog.pushAction("IGNORE", "Ignore and continue - saving route may destroy your route");
    dialog.pushAction("EXIT", "Quit TSRE now");
    dialog.exec();
    qDebug() << dialog.actionChoosen;
    
    if(dialog.actionChoosen == "FIX"){
        SettingsManager::instance().setSessionValue(
                    "core.route.loading.preloadAllWorldFiles", true);
        preloadWFiles(true);
        // load tsection with autofix
        this->tsection = new TSectionDAT(true);
        // update ids inside W files
        foreach (Tile* tTile, tile){
            if (tTile == NULL) continue;
            if (tTile->loaded == 1) {
                tTile->updateTrackSectionInfo(tsection->autoFixedShapeIds, tsection->autoFixedSectionIds);
             }
        }
        ErrorMessage *e = new ErrorMessage(
            ErrorMessage::Type_Info, 
            ErrorMessage::Source_Editor, 
            QString("Route Track Section synced by TSRE. "),
                    "TSRE made automatic conversion of route database to current Global."
                    );
        ErrorMessagesLib::PushErrorMessage(e);
        
        
        return true;
    } 
    ErrorMessage *e = new ErrorMessage(
    ErrorMessage::Type_Error, 
    ErrorMessage::Source_TDB, 
    QString("Route Track Section database is out of sync with your Global database. "),
            "Route Track Section isn't compatibile with your current Global database. \n"
            "Check route installation for custom Global or convert Route using TSRE. \n"
            "Editing route may cause fatal errors. Make sure that writing to TDB is disabled."
        );
    ErrorMessagesLib::PushErrorMessage(e);
    if(dialog.actionChoosen == "VIEW"){
        Game::writeTDBSessionAllowed = false;
        return true;
    }
    if(dialog.actionChoosen == "IGNORE"){
        // just do nothing
        return true;
    } 
    if(dialog.actionChoosen == "EXIT"){
        loaded = false;
        return false;
    }

    return true;
}

void Route::activitySelected(Activity* selected){
    currentActivity = selected;
    // A timetable set's vehicles read ahead for its run: Play and Drive
    // then find their files read (VehiclePreload).
    if (selected == nullptr || !selected->isTimetables()) {
        VehiclePreload::cancel();
        return;
    }
    const QString consistDirectory = Game::root + "/TRAINS/CONSISTS/";
    QStringList consists;
    QSet<QString> listed;
    for (const auto &timetable : selected->timetables)
        for (const OrTimetable::Train &train : timetable->trains)
            for (const OrTimetable::ConsistPart &part : train.consists) {
                const QString file = consistDirectory + OrTimetable::ConsistFile(part.name);
                if (!listed.contains(file.toLower())) {
                    listed.insert(file.toLower());
                    consists << file;
                }
            }
    QSet<QString> loaded;
    if (Game::currentEngLib != nullptr)
        for (const auto &entry : Game::currentEngLib->eng)
            if (entry.second != nullptr)
                loaded.insert(entry.second->hashid);
    VehiclePreload::start(selected, consists, Game::root + "/TRAINS/TRAINSET", Game::root, Game::routeFolder(),
                          Settings::boolean("core.content.loading.preferOpenRailsEng"), loaded);
}

Trk *Route::getTrk(){
    return this->trk;
}

int Route::getStartTileX(){
    return this->trk->startTileX;
}

int Route::getStartTileZ(){
    return this->trk->startTileZ;
}

float Route::getStartpX(){
    return this->trk->startpX;
}

float Route::getStartpZ(){
    return this->trk->startpZ;
}

bool Route::getStartLatitudeLongitude(double &latitude, double &longitude) {
    if (Game::GeoCoordConverter == NULL)
        return false;
    PreciseTileCoordinate start;
    start.TileX = getStartTileX();
    start.TileZ = getStartTileZ();
    start.setWxyz(getStartpX(), 0, -getStartpZ());
    IghCoordinate internal;
    LatitudeLongitudeCoordinate geographic;
    if (Game::GeoCoordConverter->ConvertToInternal(&start, &internal) == NULL
            || Game::GeoCoordConverter->ConvertToLatLon(&internal, &geographic) == NULL
            || !std::isfinite(geographic.Latitude) || !std::isfinite(geographic.Longitude))
        return false;
    latitude = geographic.Latitude;
    longitude = geographic.Longitude;
    return true;
}

void Route::createMkrPlaces(){
    QString key;
    key = "| Route: Stations";
    mkrList[key] = new CoordsRoutePlaces(trackDB, "stations");
    
    key = "| Route: Sidings";
    mkrList[key] = new CoordsRoutePlaces(trackDB, "sidings");
}

void Route::loadMkrList(){
    //this->mkr = new CoordsMkr(Game::root + "/ROUTES/" + Game::route + "/" + Game::routeName +".mkr");
    QDir dir(Game::root + "/ROUTES/" + Game::route);
    dir.setFilter(QDir::Files);
    foreach(QString dirFile, dir.entryList()){
        QString countryCode;
        if (CoordsCountryPlaces::isCountryPlacesFile(
                    dirFile, &countryCode)) {
            const QString key = QStringLiteral("| Country places: %1")
                    .arg(countryCode);
            mkrList[key] = new CoordsCountryPlaces(dir.filePath(dirFile));
        } else if(dirFile.endsWith(".mkr", Qt::CaseInsensitive))
            mkrList[(dirFile).toLower()] = new CoordsMkr(Game::root + "/ROUTES/" + Game::route + "/" + dirFile);
        else if(dirFile.endsWith(".kml", Qt::CaseInsensitive))
            mkrList[(dirFile).toLower()] = new CoordsKml(Game::root + "/ROUTES/" + Game::route + "/" + dirFile);
        else if(dirFile.endsWith(".gpx", Qt::CaseInsensitive))
            mkrList[(dirFile).toLower()] = new CoordsGpx(Game::root + "/ROUTES/" + Game::route + "/" + dirFile);
    }
    if(mkrList.size() > 0){
        const QString defaultKey = (Game::routeName + ".mkr").toLower();
        if(mkrList.contains(defaultKey) && mkrList.value(defaultKey) != NULL){
            if(mkrList.value(defaultKey)->loaded)
                mkr = mkrList.value(defaultKey);
            else
                mkr = mkrList.begin().value();
                //mkr = mkrList[(Game::routeName+".mkr").toLower().toStdString()];
        } else {
            mkr = mkrList.begin().value();
        }
    }
}

bool Route::reloadCountryPlaces(const QString &countryCode, QString *error) {
    const QString fileName = CoordsCountryPlaces::fileNameForCountry(countryCode);
    if (fileName.isEmpty()) {
        if (error) *error = QStringLiteral("Invalid country code: %1")
                .arg(countryCode);
        return false;
    }
    std::unique_ptr<CoordsCountryPlaces> replacement(
            new CoordsCountryPlaces(QDir(Game::root).filePath(
                QStringLiteral("ROUTES/%1/%2").arg(Game::route, fileName))));
    if (!replacement->loaded) {
        if (error) *error = replacement->errorString();
        return false;
    }

    const QString key = QStringLiteral("| Country places: %1")
            .arg(countryCode.trimmed().toUpper());
    Coords *previous = mkrList.value(key, NULL);
    const bool wasSelected = previous != NULL && mkr == previous;
    mkrList.insert(key, replacement.release());
    if (wasSelected || mkr == NULL) mkr = mkrList.value(key);
    delete previous;
    if (error) error->clear();
    return true;
}

void Route::setMkrFile(QString name){
    Coords *selected = mkrList.value(name, NULL);
    if(selected != NULL)
        this->mkr = selected;
}

void Route::loadActivities(){
    // The route's folder, or on a server's client the server's files (task
    // server 05: a run's data).
    const QString folder = Game::root + "/ROUTES/" + Game::route + "/ACTIVITIES";
    if(!RouteFiles::folderExists(folder))
        return;
    for(const QString &actfile : RouteFiles::entries(folder, {"*.act"})){
        activityId.push_back(ActLib::AddAct(folder, actfile));
    }
    
    //for(int i = 0; i < ActLib::jestact; i++){
    //    ActLib::Act[i]->setRouteContent(&path, &service, &traffic);
    //}

    qDebug() << "activity loaded";
    return;
}

void Route::loadTimetableSets() {
    const QString folder = Game::root + "/ROUTES/" + Game::route + "/ACTIVITIES/OPENRAILS";
    if (!RouteFiles::folderExists(folder))
        return;
    for (const QString &file : RouteFiles::entries(folder))
        for (const QString &ending : {".timetable-or", ".timetable_or", ".timetablelist-or", ".timetablelist_or"})
            if (file.endsWith(ending, Qt::CaseInsensitive))
                timetableSetId.push_back(ActLib::AddTimetableSet(folder, file));
}

void Route::loadServices(){
    const QString folder = Game::root + "/ROUTES/" + Game::route + "/SERVICES";
    if(!RouteFiles::folderExists(folder))
        return;
    for(const QString &actfile : RouteFiles::entries(folder, {"*.srv"})){
        int id = ActLib::AddService(folder, actfile);
        //service.push_back(ActLib::Services[id]);
    }

    qDebug() << "service loaded";
    return;
}

void Route::loadTraffic(){
    const QString folder = Game::root + "/ROUTES/" + Game::route + "/TRAFFIC";
    if(!RouteFiles::folderExists(folder))
        return;
    for(const QString &actfile : RouteFiles::entries(folder, {"*.trf"})){
        int id = ActLib::AddTraffic(folder, actfile);
        //traffic.push_back(ActLib::Traffics[id]);
    }
    qDebug() << "traffic loaded";
    return;
}

void Route::loadPaths(){
    const QString folder = Game::root + "/ROUTES/" + Game::route + "/PATHS";
    if(!RouteFiles::folderExists(folder))
        return;
    for(const QString &actfile : RouteFiles::entries(folder, {"*.pat"})){
        int id = ActLib::AddPath(folder, actfile);
        if(!path.contains(ActLib::Paths[id]))
            path.push_back(ActLib::Paths[id]);
    }

    qDebug() << "paths loaded";
    return;
}

WorldObj* Route::getObj(int x, int z, int id) {
    Tile *tTile;

    tTile = tile[((x)*10000 + z)];
    if (tTile == NULL)
        return NULL;
    return tTile->getObj(id);

}

WorldObj* Route::findNearestObj(int x, int z, float* pos){
    Game::check_coords(x, z, pos);
    Tile *tTile;
    //try {
    tTile = tile[((x)*10000 + z)];
    if (tTile == NULL)
        return NULL;
    return tTile->findNearestObj(pos);
}

void Route::transalteObj(int x, int z, float px, float py, float pz, int uid) {
    Tile *tTile;

    tTile = tile[((x)*10000 + z)];
    if (tTile == NULL)
        return;
    tTile->transalteObj(px, py, pz, uid);

}

void Route::updateSim(float *playerT, float deltaTime){
    if(!loaded) return;
    
    int mintile = -Game::tileLod;
    int maxtile = Game::tileLod;

    Tile *tTile;
    for (int i = mintile; i <= maxtile; i++) {
        for (int j = maxtile; j >= mintile; j--) {
            tTile = tile[((int)playerT[0] + i)*10000 + (int)playerT[1] + j];
            if (tTile == NULL)
                continue;
            if (tTile->loaded == 1) {
                tTile->updateSim(deltaTime);
            }
        }
    }
    
    if(currentActivity != NULL){
        currentActivity->updateSim(playerT, deltaTime);
    }
}

// An object the other side sent (the server and client mode), on a tile of
// this route. Applied only to a loaded tile: the server refuses an object on
// a tile it has not got (task server 01, B3); a client leaves it to the
// tile's data, still to come from the server. NULL and why in `refusal` when
// not applied.
WorldObj* Route::updateWorldObjData(FileBuffer *data, QString *refusal, ObjectRecord *record,
                                     const NewObjectCheck &newObject){
    QString sh;
    int x = 0;
    int z = 0;
    WorldObj *nowy = NULL;
    bool objloaded = true;
    bool found = false;
    
    while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
        if (sh == ("x")) {
            x = ParserX::GetNumber(data);
            ParserX::SkipToken(data);
            continue;
        }
        if (sh == ("z")) {
            z = ParserX::GetNumber(data);
            ParserX::SkipToken(data);
            continue;
        }
        if (sh == ("remove")) {
            objloaded = false;
            ParserX::SkipToken(data);
            continue;
        }
        if (!found && (nowy = WorldObj::createObj(sh)) != NULL) {
            found = true;
            while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
                nowy->set(sh, data);
                ParserX::SkipToken(data);
            }
            ParserX::SkipToken(data);
            continue;
        }
        ParserX::SkipToken(data);
        continue;
    }
    ObjectRecord parsed;
    parsed.x = x;
    parsed.z = z;
    parsed.uid = nowy != NULL ? nowy->UiD : 0;
    parsed.typeID = nowy != NULL ? nowy->typeID : -1;
    parsed.sound = nowy != NULL && nowy->isSoundItem();
    if (record != NULL)
        *record = parsed;
    if (nowy == NULL) {
        if (refusal != NULL)
            *refusal = "no object in the record";
        return NULL;
    }
    Tile *target = tile.value(x*10000+z, NULL);
    if (target == NULL || target->loaded != 1) {
        // Freed: parsed only, never loaded or placed (the review: a refused
        // object was kept, one a message).
        delete nowy;
        if (refusal != NULL)
            *refusal = QString("tile %1 %2 is not here").arg(x).arg(-z);
        return NULL;
    }
    if (newObject && objloaded && target->findObject(parsed.uid, parsed.typeID) == NULL) {
        const QString why = newObject(parsed);
        if (!why.isEmpty()) {
            delete nowy;
            if (refusal != NULL)
                *refusal = why;
            return NULL;
        }
    }
    WorldObj *replaced = target->replaceWorldObj(nowy);
    nowy->loaded = objloaded;
    // Nothing in the editor goes on pointing at the old one (task server 02).
    if (replaced != NULL && Game::serverClient != NULL)
        emit Game::serverClient->objectReplaced(replaced);
    return nowy;
}

void Route::loadTSectionData(FileBuffer *data){
    if(refreshingFromServer)
        tsection->clearRouteSections();
    tsection->loadRouteUtf16Data(data, false);
    tsection->routeMaxIdx += 2 - tsection->routeMaxIdx % 2;
    tsection->routeShapes++;
    if(Game::serverClient != NULL && !refreshingFromServer){
        loadingProgress++;
        load();
    }
}

void Route::loadQuadTreeDetailed(FileBuffer *data){
    terrainLib->loadQuadTreeDetailed(data);
    if(Game::serverClient != NULL){
        loadingProgress++;
        load();
    }
}

void Route::loadQuadTreeDistant(FileBuffer *data){
    terrainLib->loadQuadTreeDistant(data);
    if(Game::serverClient != NULL){
        loadingProgress++;
        load();
    }
}

void Route::loadTrkData(FileBuffer *data){
    trk = new Trk();
    trk->loadUtf16Data(data);
    if(Game::serverClient != NULL){
        loadingProgress++;
        load();
    }
}
    
void Route::loadTdbData(FileBuffer *data, QString type){
    bool road = false;
    if(type == "rdb")
        road = true;
    
    QString sh;
    int x = 0;
    int z = 0;
    while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
        qDebug() << sh;
        if (sh == "trackdb") {
            TDB *t = NULL;
            if(Game::serverClient == NULL){
                t = new TDB(tsection, road);
            } else {
                t = new TDBClient(tsection, road);
            }
            t->loadUtf16Data(data);
            // The signals' directions, as a local load completes them from
            // the .tit (the server sends the TDB only).
            t->checkTrSignalRDirs();
            if(!t->isRoad()){
                t->speedPostDAT = new SpeedPostDAT();
                t->sigCfg = new SigCfg();
                this->trackDB = t;
                Game::trackDB = t;
            } else {
                this->roadDB = t;
                Game::roadDB = t;
            }
            t->loaded = true;
            
            if(Game::serverClient != NULL && !refreshingFromServer){
                loadingProgress++;
                load();
            }
            ParserX::SkipToken(data);
            continue;
            
        }
        ParserX::SkipToken(data);
    }
}

void Route::updateTileData(FileBuffer *data){
    QString sh;
    int x = 0;
    int z = 0;
    while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
        qDebug() << sh;
        if (sh == ("x")) {
            x = ParserX::GetNumber(data);
            ParserX::SkipToken(data);
            continue;
        }
        if (sh == ("z")) {
            z = ParserX::GetNumber(data);
            ParserX::SkipToken(data);
            continue;
        }
        if (sh == ("tr_worldfile")) {
            // The tile asked for (a client's): its stand-in, never loaded,
            // freed.
            Tile *previous = tile.value(x*10000+z, NULL);
            tile[x*10000+z] = new Tile(x, z, data);
            if (previous != NULL && previous->loaded != 1)
                delete previous;
            // A loaded tile asked for again (a refresh): kept, not freed;
            // nothing in the editor goes on pointing into it.
            else if (previous != NULL && Game::serverClient != NULL)
                emit Game::serverClient->tileReplaced(x, z);
            ParserX::SkipToken(data);
            continue;
        }
        ParserX::SkipToken(data);
        continue;
    }
}

void Route::preloadWFiles(bool gui){
    finishAllTileLoading();
    Tile *tTile;
    
    QString path = Game::root + "/ROUTES/" + Game::route + "/WORLD";
    QDir dir(path);
    //qDebug() << path;
    dir.setFilter(QDir::Files);
    dir.setNameFilters(QStringList()<<"*.w");
    
    if (!dir.exists()) {
        qDebug() << "route W dir not exist - aborting";
        return;
    }
        
    int WX = 0, WZ = 0;
    unsigned long long timeNow = QDateTime::currentMSecsSinceEpoch();
    QProgressDialog *progress = NULL;
    if(gui){
        progress = new QProgressDialog("Loading All World Files ...", "", 0, dir.entryList().size());
        progress->setWindowModality(Qt::WindowModal);
        progress->setCancelButton(NULL);
        progress->setWindowFlags(Qt::CustomizeWindowHint);
        progress->show();
    }
    
    int i = 0;
    foreach(QString wfile, dir.entryList()){
        if(wfile.length() != 17){
            qDebug() << "# W File undefined name " << wfile;
        }
        QString wxString = wfile.sliced(1, 7);
        QString wzString = wfile.sliced(8, 7);
        WX = wxString.toInt();
        WZ = -wzString.toInt();
        tTile = tile[(WX)*10000 + WZ];

        if (tTile == NULL){
            qDebug() << wxString << wzString << "-" << WX << WZ;
            tile[(WX)*10000 + WZ] = new Tile(WX, WZ);
        }
        if(progress != NULL){
            progress->setValue((++i));
            QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
        }
    }

    qDebug() << "#W Files preloaded: " << (QDateTime::currentMSecsSinceEpoch() - timeNow)/1000<< "s";
    delete progress;
    
}

// Use this function to init W files if loaded before route data.
void Route::preloadWFilesInit(){
    foreach (Tile* tTile, tile){
        if (tTile == NULL) continue;
        if (tTile->loaded == 1) {
            tTile->loadInit();
        }
    }
    /*
    // Do some stats
    QHash<QString, int> names;
    
    foreach (Tile* tTile, tile){
        if (tTile == NULL) continue;
        if (tTile->loaded != 1) continue;
        for (auto it = tTile->obiekty.begin(); it != tTile->obiekty.end(); ++it) {
            WorldObj* obj = (WorldObj*) it->second;
            if(obj == NULL) 
                continue;
            if(obj->typeID == obj->trackobj)
                names[obj->fileName] += 1;
        }
    }
    
    QHashIterator<QString, int> i(names);
    qDebug() << "Track Shapes";
    while (i.hasNext()) {
        i.next();
        qDebug() << i.key() << " : " << i.value();
    }*/
}

void Route::pushRenderItems(RenderQueue &queue, float * playerT, float* playerW, float* target, float playerRot, float fov, int renderMode) {
    if(!loaded) return;
    
    int mintile = -Game::tileLod;
    int maxtile = Game::tileLod;

    if(renderMode == RenderQueue::RENDER_SELECTION){
        mintile = -1;
        maxtile = 1;
    }
    
    // The hold ends when the camera leaves the tile it arrived on.
    if (autoNewTileHeld && ((int)playerT[0] != heldTileX || (int)playerT[1] != heldTileZ))
        autoNewTileHeld = false;
    // World tiles read on a worker and made over frames (task world
    // tile-streaming); at once after a jump (whole view) and for picking.
    const bool tilesAtOnce = Game::ignoreLoadLimits || renderMode == RenderQueue::RENDER_SELECTION;
    if (renderMode == RenderQueue::RENDER_DEFAULT)
        advanceTileLoading(playerT, tilesAtOnce);
    // The world cells (renderer task 55): baked for the loaded tiles near
    // the camera, made ready, and the objects marked that the ready ones
    // draw, before the gather; the ready ones pushed after it.
    if (renderMode == RenderQueue::RENDER_DEFAULT)
        WorldCells::frame(*this, playerT, playerW);
    // Ground cover (task terrain ground-cover): its cells made and freed.
    if (renderMode == RenderQueue::RENDER_DEFAULT)
        GroundCover::frame(*this, playerT, playerW);
    Tile *tTile;
    for (int i = mintile; i <= maxtile; i++) {
        for (int j = maxtile; j >= mintile; j--) {
            tTile = gatherTile((int)playerT[0] + i, (int)playerT[1] + j, tilesAtOnce);
            if(tTile == NULL)
                continue;
            
            if(Game::autoNewTiles && !autoNewTileHeld)
                if (i == 0 && j == 0)
                    if (tTile->loaded == -2) {
                        Route::newTile((int)playerT[0] + i, (int)playerT[1] + j);
                        tTile = tile[((int)playerT[0] + i)*10000 + (int)playerT[1] + j];
                    }
            if (tTile->loaded == 1) {
                queue.pushTransform();
                Mat4::translate(queue.transform(), queue.transform(), 2048 * i, 0, 2048 * j);
                tTile->pushRenderItems(queue, playerT, playerW, target, fov, renderMode);
                queue.popTransform();
            }
        }
    }
    // The ready world cells, for the views that draw them.
    if (renderMode == RenderQueue::RENDER_DEFAULT) {
        WorldCells::push(queue, playerT, playerW, target);
        GroundCover::push(queue, playerT, playerW, target);
    }

    Game::ignoreLoadLimits = false;
}

void Route::pushRenderOverlays(RenderQueue &queue, float* playerT, float* playerW, float playerRot, int renderMode) {
    if (renderMode == RenderQueue::RENDER_DEFAULT) {
        if (Game::viewTrackDbLines && trackDB != NULL)
            trackDB->pushRenderAll(queue, playerT, playerRot);
        if (Game::viewTsectionLines && trackDB != NULL)
            trackDB->pushRenderLines(queue, playerT, playerRot);
        if (Game::viewTrackDbLines && roadDB != NULL)
            roadDB->pushRenderAll(queue, playerT, playerRot);
        if (Game::viewTsectionLines && roadDB != NULL)
            roadDB->pushRenderLines(queue, playerT, playerRot);
        if (Game::viewMarkers)
            if (this->mkr != NULL)
                this->mkr->pushRenderItems(queue, playerT, playerW, playerRot);
    }

    // Stations' walk areas (task humans 04): built near the camera on a
    // worker, those near it shown over the scene.
    if (Game::viewWalkAreas && renderMode == RenderQueue::RENDER_DEFAULT) {
        Humans::StationWalkAreas::instance().frame(playerT, playerW);
        Humans::StationWalkAreas::instance().pushOverlay(queue, playerT, playerW);
    }

    if (Game::renderTrItems) {
        if (trackDB != NULL)
            trackDB->pushRenderItems(queue, playerT, playerRot, renderMode);
        if (roadDB != NULL)
            roadDB->pushRenderItems(queue, playerT, playerRot, renderMode);
    }

    if (currentActivity != NULL) {
        currentActivity->pushRenderItems(queue, playerT, playerRot, renderMode);
    }
    // People at the stations (tasks humans 05, 06), while the simulation
    // shows the activity; the main view only (the shadow maps take them
    // from its queue).
    if (renderMode == RenderQueue::RENDER_DEFAULT)
        Humans::StationPeople::instance().frame(queue, playerT, playerW, currentActivity);
    // The run's player characters (task characters 02): walking or left
    // standing.
    if (renderMode == RenderQueue::RENDER_DEFAULT)
        Characters::Cast::instance().push(queue);

    for (int i = 0; i < path.size(); i++) {
        if (path[i]->isSelected())
            path[i]->pushRenderItems(queue, playerT, renderMode);
    }
}

void Route::setTerrainTextureToObj(int x, int y, float *pos, Brush* brush, WorldObj* obj){
    if(obj == NULL)
        obj = Route::findNearestObj(x, y, pos);
    if(obj == NULL)
        return;
    if(obj->typeID == WorldObj::trackobj){
        setTerrainTextureToTrack(x, y, pos, brush, 0);
        return;
    }
    if(!obj->hasLinePoints())
        return;

    float* punkty = new float[10000];
    float* ptr = punkty;
    obj->getLinePoints(ptr);
    int length = ptr - punkty;
    qDebug() << "lo "<<length;
    Game::terrainLib->setTextureToTrackObj(brush, punkty, length, obj->x, obj->y);
    delete[] punkty;
}

void Route::setTerrainTextureToTrack(int x, int y, float* pos, Brush* brush, int mode){
    Game::check_coords(x, y, pos);
    float playerT[2];
    playerT[0] = x;
    playerT[1] = y;
    float tp[3];
    Vec3::copy(tp,pos);
    int ok1, ok2;
    QVector<float> punkty;
    punkty.reserve(10000);
    if(placementAutoTargetType == 0) {
        this->trackDB->getVectorSectionPoints(x, y, pos, punkty, mode);
    } else if(placementAutoTargetType == 1) {
        this->roadDB->getVectorSectionPoints(x, y, pos, punkty, mode);
    } else if(placementAutoTargetType == 2) {
        bool road = false;
        ok1 = this->trackDB->findNearestPositionOnTDB(playerT, tp, NULL, NULL);
        ok2 = this->roadDB->findNearestPositionOnTDB(playerT, tp, NULL, NULL);
        if(ok2 >= 0)
            if(ok1 < 0 || ok2 < ok1){
                road = true;
        }
        if(road)
            this->roadDB->getVectorSectionPoints(x, y, pos, punkty, mode);
        else
            this->trackDB->getVectorSectionPoints(x, y, pos, punkty, mode);
    }
    int length = punkty.length();
    qDebug() << "l "<<length;
    Game::terrainLib->setTextureToTrackObj(brush, punkty.data(), length, x, y);
}

void Route::setTerrainToTrackObj(WorldObj* obj, Brush* brush){
    if(obj == NULL) return;
    if(obj->typeObj != WorldObj::worldobj)
        return;
    
    if(obj->typeID == obj->groupobject) {
        GroupObj *gobj = (GroupObj*)obj;
        for(int i = 0; i < gobj->objects.size(); i++ ){
            setTerrainToTrackObj(gobj->objects[i], brush);
        }
        return;
    }
    
    if(obj->type == "trackobj" || obj->type == "dyntrack" ){
        // KEY_F follows the selected World object. Its TDB vector section may
        // still describe an earlier transform when the object has been moved.
        const float offset = 0;//-0.3;
        auto applyPath = [&](QVector<float> &points, float *pathMatrix) {
            if (points.size() < 6)
                return;
            Game::terrainLib->setTerrainToTrackObj(
                        brush, points.data(), points.size(), obj->x, obj->y,
                        pathMatrix, offset, true);
        };

        if (obj->type == "dyntrack") {
            DynTrackObj *dynTrack = static_cast<DynTrackObj*>(obj);
            if (dynTrack->sections == NULL)
                return;

            QVector<float> points;
            points.reserve(10000);
            float pathMatrix[16];
            float generationMatrix[16];
            Mat4::copy(pathMatrix, obj->matrix);
            Mat4::copy(generationMatrix, pathMatrix);
            for (int sectionIndex = 0; sectionIndex < 5; ++sectionIndex) {
                const DynTrackObj::Section &source =
                        dynTrack->sections[sectionIndex];
                if (source.sectIdx > 1000000)
                    continue;
                if (source.type != 0 && source.type != 1)
                    continue;
                TSection section(0, source.type, source.a, source.r);
                section.getPoints(points, generationMatrix);
            }
            applyPath(points, pathMatrix);
            return;
        }

        if (tsection == NULL || obj->sectionIdx < 0)
            return;
        const auto shapeIterator = tsection->shape.find(obj->sectionIdx);
        if (shapeIterator == tsection->shape.end()
                || shapeIterator->second == NULL
                || shapeIterator->second->path == NULL)
            return;

        TrackShape *shape = shapeIterator->second;
        constexpr float DegreesToRadians = 0.01745329251994329577f;
        for (int pathIndex = 0; pathIndex < shape->numpaths; ++pathIndex) {
            const TrackShape::SectionIdx &path = shape->path[pathIndex];
            float pathRotation[4];
            float pathPosition[3];
            float localPathMatrix[16];
            float pathMatrix[16];
            float generationMatrix[16];
            Quat::fill(pathRotation);
            Quat::rotateY(pathRotation, pathRotation,
                          -path.rotDeg * DegreesToRadians);
            Vec3::set(pathPosition, -path.pos[0], path.pos[1], path.pos[2]);
            Mat4::fromRotationTranslation(localPathMatrix, pathRotation,
                                          pathPosition);
            Mat4::multiply(pathMatrix, obj->matrix, localPathMatrix);
            Mat4::copy(generationMatrix, pathMatrix);

            QVector<float> points;
            points.reserve(10000);
            bool validPath = true;
            const int sectionCount = std::min(
                        path.n, TrackShape::MaxSectionIdxCount);
            for (int sectionIndex = 0; sectionIndex < sectionCount;
                 ++sectionIndex) {
                const auto sectionIterator = tsection->sekcja.find(
                            static_cast<int>(path.sect[sectionIndex]));
                if (sectionIterator == tsection->sekcja.end()
                        || sectionIterator->second == NULL) {
                    validPath = false;
                    break;
                }
                sectionIterator->second->getPoints(points, generationMatrix);
            }
            if (validPath)
                applyPath(points, pathMatrix);
        }
    } else if(obj->hasLinePoints()) {
        float* punkty = new float[10000];
        float* ptr = punkty;
        obj->getLinePoints(ptr);
        int length = ptr - punkty;
        qDebug() << "l "<<length;
        Game::terrainLib->setTerrainToTrackObj(brush, punkty, length, obj->x, obj->y, obj->matrix);
        delete[] punkty;
    }
}

ActivityObject* Route::getActivityObject(int id){
    if(currentActivity == NULL)
        return NULL;
    return currentActivity->getObjectById(id);
    return NULL;
}

Consist* Route::getActivityConsist(int id){
    if(currentActivity == NULL)
        return NULL;
    return currentActivity->getServiceConsistById(id);
}

Activity* Route::getCurrentActivity(){
    if(currentActivity == NULL)
        return NULL;
    return currentActivity;
}

float Route::getDistantTerrainYOffset(){
    return trk->distantTerrainYOffset;
}

WorldObj* Route::placeObject(int x, int z, float* p) {
    float* q = new float[4];
    Quat::fill((float*)q);
    return placeObject(x, z, p, (float*) q, 0, ref->selected);
}

WorldObj* Route::placeObject(int x, int z, float* p, float* q, float elev) {
    return placeObject(x, z, p, q, elev, ref->selected);
}

WorldObj* Route::placeObject(int x, int z, float* p, float* q, float elev, Ref::RefItem* r) {
    if(r == NULL) 
        return NULL;
    Game::check_coords(x, z, p);

    // pozycja wzgledem TDB:
    int itemTrackType = WorldObj::isTrackObj(r->type);
    
    if(itemTrackType != 0){
        Undo::PushTrackDB(trackDB, false);
        Undo::PushTrackDB(roadDB, true);
    }
    
    float* tpos = NULL;
    if(placementStickToTarget){
            tpos = new float[3];
            float* playerT = Vec2::fromValues(x, z);
            float* playerT2 = Vec2::fromValues(x, z);
            float tp[3], tp2[3];
            float tq[4], tq2[3];
            Vec3::copy(tp, p);
            Quat::copy(tq, q);
            Vec3::copy(tp2, p);
            Quat::copy(tq2, q);
            int ok = -1;
            if(placementAutoTargetType == 0) {
                ok = this->trackDB->findNearestPositionOnTDB(playerT, tp, tq, tpos);
            } else if(placementAutoTargetType == 1) {
                ok = this->roadDB->findNearestPositionOnTDB(playerT, tp, tq, tpos);
            } else if(placementAutoTargetType == 2) {
                ok = this->trackDB->findNearestPositionOnTDB(playerT, tp, tq, tpos);
                int ok2 = this->roadDB->findNearestPositionOnTDB(playerT2, tp2, tq2, tpos);
                if(ok2 >= 0)
                    if(ok < 0 || ok2 < ok){
                        ok = ok2;
                        Vec3::copy(tp, tp2);
                        Quat::copy(tq, tq2);
                        Vec2::copy(playerT, playerT2);
                    }
            }
            if(ok >= 0 && ok <= Game::snapableRadius) {
                Quat::copy(q, tq);
                if(!snapableOnlyRotation){
                    Vec3::copy(p, tp);
                    x = playerT[0];
                    z = playerT[1];
                }
            }
    }
    if(itemTrackType == 1){
        tpos = new float[3];
        float* playerT = Vec2::fromValues(x, z);
        int ok = this->trackDB->findNearestPositionOnTDB(playerT, p, q, tpos);
        if(ok < 0) return NULL;
        x = playerT[0];
        z = playerT[1];
    }
    if(itemTrackType == 2){
        tpos = new float[3];
        float* playerT = Vec2::fromValues(x, z);
        int ok = this->roadDB->findNearestPositionOnTDB(playerT, p, q, tpos);
        if(ok < 0) return NULL;
        x = playerT[0];
        z = playerT[1];
    } 
    if(itemTrackType == 3){
        tpos = new float[3];
        float* playerT = Vec2::fromValues(x, z);
        int ok = this->roadDB->findNearestPositionOnTDB(playerT, p, q, tpos);
        if(ok < 0) return NULL;
        float* buffer;
        int len;
        this->roadDB->getVectorSectionLine(buffer, len, playerT[0], playerT[1], tpos[0]);
        qDebug() << "len "<<len;
        bool ok1 = this->trackDB->getSegmentIntersectionPositionOnTDB(playerT, buffer, len, p, q, tpos);
        if(!ok1) return NULL;
        x = playerT[0];
        z = playerT[1];
        //return NULL;
    }

    Tile *tTile = requestTile(x, z);
    if(tTile == NULL) return NULL;
    if(tTile->loaded != 1) return NULL;
    
    int snapableSide = -1;
    if(placementStickToTarget && placementAutoTargetType == 3){
        snapableSide = tTile->getNearestSnapablePosition(p, q);
    }
        
    float endp[5];
    memset(endp, 0, sizeof(endp));
    endp[3] = 1;
    float firstPos[3];
    if ((r->type == "trackobj" || r->type == "dyntrack" )) {
        if(r->type == "dyntrack"){
            this->roadDB->setDefaultEnd(0);
            this->trackDB->setDefaultEnd(0);
        }
        qDebug() <<"1: "<< x <<" "<<z<<" "<<p[0]<<" "<<p[1]<<" "<<p[2]; 
        int oldx = x;
        int oldz = z;
        Vec3::copy(firstPos, p);
        TDB *placementDB = NULL;
        if(r->type == "dyntrack")
            placementDB = DynTrackObj::isRoadStaticFlags(r->staticFlags)
                    ? this->roadDB : this->trackDB;
        else
            placementDB = this->tsection->isRoadShape(r->value)
                    ? this->roadDB : this->trackDB;
        placementDB->findPosition(x, z, p, q, endp, r->value);
        Game::check_coords(x, z, p);
        firstPos[0] -= (x-oldx)*2048;
        firstPos[2] -= (z-oldz)*2048;
        qDebug() <<"2: "<< x <<" "<<z<<" "<<p[0]<<" "<<p[1]<<" "<<p[2]; 
        tTile = requestTile(x, z);
        if(tTile == NULL) return NULL;
        if(tTile->loaded != 1) return NULL;
    }

    WorldObj* nowy = tTile->placeObject(p, q, r, tpos);

    if ((r->type == "trackobj" || r->type == "dyntrack" )&& nowy != NULL) {
        if(nowy->endp == 0) nowy->endp = new float[5];
        memcpy(nowy->endp, endp, sizeof(float)*5);
        Vec3::copy(nowy->firstPosition,firstPos);
    }   
    nowy->snapped(snapableSide);
    if(nowy->typeID == nowy->sstatic){
        moveWorldObjToTile(nowy->x, nowy->y, nowy);
    }

    if(elev !=0)
        nowy->rotate(elev, 0, 0);

    Undo::PushWorldObjPlaced(nowy); 
    return nowy;
}

float* Route::getPointerPosition(float* out, int &x, int &z, float* pos){
    if(out == NULL)
        return NULL;
    
    Vec3::copy(out, pos);
    
    if(placementStickToTarget){
            float ttpos[3];
            float* playerT = Vec2::fromValues(x, z);
            float* playerT2 = Vec2::fromValues(x, z);
            float tp[3], tp2[3];
            float tq[4], tq2[3];
            Vec3::copy(tp, pos);
            Vec3::copy(tp2, pos);
            int ok = -1;
            if(placementAutoTargetType == 0) {
                ok = this->trackDB->findNearestPositionOnTDB(playerT, tp, tq, ttpos);
            } else if(placementAutoTargetType == 1) {
                ok = this->roadDB->findNearestPositionOnTDB(playerT, tp, tq, ttpos);
            } else if(placementAutoTargetType == 2) {
                ok = this->trackDB->findNearestPositionOnTDB(playerT, tp, tq, ttpos);
                int ok2 = this->roadDB->findNearestPositionOnTDB(playerT2, tp2, tq2, ttpos);
                if(ok2 >= 0)
                    if(ok < 0 || ok2 < ok){
                        ok = ok2;
                        Vec3::copy(tp, tp2);
                        Quat::copy(tq, tq2);
                        Vec2::copy(playerT, playerT2);
                    }
            }
            if(ok >= 0 && ok <= Game::snapableRadius) {
                if(!snapableOnlyRotation){
                    Vec3::copy(out, tp);
                    x = playerT[0];
                    z = playerT[1];
                }
            }
    }
    return out;
}

void Route::dragWorldObject(WorldObj* obj, int x, int z, float* pos){
    if(obj->typeObj != WorldObj::worldobj)
        return;
    
    float tpos[3];
    Vec3::copy(tpos, pos);
    Game::check_coords(x, z, tpos);
    Tile *tTile = requestTile(x, z);
    if(tTile == NULL) return;
    if(tTile->loaded != 1) return;
    int snapableSide = -1;
    float q[4];
    Quat::copy(q, obj->qDirection);
    
    if(placementStickToTarget){
            float ttpos[3];
            float* playerT = Vec2::fromValues(x, z);
            float* playerT2 = Vec2::fromValues(x, z);
            float tp[3], tp2[3];
            float tq[4], tq2[3];
            Vec3::copy(tp, pos);
            Quat::copy(tq, q);
            Vec3::copy(tp2, pos);
            Quat::copy(tq2, q);
            int ok = -1;
            if(placementAutoTargetType == 0) {
                ok = this->trackDB->findNearestPositionOnTDB(playerT, tp, tq, ttpos);
            } else if(placementAutoTargetType == 1) {
                ok = this->roadDB->findNearestPositionOnTDB(playerT, tp, tq, ttpos);
            } else if(placementAutoTargetType == 2) {
                ok = this->trackDB->findNearestPositionOnTDB(playerT, tp, tq, ttpos);
                int ok2 = this->roadDB->findNearestPositionOnTDB(playerT2, tp2, tq2, ttpos);
                if(ok2 >= 0)
                    if(ok < 0 || ok2 < ok){
                        ok = ok2;
                        Vec3::copy(tp, tp2);
                        Quat::copy(tq, tq2);
                        Vec2::copy(playerT, playerT2);
                    }
            }
            if(ok >= 0 && ok <= Game::snapableRadius) {
                Quat::copy(q, tq);
                if(!snapableOnlyRotation){
                    Vec3::copy(tpos, tp);
                    x = playerT[0];
                    z = playerT[1];
                }
            }
    }


    if(obj->typeID == obj->groupobject){
        obj->setPosition(x, z, tpos);
        obj->setMartix();
        return;
    }

    if(obj->isTrackItem() || obj->typeID == obj->ruler
            || obj->typeID == obj->telepole){
        obj->setPosition(x, z, tpos);
        obj->setMartix();
        return;
    }
    
    if (obj->typeID == obj->trackobj || obj->typeID == obj->dyntrack)
        if(roadDB->ifTrackExist(obj->x, obj->y, obj->UiD) || trackDB->ifTrackExist(obj->x, obj->y, obj->UiD)){
            obj->setPosition(x, z, pos);
            obj->setMartix();
            return;
    }
    
    if(placementStickToTarget && placementAutoTargetType == 3){
        snapableSide = tTile->getNearestSnapablePosition(tpos, q, obj->UiD);
    }

    if ((obj->typeID == obj->trackobj || obj->typeID == obj->dyntrack )) {
        if(this->tsection->isRoadShape(obj->sectionIdx)){
            this->roadDB->setDefaultEnd(0);
            this->roadDB->findPosition(x, z, tpos, q, obj->endp, obj->sectionIdx);
        }else{
            this->trackDB->setDefaultEnd(0);
            this->trackDB->findPosition(x, z, tpos, q, obj->endp, obj->sectionIdx);
        }
        tTile = requestTile(x, z);
        if(tTile == NULL) return;
        if(tTile->loaded != 1) return;
    }

    obj->setPosition(tpos);
    Vec3::copy(obj->firstPosition, obj->position);
    obj->setQdirection(q);
    obj->snapped(snapableSide);
    moveWorldObjToTile(x, z, obj);
    obj->setMartix();
    obj->setModified();
}

TRitem *Route::getTrackItem(int TID, int UID){
    if(TID == 0)
        return trackDB->trackItems[UID];
    if(TID == 1)
        return roadDB->trackItems[UID];
    return NULL;
}

void Route::deleteTrackItem(TRitem * item){
    if(item == NULL)
        return;
    unsigned int TID = item->tdbId;
    unsigned int UID = item->trItemId;
    if(TID == 0)
        return trackDB->deleteTrItem(UID);
    if(TID == 1)
        return roadDB->deleteTrItem(UID);
    return;
}

void Route::actPickNewEventLocation(int x, int z, float* p, bool useHeight){
    if(currentActivity == NULL)
        return;
    float tp[3];
    float tpos[3];
    float posT[2];
    
    Vec3::copy(tp, p);
    Game::check_coords(x, z, tp);
    posT[0] = x;
    posT[1] = z;            
    int ok = this->trackDB->findNearestPositionOnTDB(posT, tp, NULL, tpos, useHeight);
    if(ok >= 0){
        Undo::StateBegin();
        Undo::PushActivityData(currentActivity);
        currentActivity->pickNewEventLocation(tpos);
        Undo::StateEnd();
    }
}

// The shown sound outcome plays at the track nearest the pointer.
void Route::actPickSoundLocation(int x, int z, float* p, bool useHeight){
    if(currentActivity == NULL)
        return;
    float tp[3];
    float tpos[3];
    float posT[2];
    Vec3::copy(tp, p);
    Game::check_coords(x, z, tp);
    posT[0] = x;
    posT[1] = z;
    int ok = this->trackDB->findNearestPositionOnTDB(posT, tp, NULL, tpos, useHeight);
    if(ok >= 0){
        Undo::StateBegin();
        Undo::PushActivityData(currentActivity);
        currentActivity->pickSoundLocation(tpos);
        Undo::StateEnd();
    }
}

void Route::actNewLooseConsist(int x, int z, float* p, bool useHeight){
    if(currentActivity == NULL)
        return;
    float tp[3];
    float tpos[3];
    float posT[2];
    
    Vec3::copy(tp, p);
    Game::check_coords(x, z, tp);
    posT[0] = x;
    posT[1] = z;            
    int ok = this->trackDB->findNearestPositionOnTDB(posT, tp, NULL, tpos, useHeight);
    if(ok >= 0){
        Undo::StateBegin();
        Undo::PushActivityData(currentActivity);
        currentActivity->newLooseConsist(tpos);
        Undo::StateEnd();
    }
}

void Route::actNewFailedSignal(int x, int z, float* p){
    if(currentActivity == NULL)
        return;
    float tp[3];
    float tpos[3];
    float posT[2];
    
    Vec3::copy(tp, p);
    Game::check_coords(x, z, tp);
    posT[0] = x;
    posT[1] = z;            
    
    
}

void Route::actNewNewSpeedZone(int x, int z, float* p, bool useHeight){
    if(currentActivity == NULL)
        return;
    float tp[3];
    float tpos[3];
    float posT[2];
    
    Vec3::copy(tp, p);
    Game::check_coords(x, z, tp);
    posT[0] = x;
    posT[1] = z;            
    int ok = this->trackDB->findNearestPositionOnTDB(posT, tp, NULL, tpos, useHeight);
    if(ok >= 0){
        Undo::StateBegin();
        Undo::PushActivityData(currentActivity);
        currentActivity->newSpeedZone(tpos);
        Undo::StateEnd();
    }
}

Tile * Route::requestTile(int x, int z, bool allowNew){
    Tile *tTile = tile[((x)*10000 + z)];
    if (tTile == NULL){
        // One still loading on the worker finished now (task world
        // tile-streaming), else loaded here.
        tTile = finishLoadingTile(x, z);
        if (tTile == NULL)
            tTile = new Tile(x, z);
        tile[(x)*10000 + z] = tTile;
    }

    if(!allowNew)
        return tTile;

    if (tTile->loaded == -2) {
        if (Game::terrainLib->isLoaded(x, z)) {
            tTile->initNew();
        } else {
            return NULL;
        }
    }
    return tTile;
}

void Route::linkSignal(int x, int z, float* p, WorldObj* obj){
    if(obj == NULL)
        return;
    if(obj->typeObj != WorldObj::worldobj)
        return;
    if(obj->typeID != obj->signal)
        return;
    SignalObj* sobj = (SignalObj*)obj;
    float *tpos = new float[3];
    float* playerT = Vec2::fromValues(x, z);
    int ok = this->trackDB->findNearestPositionOnTDB(playerT, p, NULL, tpos);
    if(ok < 0) return;
    sobj->linkSignal(tpos[0], tpos[1]);
}

float *fromtwovectors(float* out, float* u, float* v){
    //float m = sqrt(2.f + 2.f * Vec3::dot(u, v));
    float w[3];
    /*Vec3::cross((float*)w, u, v);
    Vec3::scale((float*)w, (float*)w, (1.f / m));
    out[0] = 0.5f * m;
    out[1] = w[0];
    out[2] = w[1];
    out[3] = w[2];*/
    float cos_theta = Vec3::dot(u, v);
    float angle = acos(cos_theta);
    Vec3::cross(w, u, v);
    Vec3::normalize(w, w);
    Quat::setAxisAngle(out, w, angle);
    return out;
}

WorldObj* Route::autoPlaceObject(int x, int z, float* p, int mode) {
    if(ref->selected == NULL) return NULL;
    if(ref->selected->type.compare("telepole", Qt::CaseInsensitive) == 0){
        qWarning() << "Telepole requires two-point PLACE placement";
        return NULL;
    }
    Game::check_coords(x, z, p);
    
    autoPlacementLastPlaced = new GroupObj();
    
    TDB * tdb = NULL;
    if(placementAutoTargetType == 0)
        tdb = this->trackDB;
    else if(placementAutoTargetType == 1)
        tdb = this->roadDB;
    else if(placementAutoTargetType == 2)
        tdb = this->trackDB;
    else
        return NULL;
    
    // pozycja wzgledem TDB:
    float* tpos = new float[3];
    float* playerT = Vec2::fromValues(x, z);
    int ok = tdb->findNearestPositionOnTDB(playerT, p, NULL, tpos);
    if(ok < 0) return NULL;
    
    x = playerT[0];
    z = playerT[1];
    int trackNodeIdx = tpos[0];
    int length = tdb->getVectorSectionLength(trackNodeIdx);
    int metry = 0;
    float drawPosition1[7];
    float drawPosition2[7];
    float xyz[3];
    float *quat = Quat::create();
    float *vec1 = Vec3::create();
    vec1[2] = -1.0;
    float *vec2 = Vec3::create();
    float step = placementAutoLength;
    float startPos = 0;
    float endPos = length;
    float rot = 0;
    if(mode == 1){
        startPos = tpos[1];
    }
    if(mode == 2){
        startPos = 0;
        endPos = tpos[1];
        rot = M_PI;
    }    
    float i1, i2;
    for(float i = startPos; i < endPos; i+=step ){
        if(mode == 2){
           i1 = endPos - i;
           i2 = i1-step;
           if(i2 < 0)
                i2 = 0 + 0.1;
        } else {
            i1 = i;
            i2 = i1+step;
            if(i2 > length)
                i2 = length - 0.1;
        }
        if(!tdb->getDrawPositionOnTrNode((float*)drawPosition1, trackNodeIdx, i1))
            return NULL;
        if(!tdb->getDrawPositionOnTrNode((float*)drawPosition2, trackNodeIdx, i2))
            return NULL;
        x = drawPosition1[5];
        z = -drawPosition1[6];
        
        /*x = currentPosition[5];
        z = -currentPosition[6];
        //vec1[0] = currentPosition[0];
        //vec1[1] = currentPosition[1];
        //vec1[2] = -currentPosition[2];
        vec2[0] = currentPosition1[0] - (currentPosition[0]-(currentPosition1[5]-currentPosition[5])*2048);
        vec2[1] = currentPosition1[1] - currentPosition[1];
        vec2[2] = -currentPosition1[2] + (currentPosition[2]-(currentPosition1[6]-currentPosition[6])*2048);
        Vec3::normalize(vec2, vec2);
        //Vec3::normalize(vec1, vec1);
        if(placementAutoTwoPointRot){
            fromtwovectors(quat, vec1, vec2);
            Quat::rotateY(quat, quat, rot);
        }else {
            Quat::fill(quat);
            Quat::rotateY(quat, quat, currentPosition[3]);
            Quat::rotateX(quat, quat, -currentPosition[4]);
        }
        */
        drawPosition2[0] += 2048*(drawPosition2[5]-drawPosition1[5]);
        drawPosition2[2] += 2048*(drawPosition2[6]-drawPosition1[6]);
        float dlugosc = Vec3::distance(drawPosition1, drawPosition2);

        int someval = (((drawPosition2[2]-drawPosition1[2])+0.00001f)/fabs((drawPosition2[2]-drawPosition1[2])+0.00001f));
        float rotY = ((float)someval+1.0)*(M_PI/2)+(float)(atan((drawPosition1[0]-drawPosition2[0])/(drawPosition1[2]-drawPosition2[2]))); 
        float sinv = (drawPosition1[1]-drawPosition2[1])/(dlugosc);
        if(sinv > 1.0f)
            sinv = 1.0f;
        if(sinv < -1.0f)
            sinv = -1.0f;
        float rotX = -(float)asin(sinv); 

        if(placementAutoTwoPointRot){
            Quat::fill(quat);
            Quat::rotateY(quat, quat, -rotY+M_PI);
            Quat::rotateX(quat, quat, rotX);
        }else {
            Quat::fill(quat);
            Quat::rotateY(quat, quat, drawPosition1[3]+rot);
            Quat::rotateX(quat, quat, -drawPosition1[4]);
        }
        
        float offset[3];
        Vec3::copy(offset, placementAutoTranslationOffset);
        float offsetq[4];
        Quat::fill(offsetq);
        Quat::rotateY(offsetq,offsetq,(placementAutoRotationOffset[1]*M_PI)/180);
        Quat::rotateX(offsetq,offsetq,(placementAutoRotationOffset[0]*M_PI)/180);
        
        Vec3::transformQuat(offset, offset, quat);
        Quat::multiply(quat, quat, offsetq);
        
        xyz[0] = drawPosition1[0] + offset[0];
        xyz[1] = drawPosition1[1] + offset[1];
        xyz[2] = -drawPosition1[2] + offset[2];      
        
        autoPlacementLastPlaced->addObject(placeObject(x, z, (float*) xyz, quat, 0, ref->selected));
    }

    return autoPlacementLastPlaced;
}

void Route::fillWorldObjectsByTrackItemIds(QHash<int,QVector<WorldObj*>> &objects, int tdbId){
    foreach (Tile* tTile, tile){
        if (tTile == NULL) continue;
        if (tTile->loaded == 1) {
            tTile->fillWorldObjectsByTrackItemIds(objects, tdbId);
        }
    }
}

void Route::fillWorldObjectsByTrackItemId(QVector<WorldObj*> &objects, int tdbId, int id){
    foreach (Tile* tTile, tile){
        if (tTile == NULL) continue;
        if (tTile->loaded == 1) {
            tTile->fillWorldObjectsByTrackItemId(objects, tdbId, id);
        }
    }
}

void Route::findSimilar(WorldObj* obj, GroupObj* group, float *playerT, int tileRadius){
    if(obj->typeID == WorldObj::groupobject)
        return;
    int mintile = -tileRadius;
    int maxtile = tileRadius;
    
    Tile *tTile;
    for (int i = mintile; i <= maxtile; i++) {
        for (int j = maxtile; j >= mintile; j--) {
            tTile = tile[((int)playerT[0] + i)*10000 + (int)playerT[1] + j];
            if (tTile == NULL)
                continue;
            if (tTile->loaded == 1) {
                tTile->findSimilar(obj, group);
            }
        }
    }
}

void Route::autoPlacementDeleteLast(){
    if(autoPlacementLastPlaced == NULL)
        return;
    for(int i = 0; i < autoPlacementLastPlaced->objects.length(); i++){
        deleteObj(autoPlacementLastPlaced->objects[i]);
    }
    //delete autoPlacementLastPlaced;
    autoPlacementLastPlaced = NULL;
}

void Route::replaceWorldObjPointer(WorldObj* o, WorldObj* n){
    if(o->typeObj != WorldObj::worldobj)
        return;
    if(n->typeObj != WorldObj::worldobj)
        return;
    int x = o->x;
    int z = o->y;
    
    Tile *tTile;
    tTile = tile[((x)*10000 + z)];
    if (tTile == NULL)
        return;
    
    for(int i = 0; i < tTile->jestObiektow; i++){
        if(tTile->obiekty[i] == NULL) continue;
        if(tTile->obiekty[i]->UiD == o->UiD){
            tTile->obiekty[i] = n;
            emit objectSelected((GameObj*)n);
            return;
        }
    }
}

WorldObj* Route::makeFlexTrack(int x, int z, float* p) {
    float qe[4];
    qe[0] = 0;
    qe[1] = 0;
    qe[2] = 0;
    qe[3] = 1;
    this->trackDB->findNearestNode(x, z, p,(float*) &qe);
    float dyntrackData[10];
    bool success = Flex::NewFlexDeprecatedStaged(x, z, p, (float*)qe, (float*)dyntrackData);
    if(!success) return NULL;
    
    Ref::RefItem r;
    r.type = "dyntrack";
    r.value = -1;
    qDebug() << "1";
    qe[0] = 0;
    qe[1] = 0;
    qe[2] = 0;
    qe[3] = 1;
    DynTrackObj* track = (DynTrackObj*)placeObject(x, z, p, (float*)&qe, 0, &r);
    if(track != NULL){
        qDebug() << "2";
        QString sh = "dyntrackdata";
        track->set(sh, (float*)dyntrackData);
    }
    return track;
}

void Route::addToTDB(WorldObj* obj) {
    if(obj == NULL) return;
    if(obj->typeObj != WorldObj::worldobj)
        return;
    int x = obj->x;//post[0];
    int z = obj->y;//post[1];
    float p[3];
    //p[0] = pos[0];
    //p[1] = pos[1];
    //p[2] = pos[2];
    p[0] = obj->position[0];
    p[1] = obj->position[1];
    p[2] = obj->position[2];
    //Game::check_coords(x, z, (float*) &p);
    float q[4];
    //q[0] = obj->tRotation[0]; //track->qDirection[0];
    //q[1] = obj->tRotation[1]; //qDirection[1];
    //q[2] = 0; //track->qDirection[2];
    //q[3] = 1; //track->qDirection[3];
    q[0] = obj->qDirection[0];
    q[1] = obj->qDirection[1];
    q[2] = obj->qDirection[2];
    q[3] = obj->qDirection[3];
    
    if (obj->type == "trackobj") {
        TrackObj* track = (TrackObj*) obj;
        //this->trackDB->placeTrack(x, z, p, q, r, nowy->UiD);
        //float scale = (float) sqrt(track->qDirection[0] * track->qDirection[0] + track->qDirection[1] * track->qDirection[1] + track->qDirection[2] * track->qDirection[2]);
        //float elevation = ((track->qDirection[0] + 0.0000001f) / fabs(scale + 0.0000001f))*(float) -acos(track->qDirection[3])*2;
        //float elevation = -3.14/16.0;
        //q[0] = elevation;
        if(this->tsection->isRoadShape(track->sectionIdx))
            this->roadDB->placeTrack(x, z, (float*) &p, (float*) &q, track->sectionIdx, obj->UiD);
        else
            this->trackDB->placeTrack(x, z, (float*) &p, (float*) &q, track->sectionIdx, obj->UiD, &track->jNodePosn);
        //obj->setPosition(p);
        //obj->setQdirection(q);
        //obj->setMartix();
        //track->setJNodePosN();
    } else if(obj->type == "dyntrack"){
        const bool ownsUndoState = !Undo::IsStateOpen();
        if(ownsUndoState)
            Undo::StateBegin();
        DynTrackObj* dynTrack = (DynTrackObj*) obj;
        TDB *database = dynTrack->isRoad() ? this->roadDB : this->trackDB;
        Undo::PushWorldObjData(obj);
        Undo::PushTrackDB(database, dynTrack->isRoad());
        Undo::PushTSectionData(this->tsection);
        if(dynTrack->sectionIdx == -1){
            database->fillDynTrack(dynTrack);
        }
        database->placeTrack(
                x, z, (float*) &p, (float*) &q,
                dynTrack->sectionIdx, obj->UiD);
        // setPosition() invalidates the complete generated DynTrack mesh.
        // Preserve it when TDB insertion returned the position unchanged;
        // detailed procedural profiles are expensive to regenerate.
        if(p[0] != obj->position[0]
                || p[1] != obj->position[1]
                || p[2] != obj->position[2])
            obj->setPosition(p);
        obj->setQdirection(q);
        obj->setModified();
        obj->setMartix();
        if(ownsUndoState)
            Undo::StateEnd();
    } 
}

void Route::setTDB(TDB* tdb, bool road){
    if(tdb == NULL)
        return;
    if(road){
        delete this->roadDB;
        this->roadDB = tdb;
        Game::roadDB = tdb;
    } else {
        delete this->trackDB;
        this->trackDB = tdb;
        Game::trackDB = tdb;
    }
}

void Route::computeTrackCant(bool rebuildChanged){
    if(trackDB == NULL || trk == NULL)
        return;
    QElapsedTimer timer;
    timer.start();
    trackCant = TrackCant::Route::fromTrk(*trk);
    Game::trackCantForced = trackCant.forced;
    const TrackCant::Tables before = rebuildChanged ? trackDB->cant : TrackCant::Tables();
    TrackCant::computeAll(*trackDB, trackCant);
    if(rebuildChanged)
        trackDB->cant.queueChanged(*trackDB, before);
    trackDB->takeChanges();
    // Tracks task 17 step 8: road objects find their place on their road
    // vector as track objects do (repeats in step with the road database).
    if(roadDB != NULL){
        roadDB->cant.indexOwners(*roadDB);
        roadDB->takeChanges();
    }
    qInfo().noquote() << QString("Track superelevation: %1 curves, %2 standards, %3 ms")
            .arg(trackDB->cant.curves).arg(trackCant.standards.size()).arg(timer.elapsed());
    TrackCant::dumpIfAsked(*trackDB);
}

void Route::refreshTrackCant(){
    if(trackDB == NULL)
        return;
    const TDB::Changes changes = trackDB->takeChanges();
    // Of the items only speed posts that read differently matter: a
    // dragged speed post object reports its items every frame unchanged.
    const bool speedPosts = !changes.all && changes.nodes.empty()
            && TrackCant::postsChanged(*trackDB, changes.items);
    if(changes.all)
        computeTrackCant(true);
    else if(!changes.nodes.empty() || speedPosts)
        TrackCant::update(*trackDB, trackCant, changes.nodes);
    std::set<TrackCant::Tables::Owner> owners;
    owners.swap(trackDB->cant.rebuild);
    // Tracks task 17 step 8: the objects on edited road vectors (their
    // repeats count from their place on the vector), the index again.
    if(roadDB != NULL){
        const TDB::Changes roads = roadDB->takeChanges();
        if(!roads.nodes.empty() || roads.all){
            roadDB->cant.indexOwners(*roadDB);
            for(const auto &entry : roadDB->trackNodes){
                const TRnode *node = entry.second;
                if(node == NULL || node->typ != 1 || (!roads.all && roads.nodes.count(entry.first) == 0))
                    continue;
                for(int i = 0; i < node->iTrv; i++){
                    const TrackVectorSection &s = node->trVectorSection[i];
                    owners.insert({s.worldTileX, s.worldTileZ, s.worldObjectId});
                }
            }
        }
    }
    if(owners.empty())
        return;
    // Found by their UiD (getObj takes the place in a tile's list, which
    // is not it: an edited track's neighbours were never rebuilt), one
    // pass over each tile's objects.
    for(auto first = owners.begin(); first != owners.end();){
        std::set<unsigned int> uids;
        auto next = first;
        for(; next != owners.end() && next->tileX == first->tileX && next->tileZ == first->tileZ; ++next)
            uids.insert(next->uid);
        Tile *owning = tile.value(first->tileX * 10000 - first->tileZ, NULL);
        if(owning != NULL && owning->loaded == 1)
            for(const auto &entry : owning->obiekty)
                if(entry.second != NULL && uids.count(entry.second->UiD) > 0)
                    entry.second->reloadProceduralProfile();
        first = next;
    }
}

void Route::toggleToTDB(WorldObj* obj) {
    if(obj == NULL) return;
    if(obj->typeObj != WorldObj::worldobj)
        return;
    if(obj->typeID == obj->groupobject) {
        GroupObj *gobj = (GroupObj*)obj;
        for(int i = 0; i < gobj->objects.size(); i++ ){
            toggleToTDB(gobj->objects[i]);
        }
        return;
    }
    
    if (obj->type != "trackobj" && obj->type != "dyntrack") {
            return;
    }
    if(roadDB->ifTrackExist(obj->x, obj->y, obj->UiD) || trackDB->ifTrackExist(obj->x, obj->y, obj->UiD)){
        removeTrackFromTDB(obj);
        return;
    }
    addToTDB(obj);
}

void Route::addToTDBIfNotExist(WorldObj* obj) {
    if(obj == NULL) return;
    if(obj->typeObj != WorldObj::worldobj)
        return;
    if(obj->typeID == obj->groupobject) {
        GroupObj *gobj = (GroupObj*)obj;
        for(int i = 0; i < gobj->objects.size(); i++ ){
            addToTDBIfNotExist(gobj->objects[i]);
        }
        return;
    }
    
    if (obj->type != "trackobj" && obj->type != "dyntrack") {
            return;
    }
    if(roadDB->ifTrackExist(obj->x, obj->y, obj->UiD) || trackDB->ifTrackExist(obj->x, obj->y, obj->UiD)){
        return;
    }
    
    const bool ownsUndoState = !Undo::IsStateOpen();
    if(ownsUndoState)
        Undo::StateBegin();
    Undo::PushTrackDB(trackDB, false);
    Undo::PushTrackDB(roadDB, true);
    addToTDB(obj);
    if(ownsUndoState)
        Undo::StateEnd();
}

void Route::newPositionTDB(WorldObj* obj) {
    if(obj->typeObj != WorldObj::worldobj)
        return;
    int x = obj->x;//post[0];
    int z = obj->y;//post[1];
    float p[3]; 
    p[0] = obj->firstPosition[0];
    p[1] = obj->firstPosition[1];
    p[2] = obj->firstPosition[2];
    Game::check_coords(x, z, (float*) &p);

    if (obj->type == "trackobj") {
        float q[4];
        q[0] = 0;
        q[1] = 0;
        q[2] = 0;
        q[3] = 1;
        TrackObj* track = (TrackObj*) obj;
        //this->trackDB->placeTrack(x, z, p, q, r, nowy->UiD);
        if(this->tsection->isRoadShape(track->sectionIdx))
            this->roadDB->findPosition(x, z, (float*) &p, (float*) &q, track->endp, track->sectionIdx);
        else
            this->trackDB->findPosition(x, z, (float*) &p, (float*) &q, track->endp, track->sectionIdx);

        //Vec3::copy(obj->position, p);
        obj->setPosition(p);
        obj->setQdirection(q);
        obj->setMartix();
        obj->setModified();
        moveWorldObjToTile(x, z, obj);
    }
}

void Route::moveWorldObjToTile(int x, int z, WorldObj* obj){
    if(obj == NULL)
        return;
    if(obj->typeObj != WorldObj::worldobj)
        return;
    //qDebug() << "new tile" << obj->x <<" "<< obj->y<<" "<< obj->position[0]<<" "<< -obj->position[2];
    float oldPos[3];
    int xx = x, zz = z;
    Vec3::copy(oldPos, obj->position);
    Game::check_coords(xx, zz, oldPos);
    if(xx == obj->x && zz == obj->y)
        return;
    Vec3::copy(obj->position, oldPos);
    x = xx;
    z = zz;
    
    qDebug() << "obj outside tile border !!!";
    //qDebug() << "new tile" << x <<" "<< z;
    qDebug() << "new tile" << xx <<" "<< zz <<" "<< obj->position[0]<<" "<< -obj->position[2];

    
    Undo::Clear();
    
    Tile *tTile = tile[((obj->x)*10000 + obj->y)];
    tTile->deleteObject(obj);
    
    tTile = requestTile(x, z);
    if(tTile == NULL) return;
    if(tTile->loaded != 1) return;
    
    if (tTile->loaded == 1) {
        obj->firstPosition[0] -= (x-obj->x)*2048;
        obj->firstPosition[2] -= (z-obj->y)*2048;
        obj->placedAtPosition[0] = obj->position[0];
        obj->placedAtPosition[2] = obj->position[2];
        tTile->placeObject(obj);
    }
    qDebug() << "--" << obj->x <<" "<< obj->y<<" "<< obj->position[0]<<" "<< -obj->position[2];
}

void Route::deleteTDBTree(WorldObj* obj){
    Undo::StateBegin();
    Undo::PushTrackDB(this->trackDB, false);
    Undo::PushTrackDB(this->roadDB, true);
    if (obj->type == "trackobj" || obj->type == "dyntrack") {
        this->roadDB->deleteTree(obj->x, obj->y, obj->UiD);
        this->trackDB->deleteTree(obj->x, obj->y, obj->UiD);
    }
    Undo::StateEnd();
}

void Route::deleteTDBVector(WorldObj* obj){
    Undo::StateBegin();
    Undo::PushTrackDB(this->trackDB, false);
    Undo::PushTrackDB(this->roadDB, true);
    
    if (obj->type == "trackobj" || obj->type == "dyntrack") {
        this->roadDB->deleteVectorSection(obj->x, obj->y, obj->UiD);
        this->trackDB->deleteVectorSection(obj->x, obj->y, obj->UiD);
    }
    Undo::StateEnd();
}

void Route::undoPlaceObj(int x, int y, int UiD){
    Tile *tTile;
    tTile = tile[((x)*10000 + y)];
    if (tTile == NULL)
        return;
    
    for(int i = 0; i < tTile->jestObiektow; i++){
        if(tTile->obiekty[i] == NULL) continue;
        if(tTile->obiekty[i]->UiD == UiD){
            tTile->obiekty[i]->loaded = false;
            tTile->obiekty[i]->modified = false;
            // A client's placed object was sent: its removal is too (a
            // cancelled flex piece stayed on the server, task server 02).
            if(Game::serverClient != NULL)
                Game::serverClient->updateWorldObjData(tTile->obiekty[i]);
            tTile->obiekty[i]->UiD = -1;
            emit sendMsg("unselect");
            return;
        }
    }
}

void Route::deleteObj(WorldObj* obj) {
    if(obj == NULL)
        return;
    if(obj->typeObj != WorldObj::worldobj)
        return;
    if(obj->typeID == obj->groupobject) {
        GroupObj *gobj = (GroupObj*)obj;
        for(int i = 0; i < gobj->objects.size(); i++ ){
            deleteObj(gobj->objects[i]);
        }
        return;
    }
    
    Undo::PushWorldObjRemoved(obj);
    
    if (obj->type == "trackobj" || obj->type == "dyntrack") {
        Undo::PushTrackDB(trackDB, false);
        Undo::PushTrackDB(roadDB, true);
        removeTrackFromTDB(obj);
        if(Settings::boolean("core.editing.leaveTrackShapeAfterDelete"))
            return;
    }
    
    obj->loaded = false;
    obj->setModified();
    if (obj->isTrackItem()) {
        Undo::PushTrackDB(trackDB, false);
        Undo::PushTrackDB(roadDB, true);
        obj->deleteTrItems();
    }
    Tile *tTile;
    tTile = tile[((obj->x)*10000 + obj->y)];
    if (tTile != NULL)
        tTile->jestHiddenObj++;
}

void Route::removeTrackFromTDB(WorldObj* obj) {
    if(obj->typeObj != WorldObj::worldobj)
        return;
    bool ok;
    ok = this->roadDB->removeTrackFromTDB(obj->x, obj->y, obj->UiD);
    ok |= this->trackDB->removeTrackFromTDB(obj->x, obj->y, obj->UiD);
    if(ok)
        obj->removedFromTDB();
}

int Route::getTileObjCount(int x, int z) {
    Tile *tTile;
    tTile = tile[((x)*10000 + z)];
    if (tTile == NULL)
        return 0;
    return tTile->jestObiektow;
}

int Route::getTileHiddenObjCount(int x, int z) {
    Tile *tTile;
    tTile = tile[((x)*10000 + z)];
    if (tTile == NULL)
        return 0;
    return tTile->jestHiddenObj;
}

void Route::getUnsavedInfo(QVector<QString> &items){
    if (!Game::writeEnabled) return;
    
    foreach (Tile* tTile, tile){
        if (tTile == NULL) continue;
        if (tTile->loaded == 1 && tTile->isModified()) {
            items.push_back("[W] "+QString::number(tTile->x)+" "+QString::number(-tTile->z));
        }
    }
    Game::terrainLib->getUnsavedInfo(items);
    if(this->trk->isModified())
        items.push_back("[S] Route Settings - TRK File");
    
    ActLib::GetUnsavedInfo(items);
    
    /*foreach(Service *s, service){
        if(s == NULL)
            continue;
        if(s->isModified())
            items.push_back("[S] "+s->name);
    }
    foreach(Path *p, path){
        if(p == NULL)
            continue;
        if(p->isModified())
            items.push_back("[P] "+p->name);
    }*/
    //this->trackDB->save();
    //this->roadDB->save();
}


void Route::save() {
    if (!Game::writeEnabled) return;
    qDebug() << "save";
    foreach (Tile* tTile, tile){
        if (tTile == NULL) continue;
        if (tTile->loaded == 1 && tTile->isModified()) {
            if (tTile->save())
                tTile->setModified(false);
        }
    }
    Game::terrainLib->save();
    this->trackDB->save();
    this->roadDB->save();
    this->trk->save();
    ActLib::SaveAll();
    /*foreach(Service *s, service){
        if(s == NULL)
            continue;
        if(s->isModified())
            s->save();
    }
    foreach(Path *p, path){
        if(p == NULL)
            continue;
        if(p->isModified())
            p->save();
    }*/
}

void Route::createNewPaths() {
    if (!Game::writeEnabled) return;
    Path::CreatePaths(this->trackDB);
}

QMap<QString, Coords*> Route::getMkrList(){
    return this->mkrList;
}

void Route::nextDefaultEnd(){
    this->trackDB->nextDefaultEnd();
    this->roadDB->nextDefaultEnd();
}

void Route::flipObject(WorldObj *obj){
    if(obj == NULL)
        return;
    if(obj->typeObj != WorldObj::worldobj)
        return;
    if(obj->typeID == obj->groupobject){
        GroupObj* group = (GroupObj*)obj;
        TrackObj* anchor = getGroupTrackAnchor(group);
        if(anchor != NULL){
            int oldAnchorX = anchor->x;
            int oldAnchorZ = anchor->y;
            float oldAnchorPosition[3];
            float oldAnchorQ[4];
            Vec3::copy(oldAnchorPosition, anchor->position);
            Quat::copy(oldAnchorQ, anchor->qDirection);
            nextDefaultEnd();
            newPositionTDB(anchor);
            group->applyAnchorTransform(this, anchor, oldAnchorX, oldAnchorZ, oldAnchorPosition, oldAnchorQ);
            return;
        }
    }
    if(obj->typeID == obj->trackobj || obj->typeID == obj->dyntrack ){
        nextDefaultEnd();
        newPositionTDB(obj);
    } else {
        obj->flip();
    }
                
}

void Route::paintHeightMap(Brush* brush, int x, int z, float* p){
    TerrainBrushProfiler::Event profile("brush", TerrainBrushProfiler::enabled()
        ? QString("world=%1,%2 local=%3,%4 size=%5 mode=%6")
          .arg(x).arg(z).arg(p[0]).arg(p[2]).arg(brush->size).arg(brush->hType) : QString());
    Game::ignoreLoadLimits = true;
    QSet<Terrain*> modifiedTiles;
    {
        TerrainBrushProfiler::Scope timing(TerrainBrushProfiler::Paint);
        modifiedTiles = Game::terrainLib->paintHeightMap(brush, x, z, p);
    }
    TerrainBrushProfiler::Scope objectTiming(TerrainBrushProfiler::Objects);
    Tile *ttile;

    QSet<int> tileIds;
    foreach (Terrain *value, modifiedTiles){
        value->getWTileIds(tileIds);
    }
    foreach (int value, tileIds){
        ttile = tile[value];
        if(ttile != NULL){
            ttile->updateTerrainObjects();
        }
    }
}

void Route::reloadTile(int x, int z) {
    // One still loading would land on the reloaded one later: finished,
    // and left as the tile replaced here is.
    finishLoadingTile(x, z);
    tile[x * 10000 + z] = new Tile(x, z);
    return;
}

void Route::ensureWorldTile(int x, int z) {
    if (!Game::writeEnabled)
        return;
    // A client writes nothing into its route folder (task server 01).
    if (Game::serverClient != NULL) {
        Game::serverClient->notice(QString("World tile %1 %2 is not made: a client cannot make tiles yet.").arg(x).arg(-z));
        return;
    }
    if (tile[x * 10000 + z] == NULL)
        requestTile(x, z, false);
    if (tile[x * 10000 + z]->loaded == 1)
        return;
    // World files always use the fixed 2048 m MSTS lattice and carry no
    // terrain-heightmap profile.
    Tile::saveEmpty(x, -z);
    reloadTile(x, z);
}

int Route::newTile(int x, int z, bool forced) {
    if (!Game::writeEnabled) return 0;
    // A client writes nothing into its route folder (task server 01).
    if (Game::serverClient != NULL) {
        Game::serverClient->notice(QString("World tile %1 %2 is not made: a client cannot make tiles yet.").arg(x).arg(-z));
        return 0;
    }
    
    if (tile[x*10000 + z] == NULL)
        requestTile(x, z, false);

    if(!forced)
        if (tile[x*10000 + z]->loaded == 1)
            return 1;
            
    if (!Game::terrainLib->saveEmpty(
            x, -z, Game::defaultTerrainHeightProfile,
            Game::defaultTerrainPatchCount)) {
        qWarning() << "Unable to create terrain for new World tile" << x << z
                   << TerrainGridLayout::profileName(
                              Game::defaultTerrainHeightProfile,
                              Game::defaultTerrainPatchCount);
        return 0;
    }
    Tile::saveEmpty(x, -z);
    Game::terrainLib->reload(x, z);
    reloadTile(x, z);

    if(Game::autoGeoTerrain){
        float pos[3];
        Vec3::set(pos, 0, 0, 0);
        Game::terrainLib->setHeightFromGeo(x, z, (float*)&pos);
    }
    
    return 2;
}

void Route::holdAutoNewTile(int x, int z) {
    autoNewTileHeld = true;
    heldTileX = x;
    heldTileZ = z;
}

void Route::showTrkEditr(Trk * val){
    TrkWindow trkWindow;
    if(val == NULL)
        val = this->trk;
    trkWindow.trk = val;
    // The route's gauge or speed limit may have changed (task tracks 16).
    if(trkWindow.exec() == QDialog::Accepted && val == this->trk)
        computeTrackCant(true);
}
