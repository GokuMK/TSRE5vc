/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef COMPLEXSHAPE_H
#define	COMPLEXSHAPE_H

#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QString>
#include <QVariantMap>
#include <QVector>
#include <vector>
#include <tsre/shape/ShapeControls.h>
#include <tsre/shape/ShapeDisplays.h>
#include <tsre/shape/ShapeEmitters.h>
#include <tsre/shape/ShapeLights.h>
#include <tsre/shape/ShapeLod.h>

class RenderQueue;
namespace ShapeAnimation {
struct Channel;
}

class ContentHierarchyInfo;
class ShapeHierarchyInfo;
class ShapeTextureInfo;

using ShapeLoadOptions = QVariantMap;

namespace ShapeLoadOption {
inline constexpr const char FirstLodOnly[] = "firstLodOnly";
inline constexpr const char Compact[] = "compact";
// Every surface drawn and shadowed from both sides: a 3D cab's shell, its
// walls and ceiling facing in, still keeps the sun out.
inline constexpr const char DoubleSided[] = "doubleSided";
// A MaSzyna model finds its files by MaSzyna's lookups (lower case, its
// vehicle's folder, then the shared folders): a .mmd vehicle's models only.
// Without it a model follows TSRE's rules, as every route shape does (task
// shapes 18).
inline constexpr const char MaszynaLookups[] = "maszynaLookups";
// A skinned glTF shape keeps one level's triangles and its images' places
// after loading, for a crowd to bake its impostor (task humans 03): humans
// loaded for crowds only.
inline constexpr const char SkinnedTriangles[] = "skinnedTriangles";
}

class ComplexShape {
public:
    virtual ~ComplexShape() = default;

    virtual const QString& getPathId() const = 0;
    virtual const QString& getTexPath() const;
    virtual QString getShapePreviewPath() const;
    virtual int getEsdDetailLevel() const;

    virtual bool isLoaded() const = 0;
    virtual bool hasLoadFailed() const { return false; }
    virtual float getSize() const = 0;
    virtual const float* getBound() const = 0;
    virtual bool getBoxPoints(QVector<float> &points) = 0;

    virtual void load() = 0;
    // Its files read again (the .sd too), its author messages told again
    // (forgetReports).
    virtual void reload() = 0;
    // Load options are applied before load(). Backends consume the keys they
    // support and ignore the rest. False means loading has already started.
    virtual bool setLoadOptions(const ShapeLoadOptions &options);

    // Loading on a worker thread (ShapeLoader). detachedCopy() gives a new,
    // unloaded shape of the same file and options, or nullptr when the shape
    // loads only on the main thread. loadDetached() runs on a worker for such
    // a copy: it does what load() does except registering textures, which
    // the main thread owns. adopt() runs on the main thread and takes a
    // loaded copy's data, unless this shape has been loaded meanwhile.
    virtual ComplexShape *detachedCopy() const { return nullptr; }
    virtual void loadDetached() {}
    virtual void adopt(ComplexShape &copy) { (void)copy; }

