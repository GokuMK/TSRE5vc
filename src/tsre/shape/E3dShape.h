/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef E3DSHAPE_H
#define E3DSHAPE_H

#include <QHash>
#include <QString>
#include <QVector>
#include <deque>
#include <memory>
#include <vector>
#include <tsre/maszyna/MaszynaPaths.h>
#include <tsre/renderer/MeshHandle.h>
#include <tsre/shape/ComplexShape.h>
#include <tsre/shape/ShapeMetadata.h>

class RenderItem;
class RenderQueue;
struct E3dModel;
struct MaszynaMaterial;

// A MaSzyna model as a shape (task maszyna 01): one vertex and index buffer,
// shared with everything using the file; a packet per mesh part and pass, as
// ranges of it. A state holds its pose, what it hides, its level, its
// repaint and its sections' lights; states with the same repaint share their
// packets, which draw every section unlit.
class E3dShape : public ComplexShape {
public:
    E3dShape(QString pathid, QString name, QString texPath);
    ~E3dShape() override;

    const QString& getPathId() const override { return pathid; }
    const QString& getTexPath() const override { return texPath; }

    // Its .sd (x.sd beside x.e3d, task shapes 18), in the model's space: an
    // entry without a ShapeHierarchy sits at its origin.
    int getEsdDetailLevel() const override { return metadata.detail; }
    bool isSnapable() const override { return metadata.snapable; }
    void addSnapablePoints(QVector<float> &out) override;
    const QVector<ShapeDisplays::Display> &displays() const override { return metadata.displays; }
    const QStringList &displayProblems() const override { return metadata.displayProblems; }
    const QVector<ShapeControls::Alias> &controlAliases() const override { return metadata.controlAliases; }
    const QStringList &controlAliasProblems() const override { return metadata.controlAliasProblems; }
    const QVector<ShapeLights::Light> &lights() const override { return metadata.lights; }
    const QStringList &lightProblems() const override { return metadata.lightProblems; }
    void setLightStrength(unsigned int stateId, int light, float strength) override {
        drawnLights.setStrength(*this, stateId, light, strength);
    }
    void pushLights(RenderQueue &queue, unsigned int stateId) override {
        drawnLights.push(queue, *this, stateId, 0, ShapeLights::Drawn::What::Lights);
    }
    const QVector<ShapeEmitters::Emitter> &emitters() const override { return metadata.emitters; }
    const QStringList &emitterProblems() const override { return metadata.emitterProblems; }
    ShapeLod::Extension distanceLevelExtension() const override { return metadata.extension; }
    ShapeLights::Schedule lightSchedule() const override { return metadata.lightSchedule; }
    int rootPart() const override { return -1; }

    bool isLoaded() const override { return loaded == 1; }
    bool hasLoadFailed() const override { return loaded == 2; }
    float getSize() const override;
    const float* getBound() const override;
    bool getBoxPoints(QVector<float> &points) override;

    void load() override;
    void reload() override;
    // Takes ShapeLoadOption::MaszynaLookups.
    bool setLoadOptions(const ShapeLoadOptions &options) override;
    ComplexShape *detachedCopy() const override;
    void loadDetached() override;
    void adopt(ComplexShape &copy) override;

    unsigned int newState() override;
    void releaseState(unsigned int stateId) override;
    void setAnimated(unsigned int stateId, bool animated) override;
    void setCurrentDistanceLevel(unsigned int stateId, int level) override;
    int distanceLevelCount() const override;
    float distanceLevelDistance(int level) const override;
    void enableSubObjByName(unsigned int stateId, const QString& name, bool val) override;
    void enableSubObjByNameQueue(unsigned int stateId, const QString& name, bool val) override;
    void updateSim(float deltaTime, unsigned int stateId = 0) override;
    void setRepaint(unsigned int stateId, const QString &repaint) override;
    // A display's document in place of a texture (task scripting 07): every
    // packet whose texture is `image` (its material's or a repaint slot's,
    // by file name, any case, an extension or none), drawn by the state's
    // copies; its glow map left out (a document is no TexLib texture).
    void setTextureOverride(unsigned int stateId, const QString &image, unsigned int textureObject,
                            ShapeDisplays::Display::Surface surface) override;
    // Its classes are the model's lit sections (E3dModel::sections).
    void setClassLight(unsigned int stateId, const QString &partClass, float level) override;

