/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef WORLDOBJ_H
#define	WORLDOBJ_H

#include <tsre/GameObj.h>
#include <tsre/fileFunctions/TS.h>
#include <QString>
#include <tsre/ogl/GLUU.h>
#include <tsre/fileFunctions/FileBuffer.h>
#include <tsre/ogl/OglObj.h>
#include <tsre/world/Ref.h>
#include <QHash>
#include <vector>

class RenderQueue;

class ComplexShape;
class TrackItemObj;
class ErrorMessage;

class WorldObj : public GameObj {
public:
    static bool positiveQuaternionSerialization();
    enum TypeID {
        none = 0,
        undefined = 1,
        sstatic = 2,
        signal = 3,
        speedpost = 4,
        trackobj = 5,
        gantry = 6,
        collideobject = 7,
        dyntrack = 8,
        forest = 9,
        transfer = 10,
        platform = 11,
        siding = 12,
        carspawner = 13,
        levelcr = 14,
        pickup = 15,
        hazard = 16,
        soundsource = 17,
        soundregion = 18,
        groupobject = 19,
        ruler = 20,
        telepole = 21
    };
    TypeID typeID = this->undefined;
    enum ShadowType {
        ShadowNone = 0,
        ShadowRound = 1,
        ShadowRect = 2,
        ShadowTreeline = 3,
        ShadowDynamic = 4
    };
    
    static WorldObj* createObj(TS::TokenId sh);
    static WorldObj* createObj(QString sh);
    static QString getResPath(Ref::RefItem* sh);
    static int isTrackObj(QString sh);
    static TrackItemObj* pointer3d;
    
    unsigned int UiD = 0;
    QString fileName;
    float position[3];
    float placedAtPosition[3];
    float firstPosition[3];
    float qDirection[4];
    float matrix[16];
    int staticDetailLevel = -1;
    // TSRELightRange: how far (m) the lights of this object reach, for a
    // place that should be lit farther than lights reach by default
    // (LightGrid::DefaultReach); 0 for the default. TSRE only.
    float tsreLightRange = 0.0f;
    // TSRELightSchedule: when its lights are on, over its shape's (task
    // renderer 46): a ShapeLights::Schedule, Default (0) for its shape's.
    // Static objects only (signals, level crossings keep theirs on). TSRE
    // only.
    unsigned char tsreLightSchedule = 0;
    // TSRERepaint: the repaint its shape draws (task shapes 18), as
    // ComplexShape::setRepaint takes it: a MaSzyna model's skin, as
    // MaSzyna's scenery names one; empty for none. Static objects only. TSRE
    // only.
    QString tsreRepaint;
    // TSREWalk: its role in stations' walk areas (task humans 04) over its
    // type's and its shape's: 0 theirs, 1 Floor, 2 Solid, 3 Ground, 4 Ignore.
    // Static objects only. TSRE only.
    unsigned char tsreWalk = 0;
    // TSRECollision: what a walking character collides with (task
    // characters 02) over its shape's: 0 its shape's (Default), 1 Solid
    // (every part, vegetation too), 2 None, 3 Box (its shape's boxes).
    // Static objects only. TSRE only.
    unsigned char tsreCollision = 0;
    unsigned int staticFlags = 0;
    unsigned int vDbId = 4294967295;
    int collideFlags = 0;
    int collideFunction = 0;
    QString type;
    QString resPath;
    int skipLevel;
    int x;
    int y;
    int shape = -1;
    ComplexShape* shapePointer = NULL;
    unsigned int shapeState = 0;
    bool loaded = false;
    // Drawn by its world cell in the views that draw cells (renderer task
    // 55): set by WorldCells while its cell is ready.
    bool cellBaked = false;
    // Drawn by its cell in the main view too, its cell beyond the main
    // view's distance (TSRE_CELL_MAIN): the gather gives out only its
    // lights (CellFarLights), or also its partly transparent blended parts
    // when objects draw them (CellFarBlended); set by WorldCells::frame.
    enum : unsigned char { CellFarNone = 0, CellFarLights = 1, CellFarBlended = 2 };
    unsigned char cellFar = CellFarNone;
    // The shape's size; -1 until known, and for objects without a shape
    // (platforms, sounds, car spawners...), which never set it.
    float size = -1.0f;
    int jestPQ = 0;
    bool modified = false;
    OglObj box;
    OglObj* snapableEndPoint = NULL;
    bool snapable = false;
    float tRotation[2];
    float *endp = NULL;
    int sectionIdx;
    int trLoaded = 0;
        