    virtual unsigned int newState() = 0;
    virtual void setAnimated(unsigned int stateId, bool animated) = 0;
    virtual void setEnabledSubObjs(unsigned int stateId, unsigned int enabledSubObjs);
    virtual void setCurrentDistanceLevel(unsigned int stateId, int level);
    // Its distance levels (see ShapeLod): how many (0 without any), the
    // distance (metres, MSTS dlevel_selection) each is drawn to, or instead
    // the least screen coverage (glTF MSFT_screencoverage, above 0) each is
    // drawn at; the most detailed first.
    virtual int distanceLevelCount() const;
    virtual float distanceLevelDistance(int level) const;
    virtual float distanceLevelCoverage(int level) const;
    // How far its last level is drawn on (task shapes 16): the .sd's
    // ESD_TSREDistanceLevelExtension, a glTF scene's extras.TSRE_distanceLevelExtension.
    virtual ShapeLod::Extension distanceLevelExtension() const { return ShapeLod::Extension::Default; }
    // When its lights are on (task renderer 46): the .sd's
    // ESD_TSRELightSchedule, a glTF scene's extras.TSRE_lightSchedule.
    virtual ShapeLights::Schedule lightSchedule() const { return ShapeLights::Schedule::Default; }
    // The direction from the object to the camera in the shape's space (unit),
    // set each frame (ShapeLod): impostors pick their view by it.
    virtual void setCameraDirection(unsigned int stateId, const float direction[3]) {
        (void)stateId;
        (void)direction;
    }
    // Shadows of a coarser level (task renderer 37): the coarsest level fit
    // to stand in for the view's in the shadow maps, -1 for none (the shadows
    // are the view's level). Not an impostor, which faces the camera, nor a
    // cruciform fallback.
    virtual int shadowFloorLevel() const { return -1; }
    // The level a shape's shadow is drawn with where it stands for itself
    // (the lamps' tiles over a moving train, task renderer 46 A), -1 for
    // none: for now its shadow floor level, else its coarsest (its only one
    // for most rolling stock); a level made for it at load may take its
    // place (task 17), the renderers staying as they are.
    virtual int shadowLevel() const {
        const int floor = shadowFloorLevel();
        return floor >= 0 ? floor : distanceLevelCount() - 1;
    }
    // The level cast into the shadow maps, set each frame (ShapeLod; the
    // crowd for people, whose shapes have no floor); -1 casts the view's.
    virtual void setShadowDistanceLevel(unsigned int stateId, int level) {
        (void)stateId;
        (void)level;
    }
    virtual void enableSubObjByName(unsigned int stateId, const QString& name, bool val);
    virtual void enableSubObjByNameQueue(unsigned int stateId, const QString& name, bool val);
    virtual void updateSim(float deltaTime, unsigned int stateId = 0) = 0;

    // Its parts (task shapes 12): its matrices, as it names them, in the
    // most detailed level's hierarchy (-1: at the root), each one's rest
    // transform relative to its parent (4x4, column major) and the last
    // frame of its keys (-1 without keys); the animation's frame count and
    // rate (frames a second), 0 without one. Empty until loaded.
    virtual int partCount() const { return 0; }
    // The part an .sd entry without a ShapeHierarchy hangs on: the first
    // matrix, the root an MSTS shape's vertices are drawn through (it mirrors
    // x); -1 for the shape's own space, a MaSzyna model's (its first record
    // is only a part, task shapes 18).
    virtual int rootPart() const { return partCount() > 0 ? 0 : -1; }
    virtual QString partName(int part) const;
    virtual int partParent(int part) const;
    virtual bool partRest(int part, float *out) const;
    virtual float partLastFrame(int part) const;
    // The part's keys in the shape's first animation (null without any):
    // analog clocks pick their keys by index (task shapes 22).
    virtual const ShapeAnimation::Channel *partChannel(int part) const {
        (void)part;
        return nullptr;
    }
    // The part's transform relative to its parent at a frame of its keys
    // (its rest transform without keys).
    virtual bool partAtFrame(int part, float frame, float *out) const;
    virtual float animationFrames() const { return 0.0f; }
    virtual float animationRate() const { return 0.0f; }
    // A state's pose (rolling stock: wheels, bogies, doors): a part at a
    // frame of its keys (ShapeAnimation), or at a transform of its own,
    // relative to its parent (null: back to its keys or rest). The other
    // parts stay at rest, or loop with the state's animation (setAnimated).
    virtual void setPartFrame(unsigned int stateId, int part, float frame);
    virtual void setPartTransform(unsigned int stateId, int part, const float *local);
    virtual void clearPose(unsigned int stateId);
    // A part as the state poses it, with its parents, in the most detailed
    // level: the space the shape's vertices are drawn in. False when the
    // shape is not loaded or has no such part.
    virtual bool partMatrix(unsigned int stateId, int part, float *out) const;
    // Whether a part shows in a state: false when it or a parent is hidden
    // (enableSubObjByName: a cab's view hiding the low-poly interior's cab);
    // its .sd lights go dark with it (task renderer 46 C). True by default.
    virtual bool partShown(unsigned int stateId, int part) const {
        (void)stateId;
        (void)part;
        return true;
    }
    // A state no longer used (a car gone): newState() may give it again.
    virtual void releaseState(unsigned int stateId);