    int partCount() const override;
    // A model's triangles by submodel (ComplexShape::readTriangleParts):
    // the most detailed level's mesh parts at rest, those hidden at the
    // start (and under them) left out; by their passes: opaque, cut by
    // alpha (by slot), blended. Parsed from the file, not the shared model.
    static bool cpuTriangleParts(const QString &path, std::vector<TrianglePart> &parts);
    QString partName(int part) const override;
    bool partShown(unsigned int stateId, int part) const override;
    int partParent(int part) const override;
    bool partRest(int part, float *out) const override;
    void setPartTransform(unsigned int stateId, int part, const float *local) override;
    void clearPose(unsigned int stateId) override;
    bool partMatrix(unsigned int stateId, int part, float *out) const override;
    bool matrixByName(const QString &name, float *out) const override;
    QStringList imageNames() const override;
    // An image's name as overrides match it: its file name, lower case,
    // without an image extension (a display's Image ( ekran ) and a part's
    // ekran.dds the same).
    static QString imageKey(const QString &name);
    QString partImage(const QString &part, QString *file = nullptr) const override;
    bool texturesBottomUp() const override { return true; }
    bool usedFiles(const QString &repaint, QStringList &found, QStringList &missing) const override;

    void pushRenderItem(RenderQueue &queue) override;
    void pushRenderItem(RenderQueue &queue, quint32 selectionId, unsigned int stateId) override;
    int drawnPrimitiveCount(unsigned int stateId) const override;
    int drawnPrimitiveMaterial(unsigned int stateId, int primitive) const override;
    void pushPrimitiveHighlight(RenderQueue &queue, unsigned int stateId,
                                const QVector<int> &primitives, const float *color) override;

    void invalidateRenderState(bool invalidateMatrixCache = true) override;
    void enablePart(unsigned int uid, unsigned int stateId = 0) override;
    void disablePart(unsigned int uid, unsigned int stateId = 0) override;

    void fillShapeTextureInfo(QHash<int, ShapeTextureInfo*> &list, unsigned int stateId = 0) override;
    void fillShapeHierarchyInfo(ShapeHierarchyInfo* info, unsigned int stateId = 0) override;
    void fillContentHierarchyInfo(QVector<ContentHierarchyInfo*> &list, int parent) override;

private:
    // A material as drawn: what it read, and its TexLib textures once
    // registered (the main thread's).
    struct Material {
        std::shared_ptr<const MaszynaMaterial> source;
        QString name;
        int texture = -1, normal = -1, orm = -1;
        // The map masking its reflection (MaszynaMaterial::mask).
        int mask = -1;
        bool registered = false;
    };

    static constexpr int SlotCount = 4;
    struct Repaint {
        QString name;
        Material slot[SlotCount];
        bool made = false;
    };

    // A level's packets for a repaint: every mesh part and pass in it. Made
    // once, shared by the states drawing them; again once the textures it
    // waited for have told their alpha. The packets of parts without a skin
    // are one set per level (NoSkins), shared by its repaints.
    struct PacketSet {
        QVector<RenderItem *> owned;    // those this set made
        QVector<RenderItem *> all;
        std::vector<int> parts;         // each packet's part
        // Each packet's: in a section, and glowing when the section is lit;
        // glowing of its own (a lamp, a dusk part), whatever lights the shape.
        std::vector<unsigned char> glows, emits;
        // Each packet's texture's file name (lower case, no extension):
        // what a state's texture overrides look for.
        std::vector<QString> images;
        QVector<RenderItem *> atRest;   // those a state hiding nothing draws
        QVector<RenderItem *> atRestLit; // the same while its lamps are on
        QVector<int> waiting;           // textures whose alpha is not known
        quint64 checkedFrame = ~quint64(0);
        unsigned generation = 0;
        unsigned commonGeneration = 0;
        bool built = false;
    };
    static constexpr int NoSkins = -2;

    // A state's copies of the shared packets of the parts its pose moves or
    // its light reaches.
    struct Pool {
        QVector<RenderItem *> items;
        // Each copy drawn with a document last (its texture and material
        // set back from the shared packet when no longer).
        std::vector<unsigned char> overridden;
        unsigned generation = 0;
    };

