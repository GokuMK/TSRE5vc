/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef TERRAIN_H
#define	TERRAIN_H
#include <QString>
#include <QImage>
#include <tsre/ogl/GLUU.h>
#include <tsre/world/TFile.h>
#include <tsre/world/TerrainGridLayout.h>
#include <tsre/world/TerrainLod.h>
#include <tsre/world/TerrainAdjacentEdge.h>
#include <tsre/math3d/Vector3f.h>
#include <tsre/ogl/OglObj.h>
#include <tsre/GameObj.h>
#include <tsre/renderer/MeshHandle.h>
#include <array>
#include <memory>


class RenderQueue;
class Brush;
class TerrainInfo;
class FileBuffer;
class QDataStream;
class TerrainMeshBackend;
class TerrainMeshLegacy;
class TerrainMeshPaged;
struct TerrainProceduralState;
class TerrainMaterialMap;
struct TerrainMaterialUndo;
struct UndoSnapshot;

class Terrain : public GameObj {
    Q_OBJECT
public:
    static Brush* DefaultBrush;
    // Gather surface patches in all directions within range, for views
    // beyond the main camera (environment map faces). The renderer culls
    // each view by the patch bounds.
    static bool gatherAllDirections;
    
    // The complete tile: tile file, heights and procedural state.
    int loaded = false;
    // The tile file only (grid layout, patch textures and their placement):
    // enough to draw the tile flat in map mode. completeLoad() reads the
    // rest; loaded keeps meaning the complete tile.
    bool descriptorLoaded = false;
    float **terrainData = NULL;
    bool inUse = true;
    bool showBlob = false;
    float mojex = 0;
    float mojez = 0;
    QString name;
    bool lowTile = false;
    std::array<TerrainAdjacentEdge, 4> adjacentEdges;
    Terrain();
    // complete false reads the descriptor only.
    Terrain(TerrainInfo *ti, bool complete = true);
    Terrain(float x, float y);
    // Reads the heights and procedural state of a descriptor-only tile;
    // true when the tile is complete. A server client's tile asks its server
    // and is complete when the files arrive (TerrainClient).
    virtual bool completeLoad();
    // This tile's files as a local load reads them, from this live tile (a
    // server's, for a client, task server 03): the .t, its patch flags and
    // procedural material map, and unless only the descriptor is asked for,
    // its heights (as floats, exact) and flags. By path under the game root.
    QHash<QString, QByteArray> filesForClient(bool descriptorOnly);
    // Map mode (task editor 04), from the tile file only: a patch's texture
    // (the one the 3D view draws and painting edits, loaded as the 3D view
    // loads it; -1 for none or a hidden patch) and its flat square, as the
    // 3D view places it: four corners of x, z relative to the tile tileX,
    // tileZ (the view's tile convention), u and v, in the order of samples
    // (0, 0), (R, 0), (R, R), (0, R).
    int mapPatchTexture(int patch);
    bool mapPatchCorners(int patch, int tileX, int tileZ, float *corners) const;
    // The tile's map texture while the geo tools show it (showBlob): a
    // TexLib id spanning the tile, -1 when hidden or not loaded yet.
    int mapOverlayTexture();
    // A packet drawing the whole complete tile with the direct GPU material
    // shading, from one square whose texture coordinates span the tile;
    // false when the tile has none.
    bool configureMapProceduralPacket(RenderItem &item);