    // Clips (task humans 02): a glTF shape's skeletal and node animations,
    // played per state. A play: a clip at a time (seconds, the caller wraps
    // or clamps it), blended with the others by weight. No plays: the rest
    // pose.
    struct ClipPlay {
        int clip = -1;
        float time = 0.0f;
        float weight = 1.0f;
    };
    virtual int clipCount() const { return 0; }
    virtual QString clipName(int clip) const { (void)clip; return QString(); }
    virtual float clipDuration(int clip) const { (void)clip; return 0.0f; }
    virtual void setClips(unsigned int stateId, const ClipPlay *plays, int count) {
        (void)stateId; (void)plays; (void)count;
    }
    // A state's texture overrides (task scripting 02; generic): one of the
    // shape's images (as its `images` name it, without a folder, any case)
    // drawn with a renderer's texture object instead
    // (RenderItem::Material::textureObject); 0 draws its own again. Every
    // part with that image shows it, without its night texture; its
    // material as the shape has it, or `surface`'s preset
    // (ShapeDisplays::applySurface). Kept until changed or the state is
    // released.
    virtual void setTextureOverride(unsigned int stateId, const QString &image, unsigned int textureObject,
                                    ShapeDisplays::Display::Surface surface);
    // A state's repaint (task maszyna 01; generic): the textures its shape
    // can swap drawn from the set named (E3dShape: a skin name or a|b|c);
    // empty draws the shape's own. Kept until changed or the state is
    // released.
    virtual void setRepaint(unsigned int stateId, const QString &repaint);
    // A state's light in a class of its shape's parts (task maszyna 01; the
    // name task maszyna 04): a group of parts lit as one, which a shape
    // provider defines as its format has them (E3dShape: MaSzyna's lit
    // sections, cab0 to cab2, przedzial01...; any case). The empty class is
    // the whole shape (E3dShape: all but its parts glowing of their own; a
    // MaSzyna cab model lit by its cab light). 0, the start, leaves the
    // class unlit; up to 1 its glow. Kept until changed or the state is
    // released; shapes without classes ignore it.
    virtual void setClassLight(unsigned int stateId, const QString &partClass, float level);
    // The files it draws from for a repaint, beyond its own file (materials,
    // every texture of every level), those found and those not; false when
    // it does not say, and imageNames tells.
    virtual bool usedFiles(const QString &repaint, QStringList &found, QStringList &missing) const;
    // Its displays (task scripting 02): its .sd's ESD_TSREDisplay blocks,
    // read with the .sd as it loads; none until loaded. The blocks left
    // out, why (ShapeDisplays::leftOut), for the messages.
    virtual const QVector<ShapeDisplays::Display> &displays() const;
    virtual const QStringList &displayProblems() const;
    // Its .sd's ESD_TSREControlAlias lines (task scripting 07: a cab's names
    // for its controls), read with its other .sd blocks; the lines left out.
    virtual const QVector<ShapeControls::Alias> &controlAliases() const;
    virtual const QStringList &controlAliasProblems() const;
    // Its lights (task shapes 14): its .sd's ESD_TSRELight blocks (S
    // shapes; drawn with its packets) or its punctual lights (glTF, in the
    // shape's space); none until loaded. The .sd's problems (blocks left
    // out, values taken in their place), for the messages.
    virtual const QVector<ShapeLights::Light> &lights() const;
    virtual const QStringList &lightProblems() const;
    // A light's strength in a state (task shapes 14): 0 off to 1 its full
    // light, from what switches it (an ENG light bound to it); below 0 its
    // own (On). Kept until changed or the state is released.
    virtual void setLightStrength(unsigned int stateId, int light, float strength);
    // Its lights alone, without its parts: a car's, seen from its cab.
    virtual void pushLights(RenderQueue &queue, unsigned int stateId);
    // Its lights and their discs, without its parts: an object whose world
    // cell draws its shape (renderer task 55). Its lights alone where the
    // shape has no discs.
    virtual void pushLightsAndDiscs(RenderQueue &queue, unsigned int stateId) { pushLights(queue, stateId); }
    // Its emitters (task shapes 15): its .sd's ESD_TSREEmitter blocks (S
    // shapes); none until loaded. The .sd's problems, for the messages.
    virtual const QVector<ShapeEmitters::Emitter> &emitters() const;
    virtual const QStringList &emitterProblems() const;
    // Its images' file names, as its `images` list has them (without a
    // folder); empty when not known (a display's Image checked).
    virtual QStringList imageNames() const;
    // Its textures' first rows their bottom (v up: an .e3d model's): a
    // display's texture replacing one is drawn so (task scripting 07).
    virtual bool texturesBottomUp() const { return false; }
    // The image a named part is drawn with (as imageNames has it) and its
    // file (task scripting 07: a MaSzyna screen's target); empty for none or
    // a shape that does not say. A texture whose file was not found: its
    // written name, the file empty.
    virtual QString partImage(const QString &part, QString *file = nullptr) const {
        Q_UNUSED(part);
        Q_UNUSED(file);
        return QString();
    }