    struct State {
        bool free = false;
        int level = 0;
        int repaint = -1;
        // Only for a state away from the rest pose: which parts are posed
        // and their local matrices.
        std::vector<unsigned char> posed;
        std::vector<float> locals;      // 16 a part
        std::vector<float> world;       // 16 a part
        std::vector<unsigned char> moved; // the part or a parent is posed
        bool worldStale = false;
        int posedParts = 0;
        // Only for a state changing what is shown: each part's own wish, and
        // with its parents'.
        std::vector<unsigned char> shown, showing;
        // Only for a state lighting a class (a lit section): the lights above
        // 0 by class name (lower case), as set before or after a load, and by
        // the model's sections once matched.
        QHash<QString, float> lights;
        std::vector<float> classLight;
        int litClasses = 0;
        // The shape's light as a whole (the empty class: a MaSzyna cab
        // model's interior light).
        float wholeLight = 0.0f;
        bool lightsStale = false;
        QHash<unsigned, Pool> pools;
        // Its texture overrides (task scripting 07) by image (imageKey).
        struct Override {
            unsigned int texture = 0;
            ShapeDisplays::Display::Surface surface = ShapeDisplays::Display::Surface::Shape;
        };
        QHash<QString, Override> overrides;
    };

    QString pathid, name, texPath;
    // Where its names are looked for (task shapes 18): TSRE's rules in the
    // texture path, or MaSzyna's (ShapeLoadOption::MaszynaLookups) from its
    // vehicle's folder; set when it is read.
    bool maszynaLookups = false;
    MaszynaPaths::Lookup lookup;
    int loaded = 0; // 0 not loaded, 1 loaded, 2 failed
    bool freshRead = false;
    QString failure;

    std::shared_ptr<const E3dModel> model;
    MeshHandle mesh;
    std::vector<float> restWorld;           // 16 a part
    // Each part's own wish at rest, and with its parents': "_on" parts and
    // Light_OnNN hidden, by TSRE's rules only Game::season's *_variant
    // shown. A placed model's lamps (TSRE's rules): Light_OnNN shown and
    // Light_OffNN hidden while the queue's lights are on, a second shared
    // set (task shapes 18); `lamps` when it has any.
    std::vector<unsigned char> restOwn, restShowing, restShowingLit;
    bool lamps = false;
    ShapeMetadata metadata;
    QString metadataError;
    ShapeLights::Drawn drawnLights;
    QVector<Material> materials;            // as model->materialNames
    QVector<Repaint> repaints;
    QHash<QString, int> repaintByName;
    std::deque<State> state;        // stable: packets point at their matrices

    QHash<unsigned, PacketSet> sets;
    unsigned generations = 0;

    bool read();
    void restVisibility();
    void reportMetadata();
    void finishLoad();
    void registerTextures(Material &material);
    void releaseTextures(Material &material);
    void report(const Material &material);
    void makeRepaint(Repaint &repaint);
    // The materials a repaint names, by slot.
    QStringList repaintMaterials(const QString &repaint) const;
    QString repaintKey(const QString &repaint) const;
    void retirePackets();
    void retirePool(Pool &pool);
    void resetState(State &s);

    const Material *materialOf(int partMaterial, int repaint) const;
    PacketSet &packets(int level, int repaint);
    void startSet(PacketSet &set);
    void build(PacketSet &set, int level, int repaint, const PacketSet *common);
    void addPart(PacketSet &set, int part, int repaint);
    // alphaTest: an opaque packet cut at the material's opacity; a blended
    // one keeping only what is below it (the rest the opaque packet draws).
    void addPacket(PacketSet &set, int part, const Material *material, int pass, bool alphaTest);
    bool isCustom(const State &s) const {
        return s.posedParts > 0 || !s.showing.empty() || !s.lights.isEmpty() || !s.overrides.isEmpty();
    }
    int levelOf(const State &s) const;
    static unsigned keyOf(int level, int repaint) { return unsigned(level) | unsigned(repaint + 2) << 8; }

    void updateWorld(State &s) const;
    void matchLights(State &s) const;
    void setShown(State &s, int part, bool on);
};

#endif // E3DSHAPE_H