    Terrain(const Terrain& orig);
    virtual void saveTfileToStream(QDataStream &out);
    virtual void saveRAWfileToStream(QDataStream &out);
    virtual void saveRAWfileToStreamFloat(QDataStream &out);
    virtual void saveFfileToStream(QDataStream &out);
    virtual bool loadTFile(FileBuffer *data);
    virtual bool loadRAWFile(FileBuffer *data);
    virtual bool loadFFile(FileBuffer *data);
    virtual void updateTFile();
    // After a gap (flags) edit: a client sends the flags to its server.
    virtual void updateFFile();
    bool hasFlags() const { return jestF; }
    virtual ~Terrain();
    static bool SaveEmpty(QString name, int samples = 256, int sampleSize = 8,
                          int patches = TerrainGridLayout::SupportedPatchesPerSide,
                          bool low = false, bool overwrite = false);
    static QString getTileName(int x, int y);
    static QString getTileNameExperimental(int x, int y);
    static QString getTileNameExperimental2(int x, int y);
    QString getTileName();
    bool isXYinside(int x, int y);
    int getPatchSize();
    int getSampleSize();
    void getLocalCoords(int x, int z, float &posx, float &posz);
    void getPatchCoords(int &x, int &z, float &posx, float &posz);
    void getCornerCoordsXY(int &x, int &z, int ox, int oz);
    void fillTerrainDataX();
    void fillTerrainDataY();
    void fillTerrainDataXY();
    bool save();
    bool usesProceduralMaterial() const;
    void reloadProceduralBakeMetadata();
    static constexpr float ProceduralDetailScale = 32.0f;
    bool rendersProceduralMaterial() const;
    bool hasProceduralBake() const;
    // Drop derived images, not the editable ID map/palette. Call on tile residency exit.
    void releaseProceduralTextures();
    int proceduralResidentPatchCount() const;
    struct ProceduralWorkStats {
        int active, peakActive, outstanding, uploads, published, discarded;
    };
    static void beginProceduralFrame();
    static ProceduralWorkStats proceduralWorkStats();
    bool hasSavedProceduralMap() const;
    bool setProceduralMaterial(bool enabled, QString &error, quint32 materialUid = 0,
                               bool restoreSavedMap = false);
    std::shared_ptr<UndoSnapshot> captureProceduralUndo();
    void rememberProceduralSource(Brush *brush, int x, int z, float posx, float posz);
    // operation: TerrainMaterialMap::TexturePaint / FillPatch / FloodFill.
    void paintProceduralMaterial(Brush *brush, int x, int z, float posx, float posz,
                                 float radiusMeters, int operation = 0);
    // Ground cover (task terrain ground-cover): the tile's material map,
    // null without a ready map of route materials; a local id's route
    // material UiD (0 none). coverMapRevision() changes with every change of
    // the map (paint, fill, undo, a new map); heights: surfaceRevision().
    const TerrainMaterialMap *coverMaterialMap() const;
    quint32 coverMaterialUid(int localId) const;
    quint64 coverMapRevision() const { return groundCoverRevision; }
    // The map on the QRhi renderer (an R8 RhiTextures handle), 0 before the
    // terrain has made it or with the OpenGL renderer.
    unsigned int coverMapTexture() const;
    // A route material's colour on this tile's ground (gamma, 0 to 1): its
    // texture's average times its detail texture's twice, as the terrain
    // shader multiplies them; false before the tile's material arrays are
    // built (the direct procedural terrain draws them).
    bool coverGroundColor(quint32 materialUid, float *rgb) const;
    // Tools (the ground cover test scene): the whole map of a procedural
    // tile of route materials replaced; uids names the route material of
    // each local id the new map uses (new ones join the tile's table).
    bool replaceProceduralIds(const QByteArray &ids, const QMap<int,quint32> &uids, QString &error);
    void refresh();
    void refreshAll();
    void refreshModified();
    void invalidatePatch(int patchId, unsigned int reasons);
    void invalidateAll(unsigned int reasons);
    void invalidateSamples(int minX, int minZ, int maxX, int maxZ,
                           unsigned int reasons);
    void invalidateSynthesizedSamples(int minX, int minZ,
                                      int maxX, int maxZ,
                                      unsigned int reasons);
    bool isModified();
    void setModified(bool value = true);
    void getLowCornerTileXY(int &X, int &Y);
    int getSampleCount();
    int getPatchResolution() const;
    const TerrainGridLayout& getGridLayout() const;
    // Ground-projected objects consume the topology selected before world rendering.
    quint64 surfaceRevision() const { return surfaceGeneration; }
    TerrainPatchLodState surfacePatchLod(int patch) const;
    bool surfacePatchHidden(int patch) const;
    bool surfaceSampleGap(int sx, int sz) const;
    QVector<quint8> getPatchGapState();
    bool isEditable() const;
    float setHeight(int x, int z, float posx, float posz, float val, bool add = false);
    void setFixedHeight(float val);
    void paintTexture(Brush* brush, int x, int z, float posx, float posz);
    void lockTexture(Brush* brush, int x, int z, float posx, float posz);
    void setTexture(Brush* brush, int x, int z, float posx, float posz);
    void setTexture(Brush* brush, int u);
    void setTexture(QString textureName, int x, int z, float posx, float posz, QString transformation = "");
    void toggleWaterDraw(int x, int z, float posx, float posz, float direction);
    void setWaterLevelGui();
    void setWaterLevel(float nw, float ne, float sw, float se);
    float getAvgVaterLevel();
    void getWaterLevels(float *w);
    float getWaterLevelNW();
    float getWaterLevelNE();
    float getWaterLevelSW();
    float getWaterLevelSE();
    void setWaterLevelNW(float val);
    void setWaterLevelNE(float val);
    void setWaterLevelSW(float val);
    void setWaterLevelSE(float val);
    void setAvgWaterLevel(float val);
    void getAdjacentWaterLevels(float *w);
    void setAdjacentWaterLevels(float *w);
    void toggleDraw(int x, int z, float posx, float posz);
    void setWaterDraw();
    void setDraw();
    void hideWaterDraw();
    void hideDraw();
    void toggleDraw();
    void toggleWaterDraw();
    void setDrawAdjacent();
    void rotatePatchTexture();
    void mirrorXPatchTexture();
    void mirrorYPatchTexture();
    float getPatchScaleTex();
    float getPatchScaleTexX();
    float getPatchScaleTexY();
    QString getPatchRotationName();
    void scalePatchTexCoords(float val);
    void scalePatchTexCoordsX(float val);
    void scalePatchTexCoordsY(float val);
    QString getPatchTexTransformString();
    QString getPatchTexTransformString(int u);
    QString getPatchTexTransformString(int x, int z, float posx, float posz);
    void setPatchTexTransform(QString val);
    void setPatchTexTransform(QString val, int u);
    void removeAllGaps();
    void toggleGaps(int x, int z, float posx, float posz, float direction);
    void setErrorBias(int x, int z, float posx, float posz, float val);
    void setPatchErrorBias(int patchId, float value);
    float getErrorBias();
    void getWTileIds(QSet<int> &ids);
    void setErrorBias(float val);
    void setAllErrorBias(float val);
    void setTileBlob();
    void makeTextureFromMap();
    void removeTextureFromMap();
    void fillHeightMap(float *data);
    int getTexture(int x, int z, float posx, float posz);
    int getSelectedPathId();
    int getSelectedShaderId();
    QString getPatchMainTextureName();
    QString getPatchMainTextureName(int u);
    QString getPatchMainTextureName(int x, int z, float posx, float posz);
    int getPatchFlags(int x, int z, float posx, float posz);
    void setPatchFlags(int x, int z, float posx, float posz, int val);
    bool select(int value);
    bool select(int value, bool oneMore);
    bool unselect();
    void resetPatchTexCoords(int uu = -1);
    void pushContextMenuActions(QMenu *menu);
    void pushRenderItem(RenderQueue &queue, float lodx, float lodz, int tileX, int tileY, float* playerW, float* target, float fov, quint32 selectionId);
    void pushRenderItemWater(RenderQueue &queue, float lodx, float lodz, float tileX, float tileY, float* playerW, float* target, float fov, int layer, quint32 selectionId = 0);
    void refreshWaterShapes();
    void getRotation(float *rot, int x, int z, int posx, int posz);
    float getHeight(int x, int z, float posx, float posz, bool addR);
    // Whether the patch at a place draws water, and its level there (the
    // tile's corner levels, as the water is drawn).
    bool waterAt(int x, int z, float posx, float posz, float &level);
    // The lowest ground in a square of half-width `half` (m) about a place:
    // the height samples within it and its corners.
    float lowestHeight(int x, int z, float posx, float posz, float half);
    
public slots:
    void menuToggleWater();
    void menuToggleDraw();
    void menuPutTexture();
    void menuSelectObjects();
    
protected:
    void configureTerrainSeason();
    int loadTerrainTexture(const QString &filename);
    bool preparePaintTexture(int patch, const QString &filename);
    QHash<QString, QString> terrainTextureSources;
    std::shared_ptr<TerrainProceduralState> procedural;
    QString proceduralVariant = "Base";
    void configureProceduralSeason();
    QString proceduralSourceRoot() const;
    friend struct TerrainMaterialUndo;
    quint64 proceduralUndoEpoch = 0;
    quint64 groundCoverRevision = 0;
    void groundCoverChanged();
    void loadProceduralMaterial(const QString &directory, bool prefetch = true);
    // The procedural material map held, encoded as its file; empty without
    // one (filesForClient).
    QByteArray proceduralMapBytes() const;
    // Synchronous mode is retained for CPU tests/save-time diagnostics only.
    int proceduralTexture(int patch, bool background = false);
    int proceduralFallbackTexture();
    bool reserveProceduralBake(QString &error);
    QString proceduralBakeSignature() const;
    QHash<QByteArray,QImage> proceduralBakeMiniatures() const;
    bool saveProceduralBake();
    void clearStaticTextureRefs();
    QVector3D proceduralTextureRemap(int patch, int generatedTexture) const;
    int proceduralDetailTexture();
    int proceduralSourceTexture(int x, int z, float posx, float posz);
    bool saveProceduralMap(const QString &directory, QString &previousReference);
    void proceduralSaveFailed();
    void proceduralSaveCompleted();
    bool proceduralToolAllowed() const;
    static QString TileDir[2];
    