    virtual void pushRenderItem(RenderQueue &queue) = 0;
    // A ShapePart selection id (task shapes 13) picks a primitive: each is
    // submitted with its number (SelectionIdCodec::forShapePart).
    virtual void pushRenderItem(RenderQueue &queue, quint32 selectionId, unsigned int stateId) = 0;
    // The primitives of the state's drawn distance level, numbered over its
    // sub-objects and their primitives in order, disabled sub-objects
    // included (as picked; not the animation's parts above): how many, and
    // the material each draws with (MSTS: its primitive state), -1 unknown.
    virtual int drawnPrimitiveCount(unsigned int stateId) const;
    virtual int drawnPrimitiveMaterial(unsigned int stateId, int primitive) const;
    // Submits these primitives of the state again over the shape in a flat
    // colour (rgba; alpha its opacity): picked primitives highlighted.
    virtual void pushPrimitiveHighlight(RenderQueue &queue, unsigned int stateId,
                                        const QVector<int> &primitives, const float *color);

    virtual void invalidateRenderState(bool invalidateMatrixCache = true) = 0;

    virtual void enablePart(unsigned int uid, unsigned int stateId = 0);
    virtual void disablePart(unsigned int uid, unsigned int stateId = 0);

    virtual void fillShapeTextureInfo(QHash<int, ShapeTextureInfo*> &list, unsigned int stateId = 0);
    virtual void fillShapeHierarchyInfo(ShapeHierarchyInfo* info, unsigned int stateId = 0);
    virtual void fillContentHierarchyInfo(QVector<ContentHierarchyInfo*> &list, int parent);

    virtual void getFloorBorderLinePoints(float *&points);
    virtual bool isSnapable() const;
    virtual void addSnapablePoints(QVector<float> &out);
    // The 4x4 transform of the matrix with this name (any case), with its
    // parents, in the static pose of the most detailed level: the space the
    // shape's vertices are drawn in. False when the shape is not loaded or
    // has no such matrix.
    virtual bool matrixByName(const QString &name, float *out) const;

    // A shape file's triangles by part, on the CPU (task characters 02:
    // collisions; generic): the most detailed level's triangles placed at
    // rest in the shape's space as drawn (an S file's mirrored in x), nine
    // floats a triangle; a part for each matrix (S file), node (glTF) or
    // submodel (e3d) and surface. Its surface as drawn (opaque,
    // alpha-tested, blended) and whether it is vegetation (MSTS's
    // cruciform light materials, -9 and -10; a glTF file with an impostor
    // beside it, all of it). Any thread, without a drawn shape; S files,
    // glTF and e3d models by the file's extension. False when it cannot be
    // read.
    struct TrianglePart {
        enum class Surface : unsigned char { Opaque, AlphaTest, Blended };
        std::vector<float> triangles;
        Surface surface = Surface::Opaque;
        bool vegetation = false;
    };
    static bool readTriangleParts(const QString &path, const QString &texPath, std::vector<TrianglePart> &parts);

