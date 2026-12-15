/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef RENDERQUEUE_H
#define RENDERQUEUE_H

#include <QVector>
#include <QtGlobal>
#include <array>
#include <vector>

class RenderItem;

// What producers see while a frame is gathered. Objects submit their packets
// to the queue passed to their pushRenderItems() functions; they never draw
// and never hold on to the queue.
//
// Submission contract:
// - submit() borrows persistent packets owned by the producer. The queue
//   records an instance (packet, current transform, selection ID) and never
//   modifies the packet. Producers release packets with
//   Renderer::retirePacket(), never with delete, so queued instances stay
//   valid until the frame is drawn.
// - submitFrameItem() takes ownership of an item built for this frame only
//   (a shared item is copied) and deletes it after drawing.
// - The transform is copied at submission; producers may change it right
//   afterwards. A packet's msMatrix pointer must stay valid while the packet
//   is alive (frameMatrix() gives one valid for the frame); a null msMatrix
//   means identity.
// - A packet's fields may be refreshed when it is submitted (for example a
//   texture that finished loading), but must not change between submissions
//   in the same frame. Producers that draw one object with different
//   materials in a frame use one packet per material; Renderer::frameNumber()
//   tells them when a new frame starts.
// - Retirement protects the RenderItem only. A producer must not destroy or
//   rebuild a queued packet's VAO, VBO or textures before the frame ends;
//   change geometry before submitting it.
class RenderQueue {
public:
    enum RenderMode {
        RENDER_DEFAULT = 0,
        RENDER_SELECTION = 1
    };
    // Grouped packets are batched by texture; ordered ones keep submission
    // order with frame-owned items (overlays, decals, helper geometry).
    enum SubmitOrder {
        SUBMIT_GROUPED = 0,
        SUBMIT_ORDERED = 1
    };
    // What the following submissions belong to. Each layer except the scene
    // draws in its own pass; see Renderer::RenderPass.
    enum Layer {
        LAYER_SCENE = 0,
        LAYER_SKY,
        LAYER_DISTANT,
        LAYER_OVERLAY,
        LAYER_WATER,
        LAYER_UI
    };

    RenderQueue();
    RenderQueue(const RenderQueue &orig) = delete;
    RenderQueue &operator=(const RenderQueue &orig) = delete;
    virtual ~RenderQueue();

    // Current model-view transform, changed in place with the Mat4 functions.
    // The pointer stays valid across pushTransform()/popTransform().
    float *transform() { return mvMatrix; }
    const float *transform() const { return mvMatrix; }
    void pushTransform();
    void popTransform();

    virtual void submit(RenderItem *packet, quint32 selectionId = 0,
                        SubmitOrder order = SUBMIT_GROUPED) = 0;
    virtual void submit(const QVector<RenderItem*> &packets, quint32 selectionId = 0) = 0;
    // Whether the queue draws packets with copies (RenderItem::Copies); to one
    // that does not, producers submit a packet for each.
    virtual bool drawsCopies() const { return false; }
    virtual void submitFrameItem(RenderItem *item) = 0;
    // A frame item drawn in its surface's pass, as submit()'s SUBMIT_GROUPED
    // takes a packet (blended ones in the blended pass, back to front; ordered
    // items all go to the opaque pass): a posed car's moving parts.
    virtual void submitFrameItemGrouped(RenderItem *item) { submitFrameItem(item); }
    // Copy of a 4x4 matrix that stays valid until the frame is drawn, for a
    // frame item's msMatrix.
    float *frameMatrix(const float *matrix);