    unsigned char **fData = NULL;
    bool jestF = false;
    bool modifiedF = false;
    bool isOgl = false;
    bool modified = false;
    bool editable = false;
    QString texturepath;
    QString rootTexturepath;
    Vector3f **vertexData = NULL;
    Vector3f **normalData = NULL;
    bool hidden[TerrainGridLayout::SupportedPatchRecordCount];
    bool uniqueTex[TerrainGridLayout::SupportedPatchRecordCount];
    int texid[TerrainGridLayout::SupportedPatchRecordCount];
    int texid2[TerrainGridLayout::SupportedPatchRecordCount];
    bool texModified[TerrainGridLayout::SupportedPatchRecordCount];
    bool texLocked[TerrainGridLayout::SupportedPatchRecordCount];
    bool selectedPatchs[TerrainGridLayout::SupportedPatchRecordCount];
    // Renderer-owned VNT vertices of the legacy terrain mesh.
    MeshHandle mesh;
    TerrainMeshBackend *meshBackend = NULL;
    quint64 surfaceGeneration = 1;
    QVector<TerrainPatchLodState> renderedSurfaceLod;

    OglObj lines;
    OglObj mlines;
    OglObj slines;
    OglObj ulines;
    OglObj lockedlines;
    OglObj selectedlines;
    
