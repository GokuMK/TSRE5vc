/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef TILE_H
#define	TILE_H

#include <QString>
#include <QStringList>
#include <unordered_map>
#include <vector>
#include <tsre/world/objects/WorldObj.h>
#include <tsre/world/Ref.h>

class RenderQueue;
class QElapsedTimer;

class GroupObj;

class Tile {
public:
    enum class BinaryLoadState {
        Complete,
        Recovered,
        Failed
    };
    struct ViewDbSphere {
        int vDbId;
	float position[3];
	float radius;
        QVector<ViewDbSphere> viewDbSphere;
        void set(TS::TokenId sh, FileBuffer* data);
        void set(QString sh, FileBuffer* data);
        void save(QTextStream* out, const QString offset);
    };
    int vDbIdCount;
    QVector<ViewDbSphere> viewDbSphere;
    int loaded;
    bool inUse;
    
    int x;
    int z;
    //obiekty = new Array();
    int jestObiektow = 0;
    //int jestObiektowWS = 0;
    int jestHiddenObj = 0;
    std::unordered_map<int, WorldObj*> obiekty;
    //std::unordered_map<int, WorldObj*> obiektyWS;
    Tile();
    Tile(int xx, int zz);
    Tile(int xx, int zz, FileBuffer *data);
    Tile(const Tile& orig);
    virtual ~Tile();
    static bool saveEmpty(int x, int z);
    static QString getNameXY(int e);
    void load();
    // A tile's W file, or its WS file (sound): the route's, as load() reads
    // them. Main thread (the route's names).
    static QString filePath(int x, int z, bool sound);
    // Read on a worker (task world tile-streaming): the W and WS files'
    // objects parsed, not made (loaded 0; -2 without a W file or when it
    // did not parse). Any thread: it touches nothing shared.
    static Tile *read(int x, int z, const QString &worldPath, const QString &soundPath);
    // A read tile's objects made on the main thread, in the order load()
    // makes them, until the clock passes deadlineNs (checked every few
    // objects); true once all are (loaded 1; a tile without a W file at
    // once, loaded -2).
    bool adopt(const QElapsedTimer &clock, qint64 deadlineNs);
    // Frees a read tile that was never adopted (its objects not made).
    static void discard(Tile *tile);
    // Whether adopt has made any of its objects yet.
    bool adoptionStarted() const { return adoptStage > 0 || adoptStarted; }
    // Its read (on the worker) and its making (on the main thread, over
    // madeSlices frames), ms.
    qint64 readMs = 0;
    double madeMs = 0.0;
    int madeSlices = 0;
    void loadUtf16Data(FileBuffer *data);
    // Reads binary object state without loading shapes, sounds or GL resources.
    bool loadBinaryData(FileBuffer* data, bool sound = false, QString* error = nullptr);
    BinaryLoadState binaryLoadState(bool sound = false) const;
    void loadInit();
    // A received object in place of the one of its UiD and kind: the one it
    // replaced (kept, not freed), or NULL when it was added.
    WorldObj *replaceWorldObj(WorldObj *nowy);
    // The object of a UiD and kind, or NULL.
    WorldObj *findObject(unsigned int uid, int typeID);
    // A new object's UiD: a client's from its blocks for this tile (task
    // server 02), else the next.
    unsigned int newUiD(bool soundItem);
    // The highest UiD of its objects, or of its sound items.
    int highestUiD(bool soundItem) const { return soundItem ? maxUiDWS : maxUiD; }
    void selectObjectsByXYRange(QVector<GameObj*> &objects, int minx, int maxx, int minz, int maxz);
    void updateTrackSectionInfo(QHash<unsigned int, unsigned int> shapes, QHash<unsigned int, unsigned int> sect);
    void loadWS();
    bool isModified();
    void setModified(bool value);
    // id: the object's place in obiekty (its load order), not its UiD.
    WorldObj* getObj(int id);
    WorldObj* findNearestObj(float *pos);
    void deleteObject(WorldObj* obj);
    WorldObj* placeObject(WorldObj* obj);
    WorldObj* placeObject(float* p, Ref::RefItem* itemData);
    WorldObj* placeObject(float* p, float* q, Ref::RefItem* itemData, float* tpos = NULL);
    void fillWorldObjectsByTrackItemId(QVector<WorldObj*> &objects, int tdbId, int id);
    void fillWorldObjectsByTrackItemIds(QHash<int, QVector<WorldObj*>> &objects, int tdbId);
    void transalteObj(float px, float py, float pz, int uid);
    void initNew();
    void updateTerrainObjects();
    float getNearestSnapablePosition(float *pos, float *quat, int uid = -1);
    void updateSim(float deltaTime);
    void findSimilar(WorldObj* obj, GroupObj* group);
    void checkForErrors();
    void pushRenderItems(RenderQueue &queue, float *  playerT, float* playerW, float* target, float fov, int renderMode);
    //void renderWS(float *  playerT, float* playerW, float* target, float fov, int renderMode);
    bool save();
    void saveToStream(QTextStream &out);
    
private:
    int maxUiD = 0;
    int maxUiDWS = 100000;
    bool modified;
    BinaryLoadState worldBinaryLoadState = BinaryLoadState::Complete;
    BinaryLoadState soundBinaryLoadState = BinaryLoadState::Complete;
    QString* viewDbSphereRaw = NULL;
    // A read tile's sound objects, made after the world's (adopt).
    std::vector<WorldObj*> readSoundObjects;
    // adopt's progress: 0 the objects, 1 their errors, 2 the sounds, 3 done.
    int adoptStage = 0;
    bool adoptStarted = false;
    std::unordered_map<int, WorldObj*>::iterator adoptAt;
    bool adoptAutoFix = false;
    QStringList adoptObjectsToRemove;
    // The W file parsed into obiekty: false without one, or when it did not
    // parse.
    bool readWorld(const QString &path);
    // The WS file's objects parsed, in order: false without one.
    bool readSounds(const QString &path, std::vector<WorldObj*> &objects);
    // Sound objects put in and made, in order.
    void addSounds(std::vector<WorldObj*> &objects);
    // An object made as wczytajObiekty makes each.
    void makeObject(WorldObj *obj);
    // An object's errors as checkForErrors checks each.
    void checkObjectForErrors(WorldObj *obj, bool autoFix, const QStringList &objectsToRemove);
    void wczytajObiekty();
    bool saveWS();
};

#endif	/* TILE_H */