    // Layer for following submissions; a new frame starts in LAYER_SCENE.
    void setLayer(Layer layer);
    Layer layer() const;
    // Whether following scene submissions may cast shadows; a new frame turns
    // it back on. Only lit triangle meshes in the scene and overlay layers
    // cast, excluding terrain and terrain decals.
    void setShadowCasting(bool cast);
    bool shadowCastingEnabled() const { return shadowCasting; }
    // Whether following submissions are drawn into the shadow maps only,
    // never in a view: a coarser level of detail standing in for the view's
    // mesh, which is then submitted without casting (task renderer 37). A new
    // frame turns it off.
    void setShadowOnly(bool only);
    // Following submissions stand in for a car in the lamps' tiles only
    // (task renderer 46 A): its shadow level, drawn nowhere else.
    void setLampOnly(bool only) { lampOnly = only; }
    bool shadowOnlyEnabled() const { return shadowOnly; }
    // Whether following submissions are being edited: their shadows are
    // drawn on top of the cached static shadow maps every frame (task
    // renderer 37), and they stay roofs in the sky enclosure maps, which
    // follow them. Overlay and frame items always count as moving. A new
    // frame turns it off.
    void setShadowDynamic(bool dynamic);
    bool shadowDynamicEnabled() const { return shadowDynamic; }
    // Whether following submissions animate (animated objects, car
    // spawners, signals, level crossings, trains): drawn on top of the
    // cached static shadow maps, and no roofs in the cached sky enclosure
    // maps (they would leave their cover behind). A new frame turns it off.
    void setAnimated(bool animated);
    // Whether following submissions stand still for the lamps' cached maps
    // although they animate (task renderer 46: a train standing a while):
    // drawn into those maps, still moving for the sun's cache and the sky
    // enclosure. A new frame turns it off. The owner (a car) goes with its
    // parts standing or moving: the lamps' tiles draw a moving car's own
    // (task renderer 46 A).
    void setLampStatic(bool lampStatic, const void *owner = nullptr) {
        currentLampStatic = lampStatic;
        currentLampOwner = owner;
    }
    // Whether following submissions move on their own, without a car
    // (people, task renderer 54): the lamps' cached maps cannot hold them, so
    // the lamps reaching them draw them each frame, over their maps in tiles
    // (as the moving cars, task 46 A) and into the trains' head lamps' maps.
    // A new frame turns it off.
    void setLampMoving(bool moving) { currentLampMoving = moving; }
    bool lampMovingEnabled() const { return currentLampMoving; }
    // A train's car as boxes (task renderer 46 A): its world-to-box matrix
    // (three rows of a 3 x 4, the box to [-1, 1] cubed), its bounding
    // sphere and the car (the lamps whose maps hold it standing leave its
    // boxes out). Given in the car's frame (its model matrix, a box's
    // centre and half sizes in it). A new frame clears them.
    // A car gives a box around all of it first, its count of boxes
    // within (inner), then those boxes (inner 0).
    struct CarBox {
        const void *car = nullptr;
        // The unit box ([-1, 1] cubed) to the world (column-major).
        float toWorld[16] = {};
        float sphere[4] = {};
        int inner = 0;
        // The car drawn in the lamps' tiles with its own shape (the driven
        // cab, the cab ridden): its boxes only find the lamps reaching it.
        bool detail = false;
        // Standing (in the lamps' cached maps once they are drawn again):
        // its boxes only where a map does not hold it yet.
        bool standing = false;
        // What the car draws in its own frame (its box around all of it):
        // its shapes, its cab shown or not, its parts at rest. Its own
        // lamps' maps (in its frame, task 46 C) are drawn again when it
        // changes.
        quint64 content = 0;
    };
    // Every box given is added (sizes under 1 cm taken as 1 cm), so a car's
    // boxes within follow its box around them all.
    void addCarBox(const void *car, const float *model, const float *centre, const float *half, int inner = 0,
                   bool detail = false, bool standing = false, quint64 content = 0);
    const std::vector<CarBox> &carBoxes() const { return carBoxList; }
    // The object following animated submissions belong to (task 38: a
    // vehicle, a road car spawner) and its part (one of the spawner's cars,
    // numbered: a list's index moves when a car leaves); with one, a
    // submission keeps last frame's matrix, for its motion on screen. Null:
    // none (no motion of its own).
    void setMotionOwner(const void *owner, quint32 part = 0) { motionOwner = owner; motionPart = part; }
    const void *motionOwnerNow() const { return motionOwner; }
    // Once a frame, before the main view's gather: this frame's matrices
    // become last frame's (task 38).
    virtual void beginMotionFrame() {}
    // Last frame's matrices moved into this frame's space after the
    // camera's tile changed (metres along x and z).
    virtual void shiftMotion(float dx, float dz) { Q_UNUSED(dx); Q_UNUSED(dz); }
    bool animatedEnabled() const { return animated; }
    // What the cached static shadow maps hold (task renderer 37): producers
    // add a hash of each loaded object that casts and is not being edited
    // (its identity, place and last change), in range or not, drawn or not,
    // so edits, additions, deletions and loaded tiles change the sum, and
    // the camera moving or turning and levels of detail switching do not.
    // A new frame starts it at 0.
    void addShadowSignature(quint64 hash) { shadowSignatureSum += hash; }
    quint64 shadowSignature() const { return shadowSignatureSum; }
    // Each of those objects with its place (task renderer 46): the hash it
    // adds and its bounding sphere in submission space, so a lamp's cached
    // map is drawn again only for changes within its reach.
    struct ShadowObject {
        quint64 hash = 0;
        float sphere[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    };
    // An object only the lamps' cached maps hold (a standing train): its
    // place for them, its hash in their signature (lampShadowSignature),
    // not in the sun's.
    void addLampShadowObject(quint64 hash, float x, float y, float z, float radius) {
        lampOnlySignatureSum += hash;
        addShadowObject(hash, x, y, z, radius);
    }
    // What the lamps' cached maps hold: the shadow signature's objects and
    // the standing trains.
    quint64 lampShadowSignature() const { return shadowSignatureSum + lampOnlySignatureSum; }
    void addShadowObject(quint64 hash, float x, float y, float z, float radius) {
        shadowObjects.push_back({hash, {x, y, z, radius}});
    }
    // A train's car standing a while (task renderer 48; Eng's StandingMs):
    // in the lamps' cached maps (addLampShadowObject) and the sun's, its
    // parts static for them (setLampStatic), the sun's maps drawn again
    // when it comes or goes within their reach (QueueRenderer's
    // standingSignature).
    void addStandingCar(quint64 hash, float x, float y, float z, float radius) {
        addLampShadowObject(hash, x, y, z, radius);
        standingCars.push_back({hash, {x, y, z, radius}});
    }
    // The same of every loaded object, being edited too: what maps of all
    // surfaces hold (the sky enclosure), so an object dragged in the editor
    // redraws them every frame.
    void addSceneSignature(quint64 hash) { sceneSignatureSum += hash; }
    quint64 sceneSignature() const { return sceneSignatureSum; }
    // The reach (m) of the lights of following submissions, set by a placed
    // object that asks for more than the default; 0 for the default. A new
    // frame turns it back to 0.
    void setLightReach(float metres);
    float lightReach() const { return currentLightReach; }
    // Whether the lights of following submissions light the scene: false
    // for an object past its shape's last level that drops them (task shapes
    // 16; their glows stay). A new frame turns it back on.
    void setLightsShown(bool shown) { currentLightsShown = shown; }
    bool lightsShown() const { return currentLightsShown; }
    // Whether the lights of following submissions are on at all: false for
    // a static object whose light schedule has them off now (task renderer
    // 46), neither their light nor their glows nor their discs. A new frame
    // turns it back on.
    void setLightsOn(bool on) { currentLightsOn = on; }
    bool lightsOn() const { return currentLightsOn; }
    // Whether the camera is inside the car the following submissions belong
    // to (its cab view, a character walking in it): their lights' ambient
    // fills light only then (task renderer 46 C). A new frame turns it off.
    void setViewerInside(bool inside) { currentViewerInside = inside; }
    bool viewerInside() const { return currentViewerInside; }
    // World cells (renderer task 55): following submissions drawn by their
    // ready cell in the views that draw cells (the environment cube, the
    // water's reflection, cameras' and mirrors' views), drawn in the others;
    // or drawn only in those views (the cells themselves, never in the
    // shadow maps). A new frame turns both off.
    void setCellBaked(bool baked) { currentCellBaked = baked; }
    bool cellBaked() const { return currentCellBaked; }
    void setViewsOnly(bool only) { currentViewsOnly = only; }
    // Following submissions drawn in the main view only as far as they are
    // partly transparent blended parts (RenderItem::drawSurface): an object
    // whose cell the main view draws, its blended parts drawn by it
    // (TSRE_CELL_BLENDED=object). A new frame turns it off.
    void setBlendedOnly(bool only) { currentBlendedOnly = only; }
    // Blended packets submitted after it sorted this much farther (metres,
    // back to front): a MaSzyna car's low-poly interior seen from outside,
    // its glass behind the car's own whatever their pivots (the user,
    // 2026-12-01: the Impuls's cab door over its windscreen). A new frame
    // sets 0.
    void setBlendedBehind(float metres) { currentBlendedBehind = metres; }
    // A shape asked for here is still loading: with shadow casting on, its
    // place (the transform's) is kept for the frame, so a cached shadow map
    // reaching it knows it misses a caster (task renderer 37). A new frame
    // clears them.
    void noteShapeWaiting();

protected:
    void resetQueueState();
    void deleteFrameMatrices();