    struct WaterTile {
        OglObj w[TerrainGridLayout::SupportedPatchRecordCount];
    };
    QMap<int, WaterTile*> water;
    //OglObj water[256];
    
    
    OglObj terrainBlob;
    // Gather packets per patch, reused across frames and refilled each frame.
    QVector<RenderItem*> surfacePackets;
    QVector<RenderItem*> proceduralSurfacePackets;
    QVector<RenderItem*> gridPackets;
    QVector<RenderItem*> mapPackets;
    static RenderItem *framePacket(QVector<RenderItem*> &pool, int patchId);
    //QOpenGLBuffer wVBO[256];
    //QOpenGLVertexArrayObject wVAO[256];
    //bool jestW[256];
    int wTexid = -1;
    TFile* tfile = NULL;
    TerrainGridLayout gridLayout;
    int terrainDataRows = 0;
    int fDataRows = 0;
    struct PatchBounds {
        float centerX = 0.0f;
        float averageY = 0.0f;
        float centerZ = 0.0f;
        float sphereRadius = 0.0f;
        float rangeY = 0.0f;
        float horizontalRadius = 0.0f;
        bool valid = false;
    };
    struct FrustumPlane {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float w = 0.0f;
    };
    struct PatchVisibility {
        std::array<FrustumPlane, 6> planes;
        float cameraLocalX = 0.0f;
        float cameraLocalZ = 0.0f;
        float maximumDistance = 0.0f;
        bool valid = false;
    };
    QVector<int> proceduralRequestOrder(const PatchVisibility &visibility) const;
    bool proceduralNearCamera(const PatchVisibility &visibility) const;
    void prepareVisibleProceduralTextures(const PatchVisibility &visibility);
    // Prepares the direct procedural draw of a patch; materials receives the
    // tile's material ids, which all have a layer in the material arrays.
    bool prepareProceduralGpuPatch(int patch, QVector<int> &materials);
    // The tile's material map and arrays on the GPU, without the 3D view's
    // distance check.
    bool prepareProceduralGpuResources(QVector<int> &materials);
    void configureProceduralGpuPacket(RenderItem &item, int patch);
    void synchronizeMaterialLibrary();
    QVector<PatchBounds> patchBounds;
    QVector<quint8> patchBoundsDirty;
    // Inclusive native-sample rectangle pending propagation to inactive sets.
    std::array<int,4> sharedHeightDirty{{0,0,-1,-1}};
    void refreshInactivePatchSets();
    QVector<quint8> patchGapState;
    bool lodProfileWarningShown = false;
    //int selectedPathId = -1;
    