    // A shape file's distance level for baking into world cells (task
    // renderer 55): its triangles by texture and surface, placed at rest in
    // the shape's space as drawn (an S file's mirrored in x, wound as its
    // packets are), 8 floats a vertex (position, normal, texture
    // coordinates), 3 vertices a triangle; the texture's file as the shape
    // asks for it (TexLib's fallbacks apply), empty for none; the surface as
    // its packets draw it (opaque, alpha-tested at 0.51, else blended) and
    // whether it is vegetation (the light materials -9 and -10). What a bake
    // cannot hold: displays, emitters, clock hands. level -1: the last. Any
    // thread, without a drawn shape; S files only for now (false for
    // others, or when the file cannot be read).
    struct BakePart {
        std::vector<float> vertices;
        QString texture;
        TrianglePart::Surface surface = TrianglePart::Surface::Opaque;
        bool vegetation = false;
        // The MSTS light material as its packets take it
        // (MstsMaterials::lightMaterial: -8 and -11 lit unless self-lit).
        int light = -5;
        // Its night texture (task 35: the shape's night bit and the file in
        // a NIGHT folder, NightTextures::find); empty none.
        QString night;
    };
    struct BakeShape {
        std::vector<BakePart> parts;
        // Its levels (the first LOD control's), the one read.
        int levels = 0, level = 0;
        bool displays = false, emitters = false, clock = false;
        qint64 bytes() const {
            qint64 sum = 0;
            for (const BakePart &part : parts)
                sum += qint64(part.vertices.size()) * 4;
            return sum;
        }
    };
    // levelDistance above 0 (level -1): the level its object draws at that
    // distance (ShapeLod::levelAtDistance, with the LOD bias given).
    static bool readBakeShape(const QString &path, const QString &texPath, int level, BakeShape &out,
                              float levelDistance = 0.0f, int lodBias = 0);

    // Author messages about a shape (its .sd's mistakes: ShapeDisplays::
    // report), told once a load: true the first time `topic` asks for the
    // shape at `path`, again after forgetReports (a reload).
    static bool firstReport(const QString &path, const char *topic);
    static void forgetReports(const QString &path);

private:
    static QHash<QString, QSet<QByteArray>> &reported();
};

inline QHash<QString, QSet<QByteArray>> &ComplexShape::reported() {
    static QHash<QString, QSet<QByteArray>> told;
    return told;
}

inline bool ComplexShape::firstReport(const QString &path, const char *topic) {
    QSet<QByteArray> &topics = reported()[path];
    const QByteArray key(topic);
    if (topics.contains(key))
        return false;
    topics.insert(key);
    return true;
}

inline void ComplexShape::forgetReports(const QString &path) {
    reported().remove(path);
}

inline QString ComplexShape::partName(int part) const {
    (void)part;
    return QString();
}

inline int ComplexShape::partParent(int part) const {
    (void)part;
    return -1;
}

inline bool ComplexShape::partRest(int part, float *out) const {
    (void)part;
    (void)out;
    return false;
}

inline bool ComplexShape::partAtFrame(int part, float frame, float *out) const {
    (void)frame;
    return partRest(part, out);
}

inline float ComplexShape::partLastFrame(int part) const {
    (void)part;
    return -1.0f;
}

inline void ComplexShape::setPartFrame(unsigned int stateId, int part, float frame) {
    (void)stateId;
    (void)part;
    (void)frame;
}

inline void ComplexShape::setPartTransform(unsigned int stateId, int part, const float *local) {
    (void)stateId;
    (void)part;
    (void)local;
}

inline void ComplexShape::clearPose(unsigned int stateId) {
    (void)stateId;
}

inline bool ComplexShape::partMatrix(unsigned int stateId, int part, float *out) const {
    (void)stateId;
    (void)part;
    (void)out;
    return false;
}

inline void ComplexShape::setTextureOverride(unsigned int stateId, const QString &image,
                                              unsigned int textureObject, ShapeDisplays::Display::Surface surface) {
    (void)stateId;
    (void)image;
    (void)textureObject;
    (void)surface;
}

inline void ComplexShape::setRepaint(unsigned int stateId, const QString &repaint) {
    (void)stateId;
    (void)repaint;
}

inline void ComplexShape::setClassLight(unsigned int stateId, const QString &partClass, float level) {
    (void)stateId;
    (void)partClass;
    (void)level;
}

inline bool ComplexShape::usedFiles(const QString &repaint, QStringList &found, QStringList &missing) const {
    (void)repaint;
    (void)found;
    (void)missing;
    return false;
}

inline void ComplexShape::releaseState(unsigned int stateId) {
    (void)stateId;
}

inline const QVector<ShapeDisplays::Display> &ComplexShape::displays() const {
    static const QVector<ShapeDisplays::Display> none;
    return none;
}

inline const QStringList &ComplexShape::displayProblems() const {
    static const QStringList none;
    return none;
}

inline const QVector<ShapeControls::Alias> &ComplexShape::controlAliases() const {
    static const QVector<ShapeControls::Alias> none;
    return none;
}