    float *mvMatrix = nullptr;
    Layer currentLayer = LAYER_SCENE;
    bool shadowCasting = true;
    bool shadowOnly = false;
    bool lampOnly = false;
    bool shadowDynamic = false;
    bool animated = false;
    const void *motionOwner = nullptr;
    quint32 motionPart = 0;
    quint64 shadowSignatureSum = 0;
    quint64 lampOnlySignatureSum = 0;
    bool currentLampStatic = false;
    const void *currentLampOwner = nullptr;
    bool currentLampMoving = false;
    std::vector<CarBox> carBoxList;
    std::vector<ShadowObject> shadowObjects;
    std::vector<ShadowObject> standingCars;
    quint64 sceneSignatureSum = 0;
    float currentLightReach = 0.0f;
    bool currentLightsShown = true;
    bool currentLightsOn = true;
    bool currentViewerInside = false;
    bool currentCellBaked = false;
    bool currentViewsOnly = false;
    bool currentBlendedOnly = false;
    float currentBlendedBehind = 0.0f;
    std::vector<std::array<float, 3>> waitingShapes;

private:
    float ownMvMatrix[16];
    QVector<std::array<float, 16>> matrixStack;
    int matrixStackDepth = 0;
    QVector<float*> frameMatrices;
};

#endif /* RENDERQUEUE_H */