    WorldObj();
    WorldObj(const WorldObj& o);
    virtual ~WorldObj();
    virtual WorldObj* clone();
    virtual void load(int x, int y);
    virtual void loadInit();
    virtual ErrorMessage* checkForErrors();
    virtual void set(TS::TokenId sh, FileBuffer* data);
    virtual void set(QString sh, FileBuffer* data);
    virtual void set(QString sh, QString val);
    virtual void set(QString sh, float* val);
    virtual void set(QString sh, long long int val);
    virtual void save(QTextStream* out);
    virtual void setPosition(float* p);
    virtual void setPosition(int x, int z, float* p);
    virtual void initPQ(float* p, float* q);
    virtual void initTrItems(float *tpos);
    virtual void setQdirection(float* q);
    virtual void setNewQdirection();
    virtual void setMartix();
    virtual bool allowNew();
    virtual void deleteVBO();
    virtual void removedFromTDB();
    virtual void translate(float px, float py, float pz);
    virtual void rotate(float x, float y, float z);
    virtual void resize(float x, float y, float z);
    virtual bool isTrackItem();
    virtual bool isSoundItem();
    virtual bool containsTrackItem(int tdbId, int id);
    virtual void getTrackItemIds(QVector<int> &ids, int tdbId);
    virtual void addTrackItemIdOffset(unsigned int trackOffset, unsigned int roadOffset);
    virtual bool hasLinePoints();
    virtual void getLinePoints(float *&punkty);
    // The line the map mode draws between the object's track items, as line
    // segments (pairs of x, y, z points) relative to tile tileX, tileZ in
    // the editor's tile convention; none for most objects.
    virtual void getMapLine(std::vector<float> &segments, int tileX, int tileZ);
    virtual Ref::RefItem* getRefInfo();
    // Submits the selection box under the renderer's current transform.
    void pushRenderBox(RenderQueue &queue);
    // Its shape's smoke and steam this frame (task shapes 15), under the
    // renderer's current transform: before the view's culling, a plume
    // behind the camera is there when it turns.
    void giveOutEmitters(RenderQueue &queue, const ComplexShape &shape);
    // Past this distance (beyond an object's size) the gather leaves out
    // what lies behind the camera or outside its view's cone: 150 m, or the
    // environment cube's object distance while the cube is on, whose faces
    // and the cameras' and mirrors' views (renderer task 53) look all round.
    static float gatherDirectionDistance();
    bool ensureBox();
    virtual bool select();
    virtual bool select(int value);
    virtual bool unselect();
    virtual bool isSelected();
    virtual void deleteTrItems();
    virtual float *getPosition();
    virtual float *getQuatRotation();
    virtual int getDefaultDetailLevel();
    virtual int getCustomDetailLevel();
    virtual int getCurrentDetailLevel();
    virtual void setCustomDetailLevel(int val);
    virtual bool customDetailLevelEnabled();
    virtual QString getShapePath();
    virtual bool isAnimated();
    virtual bool isTerrainObj();
    virtual ShadowType getShadowType();
    // Whether gathered geometry of this object goes into shadow maps.
    virtual bool castsShadows();
    virtual float getElevation();
    virtual void setAnimated(bool val);
    virtual void setTerrainObj(bool val);
    virtual void setShadowType(ShadowType val);
    virtual void adjustPositionToTerrain();
    virtual void adjustRotationToTerrain();
    virtual int getCollisionType();
    virtual void setCollisionType(int val);
    virtual int getCollisionFlags();
    virtual void insertSnapablePoints(QVector<float> &points);
    virtual QString getName();
    virtual void snapped(int side);
    virtual void flip(bool flipShape = true);
    virtual void updateSim(float deltaTime);
    virtual bool isSimilar(WorldObj * obj);
    virtual void reload();
    // Invalidates only geometry derived from route TrackProfiles. This is
    // separate from reload(), which may also reload an ordinary MSTS shape.
    virtual void reloadProceduralProfile();
    virtual QString getTemplate();
    virtual void setTemplate(QString name);
    virtual bool isInternalLodControl();
    virtual void setInternalLodControl(bool val);
    virtual void loadingFixes();
    virtual void setModified(bool val = true);
    // Edits so far (setModified(true)): whoever watches objects for
    // edits looks again only when it moved (world cells, renderer task 55).
    static quint64 modifications;
    // Changed less than a second ago (now from clock()): being edited.
    bool recentlyChanged(qint64 now) const { return changedAt >= 0 && now - changedAt < 1000; }
    // Animated (RenderQueue::setAnimated): the Animate flag (MSTS and glTF
    // shapes animate only with it), car spawners, level crossings, signals.
    // Drawn into the shadow maps every frame instead of their cache (task
    // renderer 37) and no roofs in the sky enclosure maps; objects being
    // edited (recentlyChanged) only the former.
    bool animates();
    // When the object was last marked modified (clock(), -1 never).
    qint64 changedAt = -1;
    // Its hash in the cached maps' signatures (Tile) and the change it is
    // for: computed again only after an edit.
    quint64 signatureHash = 0;
    qint64 signatureFor = -2;
    // Milliseconds since the program started.
    static qint64 clock();
    virtual void randomTransform(Ref::RandomTransformation * transformation);
    virtual int updateTrackSectionInfo(QHash<unsigned int, unsigned int> shapes, QHash<unsigned int, unsigned int> sections);
    virtual void pushRenderItems(RenderQueue &queue, float lod, float posx, float posz, float* playerW, float* target, float fov, quint32 selectionId);
    // Its shape's lights and their discs alone, its shape drawn by its
    // world cell in the main view (cellFar; renderer task 55). Under the
    // tile's transform, as pushRenderItems.
    virtual void pushCellLights(RenderQueue &queue, float lod, float posx, float posz, float* playerW) {
        (void)queue; (void)lod; (void)posx; (void)posz; (void)playerW;
    }
protected:
    virtual void loadSnapablePoints();
    virtual bool getSimpleBorder(float* border);
    virtual bool getBoxPoints(QVector<float> &points);
    float* matrix3x3 = NULL;
    QString templateName = "DEFAULT";
    bool internalLodControl = false;
};

#endif	/* WORLDOBJ_H */