inline const QStringList &ComplexShape::controlAliasProblems() const {
    static const QStringList none;
    return none;
}

inline const QVector<ShapeLights::Light> &ComplexShape::lights() const {
    static const QVector<ShapeLights::Light> none;
    return none;
}

inline const QStringList &ComplexShape::lightProblems() const {
    static const QStringList none;
    return none;
}

inline void ComplexShape::setLightStrength(unsigned int stateId, int light, float strength) {
    (void)stateId;
    (void)light;
    (void)strength;
}

inline void ComplexShape::pushLights(RenderQueue &queue, unsigned int stateId) {
    (void)queue;
    (void)stateId;
}

inline const QVector<ShapeEmitters::Emitter> &ComplexShape::emitters() const {
    static const QVector<ShapeEmitters::Emitter> none;
    return none;
}

inline const QStringList &ComplexShape::emitterProblems() const {
    static const QStringList none;
    return none;
}

inline QStringList ComplexShape::imageNames() const {
    return QStringList();
}

inline int ComplexShape::drawnPrimitiveCount(unsigned int stateId) const {
    (void)stateId;
    return 0;
}

inline int ComplexShape::drawnPrimitiveMaterial(unsigned int stateId, int primitive) const {
    (void)stateId;
    (void)primitive;
    return -1;
}

inline void ComplexShape::pushPrimitiveHighlight(RenderQueue &queue, unsigned int stateId,
                                                 const QVector<int> &primitives, const float *color) {
    (void)queue;
    (void)stateId;
    (void)primitives;
    (void)color;
}

inline bool ComplexShape::matrixByName(const QString &name, float *out) const {
    (void)name;
    (void)out;
    return false;
}

inline const QString& ComplexShape::getTexPath() const {
    static const QString empty;
    return empty;
}

inline QString ComplexShape::getShapePreviewPath() const {
    if(getTexPath().isEmpty())
        return getPathId();
    return getPathId() + "|" + getTexPath();
}

inline int ComplexShape::getEsdDetailLevel() const {
    return -1;
}

inline bool ComplexShape::setLoadOptions(const ShapeLoadOptions& options) {
    (void)options;
    return true;
}

inline void ComplexShape::setEnabledSubObjs(unsigned int stateId, unsigned int enabledSubObjs) {
    (void)stateId;
    (void)enabledSubObjs;
}

inline void ComplexShape::setCurrentDistanceLevel(unsigned int stateId, int level) {
    (void)stateId;
    (void)level;
}

inline int ComplexShape::distanceLevelCount() const {
    return 0;
}

inline float ComplexShape::distanceLevelDistance(int level) const {
    (void)level;
    return 0.0f;
}

inline float ComplexShape::distanceLevelCoverage(int level) const {
    (void)level;
    return 0.0f;
}

inline void ComplexShape::enableSubObjByName(unsigned int stateId, const QString& name, bool val) {
    (void)stateId;
    (void)name;
    (void)val;
}

inline void ComplexShape::enableSubObjByNameQueue(unsigned int stateId, const QString& name, bool val) {
    (void)stateId;
    (void)name;
    (void)val;
}

inline void ComplexShape::enablePart(unsigned int uid, unsigned int stateId) {
    (void)uid;
    (void)stateId;
}

inline void ComplexShape::disablePart(unsigned int uid, unsigned int stateId) {
    (void)uid;
    (void)stateId;
}

inline void ComplexShape::fillShapeTextureInfo(QHash<int, ShapeTextureInfo*>& list, unsigned int stateId) {
    (void)list;
    (void)stateId;
}

inline void ComplexShape::fillShapeHierarchyInfo(ShapeHierarchyInfo* info, unsigned int stateId) {
    (void)info;
    (void)stateId;
}

inline void ComplexShape::fillContentHierarchyInfo(QVector<ContentHierarchyInfo*>& list, int parent) {
    (void)list;
    (void)parent;
}

inline void ComplexShape::getFloorBorderLinePoints(float*& points) {
    (void)points;
}

inline bool ComplexShape::isSnapable() const {
    return false;
}

inline void ComplexShape::addSnapablePoints(QVector<float>& out) {
    (void)out;
}

#endif	/* COMPLEXSHAPE_H */