    void saveRAW(QString name);
    void saveRAW(QDataStream &write);
    void saveRAWFloat(QDataStream &write);
    bool readRAW(QString fSfile);
    void readRAW(FileBuffer *data);
    void readRAWFloat(FileBuffer *data);
    bool readF(QString fSfile);
    void readF(FileBuffer *data);
    void saveF(QString name);
    void saveF(QDataStream &write);
    void newF();
    void vertexInit();
    void normalInit();
    void oglInit();
    void initBlob();
    void rotateTex(int idx);
    void mirrorXTex(int idx);
    void mirrorYTex(int idx);
    void scaleTex(int idx, float val);
    void scaleTexX(int idx, float val);
    void scaleTexY(int idx, float val);
    float getScaleTexY(int idx);
    float getScaleTexX(int idx);
    float getScaleTex(int idx);
    void convertTexToDefaultCoords(int idx);
    void paintTextureOnTile(Brush* brush, int y, int u, float x, float z);
    void reloadLines();
    
    virtual void load();
    // The tile file and what follows from it; see descriptorLoaded.
    bool loadDescriptor();
    QString tileDirectory() const;
    bool validateGridLayout(const QString &source);
    bool validatePayload(const FileBuffer *data, std::size_t bytesPerCell,
                         const QString &kind) const;
    void releaseHeightData();
    void releaseFData();
    TerrainMeshBackend *ensureMeshBackend();
    int ensureMapTexture();
    void initializePatchBounds();
    void markPatchBoundsDirty(int patchId);
    void markPatchBoundsDirtyForSamples(int minX, int minZ,
                                        int maxX, int maxZ);
    void invalidateSamplesLocal(int minX, int minZ, int maxX, int maxZ,
                                unsigned int reasons);
    void refreshPatchBounds(bool updateDescriptor);
    PatchBounds calculatePatchBounds(int patchId) const;
    PatchVisibility buildPatchVisibility(const float *modelMatrix,
                                         const float *cameraPosition) const;
    bool isPatchVisible(int patchId,
                        const PatchVisibility &visibility) const;
    // Sphere of the patch for renderer culling, in the packet's space.
    void setPatchCullBounds(RenderItem &item, int patchId) const;
    bool patchContainsGap(int patchId);
    void markPatchGapStateDirty(int patchId);
    void markPatchGapStateDirtyForSamples(int minX, int minZ,
                                          int maxX, int maxZ);
    QVector<TerrainPatchLodState> buildPatchLodState(
            const PatchVisibility &visibility);

    friend class TerrainMeshLegacy;
    friend class TerrainMeshPaged;
};

#endif	/* TERRAIN_H */

