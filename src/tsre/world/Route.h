/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef ROUTE_H
#define	ROUTE_H
#include <functional>
#include <QMap>
#include <QString>
#include <QHash>
#include <tsre/ogl/GLUU.h>
#include <tsre/tdb/TDB.h>
#include <tsre/world/objects/WorldObj.h>
#include <tsre/world/Ref.h>

class RenderQueue;

class Tile;
class WorldTileLoader;
class Brush;
class Coords;
class Trk;
class SoundList;
class RouteEditorGLWidget;
class Activity;
class Consist;
class ActivityObject;
class Service;
class Traffic;
class Path;
class TRitem;
class Environment;
class GroupObj;
class Skydome;
class FileBuffer;

class Route : public QObject {
    Q_OBJECT
public:
    QHash<int, Tile*> tile;
    // A client asking the server again for what it has loaded (task server
    // 02): the answers replace the data, they are not a load's steps.
    bool refreshingFromServer = false;
    QVector<int> activityId;
    // The route's Open Rails timetable sets (task simulation 08), by their
    // id in ActLib::TimetableSets.
    QVector<int> timetableSetId;
    //QVector<Service*> service;
    //QVector<Traffic*> traffic;
    QVector<Path*> path;
    bool loaded = false;
    TSectionDAT *tsection = NULL; 
    SoundList *soundList = NULL;
    Ref *ref = NULL;
    Environment *env = NULL;
    Skydome *skydome = NULL;
    bool placementStickToTarget = false;
    float placementAutoLength = 50;
    bool placementAutoTwoPointRot = true;
    bool snapableOnlyRotation = false;
    int placementAutoTargetType = 0;
    float placementAutoTranslationOffset[3];
    float placementAutoRotationOffset[3];
    TerrainLib* terrainLib = NULL;
    Trk * trk = NULL;
    Route();
    virtual void load();
    virtual void load(QString name);
    Route(const Route& orig);
    virtual ~Route();
    void loadAddons();
    // The route's lists both loads read alike (a server client's from its
    // server's files, task server 03): the sound sources and regions, the
    // forests, the car spawners.
    void loadRouteLists();
    void loadTdbData(FileBuffer *data, QString type);
    void loadTSectionData(FileBuffer *data);
    void loadQuadTreeDetailed(FileBuffer *data);
    void loadQuadTreeDistant(FileBuffer *data);
    void loadTrkData(FileBuffer *data);
    void updateTileData(FileBuffer *data);
    // What an object record named: its tile, UiD and kind (typeID -1: no
    // object in it).
    struct ObjectRecord {
        int x = 0;
        int z = 0;
        unsigned int uid = 0;
        int typeID = -1;
        bool sound = false;
    };
    // A record that adds an object (none of its UiD and kind on its tile) is
    // checked with it first: why it is refused, or empty (the server's: a
    // UiD of its sender's blocks, task server 02).
    using NewObjectCheck = std::function<QString(const ObjectRecord &record)>;
    WorldObj* updateWorldObjData(FileBuffer *data, QString *refusal = NULL, ObjectRecord *record = NULL,
                                 const NewObjectCheck &newObject = NewObjectCheck());
    void mergeRoute(QString route2Name, float offsetX, float offsetY, float offsetZ);
    // id: the object's place in its tile's list (Tile::getObj), not its UiD.
    WorldObj* getObj(int x, int z, int id);
    WorldObj* findNearestObj(int x, int z, float *pos);
    virtual Tile * requestTile(int x, int z, bool allowNew = true);
    // World tiles read on a worker and made over frames (task world
    // tile-streaming; TSRE_TILE_WORKER=0: read and made where first needed,
    // as before). Main thread.
    // The gather's tile: one in `tile`, else NULL while it is read and made
    // (asked for here); atOnce reads and makes it now (a jump, the selection
    // pass), as requestTile does.
    virtual Tile *gatherTile(int x, int z, bool atOnce);
    // Asks for the tiles of the render radius and one beyond, nearest first,
    // and makes read ones for at most the frame's budget (TSRE_TILE_MAKE_MS,
    // 2 ms). atOnce: those in the render radius now.
    void advanceTileLoading(float *playerT, bool atOnce);
    // Tiles asked for and not yet in `tile`.
    int tilesLoading() const;
    // No more reading (the route is left): drops what waits, waits for the
    // worker.
    void stopTileLoading();
    void activitySelected(Activity* selected);
    virtual void save();
    //void saveTrk();
    void createNewPaths();
    bool checkTrackSectionDatabase();
    void checkRouteDatabase();
    void loadMkrList();
    bool reloadCountryPlaces(const QString &countryCode,
                             QString *error = nullptr);
    void createMkrPlaces();
    void loadActivities();
    void loadTimetableSets();
    void loadServices();
    void loadTraffic();
    void loadPaths();
    void preloadWFiles(bool gui = false);
    void preloadWFilesInit();
    int newTile(int x, int z, bool forced = false);
    // Map mode (task editor 04): the tile the 3D camera arrives on from the
    // map is not created by Game::autoNewTiles until the camera has left
    // it; switching modes must not write tiles to disk.
    void holdAutoNewTile(int x, int z);
    void ensureWorldTile(int x, int z);
    void reloadTile(int x, int z);
    void deleteObj(WorldObj* obj);
    void undoPlaceObj(int x, int y, int UiD);
    void removeTrackFromTDB(WorldObj* obj);
    void fillWorldObjectsByTrackItemId(QVector<WorldObj*> &objects, int tdbId, int id);
    void fillWorldObjectsByTrackItemIds(QHash<int, QVector<WorldObj*>> &objects, int tdbId);
    void findSimilar(WorldObj* obj, GroupObj* group, float *playerT, int tileRadius = 0);
    void nextDefaultEnd();
    void flipObject(WorldObj *obj);
    void setTerrainTextureToObj(int x, int y, float *pos, Brush* brush, WorldObj* obj = NULL);
    void setTerrainTextureToTrack(int x, int y, float *pos, Brush* brush, int mode = 0);
    void setTerrainToTrackObj(WorldObj* obj, Brush* brush);
    int getTileObjCount(int x, int z);
    int getTileHiddenObjCount(int x, int z);
    int getStartTileX();
    int getStartTileZ();
    float getStartpX();
    float getStartpZ();
    // The route's start (TRK RouteStart) in degrees; false without a
    // projection.
    bool getStartLatitudeLongitude(double &latitude, double &longitude);
    Trk *getTrk();
    TRitem *getTrackItem(int TID, int UID);
    void deleteTrackItem(TRitem *item);
    QMap<QString, Coords*> getMkrList();
    // The marker set chosen in the Navi window (drawn by both views), or null.
    Coords *currentMkr() const { return mkr; }
    void dragWorldObject(WorldObj* obj, int x, int z, float* pos);
    float* getPointerPosition(float *out, int &x, int &z, float *pos);
    void setMkrFile(QString name);
    virtual void getUnsavedInfo(QVector<QString> &items);
    void showTrkEditr(Trk * val = NULL);
    void paintHeightMap(Brush* brush, int x, int z, float* p);
    WorldObj* makeFlexTrack(int x, int z, float* pos);
    WorldObj* placeObject(int x, int z, float* p);
    WorldObj* placeObject(int x, int z, float* p, float* q, float elev = 0);
    WorldObj* placeObject(int x, int z, float* p, float* q, float elev, Ref::RefItem* r);
    WorldObj* autoPlaceObject(int x, int z, float* p, int mode);
    void replaceWorldObjPointer(WorldObj* o, WorldObj* n);
    void autoPlacementDeleteLast();
    void moveWorldObjToTile(int x, int z, WorldObj* obj);
    void deleteTDBTree(WorldObj* obj);
    void deleteTDBVector(WorldObj* obj);
    void toggleToTDB(WorldObj* obj);
    void addToTDBIfNotExist(WorldObj* obj);
    // Task tracks 16: the track database's superelevation, computed again
    // from it and the .trk as Open Rails does (TSRE_CANT_DUMP writes it).
    // rebuildChanged: the loaded objects whose superelevation changed are
    // rebuilt (refreshTrackCant).
    void computeTrackCant(bool rebuildChanged = false);
    // Each frame: the superelevation of what the edits changed computed
    // again, the objects whose superelevation changed rebuilt (with the
    // view's GL context current).
    void refreshTrackCant();
    TrackCant::Route trackCant;
    void addToTDB(WorldObj* obj);
    void newPositionTDB(WorldObj* obj);
    void linkSignal(int x, int z, float* p, WorldObj* obj);
    void actPickNewEventLocation(int x, int z, float* p, bool useHeight = true);
    void actPickSoundLocation(int x, int z, float* p, bool useHeight = true);
    // useHeight false: the pointer has no height (map mode).
    void actNewLooseConsist(int x, int z, float* p, bool useHeight = true);
    void actNewFailedSignal(int x, int z, float* p);
    void actNewNewSpeedZone(int x, int z, float* p, bool useHeight = true);
    void transalteObj(int x, int z, float px, float py, float pz, int uid);
    void setTDB(TDB* tdb, bool road);
    void updateSim(float *playerT, float deltaTime);
    ActivityObject* getActivityObject(int id);
    Consist* getActivityConsist(int id);
    Activity* getCurrentActivity();
    float getDistantTerrainYOffset();
    void setAsCurrentGameRoute();
    void selectObjectsByXYRange(int mojex, int mojez, int minx, int maxx, int minz, int maxz);
    void pushRenderItems(RenderQueue &queue, float* playerT, float* playerW, float* target, float playerRot, float fov, int renderMode);
    void pushRenderOverlays(RenderQueue &queue, float* playerT, float* playerW, float playerRot, int renderMode);

signals:
    void objectSelected(GameObj* obj);
    void objectSelected(QVector<GameObj*> obj);
    void sendMsg(QString val);

protected:
    // Whether its tiles are read from its own files (the worker may read
    // them); a client's come from the server.
    virtual bool readsOwnTiles() const { return true; }
    QString trkName;
    QString trkFileName;
    QString routeDir;
    QString routeName;
    
    void loadTrk();
    TDB *trackDB = NULL;
    TDB *roadDB = NULL; 
    QMap<QString, Coords*> mkrList;
    Coords * mkr = NULL;
    GroupObj *autoPlacementLastPlaced = NULL;
    Activity* currentActivity = NULL;
    bool autoNewTileHeld = false;
    int heldTileX = 0;
    int heldTileZ = 0;
    int loadingProgress = 0;
    WorldTileLoader *tileLoader = NULL;
    // Read tiles whose objects are being made, the first first.
    QList<Tile*> tilesMaking;
    // A tile still loading finished now (read here or waited for, made),
    // not put in `tile`; NULL when it is not loading.
    Tile *finishLoadingTile(int x, int z);
    // Every tile still loading finished now and put in `tile` (bulk edits).
    void finishAllTileLoading();
    // A made tile put in `tile`, logged.
    void tileMade(Tile *made);
};

#endif	/* ROUTE_H */

