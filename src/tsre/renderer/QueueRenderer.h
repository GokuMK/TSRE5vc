/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef QUEUERENDERER_H
#define QUEUERENDERER_H

#include <tsre/renderer/LightGrid.h>
#include <tsre/renderer/Renderer.h>
#include <array>
#include <unordered_map>
#include <vector>

// The backend-neutral part of a renderer: it keeps the submitted work of a
// frame in passes, culls and sorts it, and plans instanced draws and shadow
// casters. Backends draw what it plans.
class QueueRenderer : public Renderer {
public:
    void resetFrame() override;
    using RenderQueue::submit;
    void submit(RenderItem *packet, quint32 selectionId = 0,
                SubmitOrder order = SUBMIT_GROUPED) override;
    void submit(const QVector<RenderItem*> &packets, quint32 selectionId = 0) override;
    // TSRE_SHAPE_COPIES=0: a packet for each copy (renderer task 58).
    bool drawsCopies() const override;
    void submitFrameItem(RenderItem *item) override;
    void submitFrameItemGrouped(RenderItem *item) override;
    void visibleBounds(RenderPass pass, const float *viewProjection,
                       std::vector<float> &spheres) const override;
    void queuedTextures(std::vector<int> &ids) const override;
    quint64 standingSignature(float range) const override;

    // Opaque, alpha-test and overlay packets are grouped by texture and
    // packet for fewer state changes; false draws them in submission order.
    bool groupByTexture = true;

    // Ordered work queued in a pass since it was last drawn.
    int queuedItemCount(RenderPass pass = PASS_OPAQUE) const {
        return static_cast<int>(passes[pass].ordered.size());
    }
    const RenderItem *queuedItem(int index, RenderPass pass = PASS_OPAQUE) const {
        return passes[pass].ordered[index].packet;
    }
    quint32 queuedSelectionId(int index, RenderPass pass = PASS_OPAQUE) const {
        return passes[pass].ordered[index].selectionId;
    }
    // Grouped packets queued in a pass since it was last drawn.
    int queuedGroupedCount(RenderPass pass) const {
        return static_cast<int>(passes[pass].grouped.size());
    }

    // One queued draw of a packet for this frame.
    struct DrawInstance {
        RenderItem *packet = nullptr;
        quint32 matrix = 0;
        quint32 selectionId = 0;
        quint32 order = 0;
        float distance = 0.0f;
        quint8 category = 0;
        bool owned = false;
        bool castsShadow = false;
        // Moving: cast on top of the cached static shadow maps (task 37).
        bool dynamicShadow = false;
        // In the lamps' cached maps (task renderer 46): not moving, or a
        // train standing a while (RenderQueue::setLampStatic).
        bool lampStatic = true;
        // The car it is part of (RenderQueue::setLampStatic), standing or
        // moving: the lamps' maps and tiles know the car by it.
        const void *lampOwner = nullptr;
        // Moving without a car (RenderQueue::setLampMoving, people): drawn
        // by the lamps reaching it each frame (task renderer 54).
        bool lampMoving = false;
        // Animated (RenderQueue::setAnimated): no roof in the sky enclosure.
        bool animated = false;
        // Drawn and cast as vegetation (RenderItem::Material::vegetation):
        // only route scenery that does not animate (queueInstance).
        bool vegetation = false;
        // Its last frame's full matrix (task 38): motionMatrices()[motion -
        // 1]; 0 none (still, or first seen this frame).
        quint32 motion = 0;
        // Its packet's copies as this instance places them (renderer task
        // 58): copySets[copies - 1]; 0 without any. Its sphere then encloses
        // them all.
        quint32 copies = 0;
        // Its object's light reach (m), 0 for the default; whether its
        // lights light the scene (RenderQueue::setLightsShown), and whether
        // they are on at all (RenderQueue::setLightsOn).
        float lightReach = 0.0f;
        bool lightsShown = true;
        bool lightsOn = true;
        // The camera inside its car (RenderQueue::setViewerInside): its
        // lights' ambient fills light.
        bool viewerInside = false;
        // World cells (renderer task 55): drawn by its cell in the views
        // that draw cells (RenderQueue::setCellBaked), or only in those
        // (setViewsOnly).
        bool cellBaked = false;
        bool viewsOnly = false;
        // Only its partly transparent blended packets in the main view
        // (RenderQueue::setBlendedOnly).
        bool blendedOnly = false;
        // Its bounding sphere in submission space, centre and radius (below
        // 0: none), from its packet's bounds at submission: each view culls
        // by it.
        float sphere[4] = {0.0f, 0.0f, 0.0f, -1.0f};
    };

    // One draw of an instance: the instance itself, or of a packet with
    // copies (RenderItem::Copies) the copy-th of them.
    struct DrawCopy {
        const DrawInstance *instance = nullptr;
        quint32 copy = 0;
    };

    void beginMotionFrame() override;
    void shiftMotion(float dx, float dz) override;
    // This frame's instances' last-frame full matrices (instance times the
    // packet's msMatrix), by motion index - 1.
    const std::vector<std::array<float, 16>> &motionMatrices() const { return motionPrevious; }

protected:
    // A frame item queued in either order (submitFrameItem, submitFrameItemGrouped).
    void submitOwned(RenderItem *item, SubmitOrder order);
    // An animated submission's place from frame to frame: its owner and
    // part, the packet, the packet's part matrix; its submissions this frame
    // and last by their order (one owner may send a packet more than once).
    struct MotionKey {
        const void *owner = nullptr;
        quint32 ownerPart = 0;
        const RenderItem *packet = nullptr;
        const float *part = nullptr;
        bool operator==(const MotionKey &o) const {
            return owner == o.owner && ownerPart == o.ownerPart && packet == o.packet && part == o.part;
        }
    };
    struct MotionKeyHash {
        size_t operator()(const MotionKey &k) const {
            size_t h = std::hash<const void *>()(k.owner) * 31 + k.ownerPart;
            h = h * 31 + std::hash<const void *>()(k.packet);
            return h * 31 + std::hash<const void *>()(k.part);
        }
    };
    // Kept from frame to frame (no allocation once seen): the frame it was
    // last taken in, its full matrices then and the frame before.
    struct MotionEntry {
        quint32 frame = 0;
        std::vector<std::array<float, 16>> now;
        std::vector<std::array<float, 16>> before;
    };
    // The instance's motion index (DrawInstance::motion), keeping its full
    // matrix for next frame.
    quint32 motionOf(const RenderItem *packet, const float *matrix);
    std::unordered_map<MotionKey, MotionEntry, MotionKeyHash> motionEntries;
    quint32 motionFrame = 1;
    std::vector<std::array<float, 16>> motionPrevious;

    // Ordered work is drawn first, in submission order; grouped packets
    // after, in their draw order (groupedOrder). Both lists stay in
    // submission order.
    struct PassQueue {
        std::vector<DrawInstance> ordered;
        std::vector<DrawInstance> grouped;
        // grouped's draw order, made for its first orderSize instances,
        // grouped by texture or not (orderByTexture); npos: none yet.
        std::vector<quint32> order;
        size_t orderSize = size_t(-1);
        bool orderByTexture = false;
    };
    // A run of instances of one packet: plannedInstances (planGroups) or
    // shadowCasters from begin to end. base >= 0 marks an instanced draw of
    // `visible` instances starting at that row of instanceUpload.
    struct GroupPlan {
        size_t begin = 0;
        size_t end = 0;
        int visible = 0;
        int base = -1;
    };

    // Sort key grouping packets of one texture.
    static quint64 textureKey(const RenderItem *item);
    static bool hasMesh(const RenderItem *item);
    quint32 captureMatrix(const float *matrix);
    const float *instanceMatrix(quint32 index) const;
    // A packet's copies under a captured matrix, worked out once for every
    // view: each one's full matrix (instanceMatrices, from matrix on), its
    // sphere in submission space (copySpheres, four floats each) and its
    // motion index (consecutive; 0: none moves).
    struct CopySet {
        quint32 matrix = 0;
        quint32 sphere = 0;
        quint32 motion = 0;
        quint32 count = 0;
    };
    // DrawInstance::copies for a packet under a captured matrix.
    quint32 captureCopies(const RenderItem *packet, quint32 matrix);
    int copyCount(const DrawInstance &instance) const {
        return instance.copies == 0 ? 1 : int(copySets[instance.copies - 1].count);
    }
    // What a draw of a copy takes in place of its instance's.
    const float *copyMatrix(const DrawCopy &draw) const;
    const float *copySphere(const DrawCopy &draw) const;
    quint32 copyMotion(const DrawCopy &draw) const;
    // Appends the instance's copies (or the instance itself) whose sphere
    // passes a test. The test comes first for the sphere enclosing them all:
    // one that refuses it must refuse each of them. A sphere with a radius
    // below 0 is unknown; copies always have one.
    template <class Test>
    void takeCopies(const DrawInstance &instance, std::vector<DrawCopy> &draws, const Test &passes) const {
        if(!passes(static_cast<const float *>(instance.sphere)))
            return;
        if(instance.copies == 0){
            draws.push_back({&instance, 0});
            return;
        }
        const CopySet &set = copySets[instance.copies - 1];
        for(quint32 copy = 0; copy < set.count; ++copy)
            if(passes(copySpheres.data() + size_t(set.sphere + copy) * 4))
                draws.push_back({&instance, copy});
    }
    RenderPass routePass(const RenderItem *packet, SubmitOrder order) const;
    bool castsShadow(const RenderItem *packet) const;
    void instanceOrigin(const DrawInstance &instance, float *origin) const;
    // The sphere of a packet's bounds under this matrix of this scale
    // (matrixScale; DrawInstance::sphere).
    static void sphereOf(const RenderItem *packet, const float *matrix, float scale, float *sphere);
    static void placeSphere(const float *center, float radius, const float *matrix, float scale, float *sphere);
    // The longest of a matrix's axes.
    static float matrixScale(const float *matrix);
    // matrixScale of a captured matrix, kept for the packets sharing it.
    float capturedScale(quint32 index);
    quint32 scaleMatrix = 0;
    bool scaleValid = false;
    float capturedMatrixScale = 1.0f;
    // Whether a packet's sphere in submission space (an instance's or a
    // copy's, the instance drawn in the view: drawnInView) can be inside the
    // frustum and the view's limits; counts culls.
    bool sphereVisible(const RenderItem *packet, const float *sphere, const Frustum &frustum) const;
    // Whether an instance, or any of its copies, can be within the view's
    // limits (setViewLimits), its frustum aside; and its bounds.
    bool withinViewLimits(const DrawInstance &instance) const;
    // World cells (renderer task 55): the secondary views (the cube, the
    // water's reflection, the views) draw cells in place of the objects
    // they hold; the others draw the objects and no cells, but the main
    // view's far cells (not views-only; no caster list takes cells) and of
    // their objects the blended parts left to them.
    bool drawnInView(const DrawInstance &instance) const {
        if(secondaryView)
            return !instance.cellBaked;
        return !instance.viewsOnly && (!instance.blendedOnly || drawsBlended(instance.packet));
    }
    // Whether a packet draws as a blended part (RenderItem::drawSurface).
    static bool drawsBlended(const RenderItem *packet);
    bool withinLimits(const RenderItem *packet, const float *center, float radius) const;
    void queueInstance(RenderItem *packet, const float *matrix, quint32 selectionId,
                       SubmitOrder order, bool owned);
    // A grouped list's draw order, indices into the list (which is in
    // submission order): by the first submission of their texture, then of
    // their packet, then by submission. One walk over the list and a sort of
    // its distinct packets; the list sorted itself three times before, for
    // every view drawn from it (10 ms of the processor's a frame at
    // Prudnik's freight station, 59,000 instances).
    void orderByTexture(const std::vector<DrawInstance> &instances, std::vector<quint32> &order);
    // Farthest first by the distance at submission; one distance by
    // submission.
    void orderBackToFront(const std::vector<DrawInstance> &instances, std::vector<quint32> &order);
    // A pass's grouped draw order: back to front in the blended and
    // transmissive passes, by texture in the others. Made once while the
    // list stays as it is: the views drawn from it (environment faces,
    // reflections, the view) share it.
    const std::vector<quint32> &groupedOrder(int pass);
    // Blended packets drawn in two (RenderItem::blendsInTwoParts): the
    // alpha-tested pass ends with twoPartBlended, the blended pass's
    // two-part instances by texture, with TEXELS_OPAQUE (depth written, so
    // the ambient occlusion, clouds and fog see them); the blended pass
    // draws its list back to front, two-part packets with
    // TEXELS_TRANSLUCENT (no depth writes). The shaders' blendedTexels.
    enum BlendedTexels { TEXELS_ALL = 0, TEXELS_OPAQUE = 1, TEXELS_TRANSLUCENT = 2 };
    int blendedTexels = TEXELS_ALL;
    std::vector<DrawInstance> twoPartBlended;
    std::vector<quint32> twoPartOrder;
    // Whether this pass draws the opaque texels (collected into
    // twoPartBlended): the alpha-tested pass, or the blended pass when no
    // alpha-tested pass came before it. enabled: the view draws them in two.
    bool opaqueTexelsIn(int pass, bool enabled);
    bool opaqueTexelsDrawn = false;
    // TSRE_BLENDED_IN_TWO=0 draws blended packets whole, as before.
    static bool blendedInTwo();
    // The texels a draw of the packet takes now.
    int texelsOf(const RenderItem *packet) const;
    // A PBR packet's alpha cuts for the texels drawn now (Pbr::alphaCutoff,
    // alphaKeepBelow and blend): drawn in two (Pbr::inTwoParts), its opaque
    // texels cut below the shaders' BlendedOpaqueAlpha and drawn opaque, its
    // translucent rest kept below it, as the legacy shaders' blendedTexels
    // split them.
    struct PbrAlpha {
        float cutoff;
        float keepBelow;
        bool blend;
    };
    PbrAlpha pbrAlphaOf(const RenderItem *packet) const;
    void consumePass(PassQueue &queue);
    void clearQueues();

    // Whether instance rows first..first+count fit the backend's instance
    // storage.
    virtual bool instanceRowsFit(int first, int count) = 0;
    // Whether instanced draws' matrices are copied to instanceUpload (the
    // OpenGL backend's instance buffer); the RHI backend takes them from
    // the instances.
    bool instanceRowsCopied = true;
    // Plans a grouped pass in its draw order: culls each instance once,
    // keeping the visible ones (plannedInstances), and gives runs of two or
    // more visible instances of a packet with one selection ID an instanced
    // draw (groupPlans, instanceUpload).
    void planGroups(const std::vector<DrawInstance> &instances, const std::vector<quint32> &order);
    // Shadow casters within range on the ground plane (measured to their
    // bounds) and inside the light view, grouped by packet: shadowCasters,
    // groupPlans and instanceUpload.
    // Shadow casters in range and inside the light's view, shadow-only
    // submissions included; with enclosure, terrain and every opaque,
    // alpha-tested or blended surface but vegetation instead (the sky
    // enclosure, task 27). With a cover, the moving casters it covers stay
    // out (task 48).
    void planShadowCasters(float range, const float *viewProjection, bool enclosure = false,
                           float minRadius = 0.0f, ShadowCasters casters = CASTERS_ALL, ShadowSet set = SET_ALL,
                           const ShadowCover *cover = nullptr);
    // The lights of every queued instance in submission space, punctual
    // lights scaled by exposure and emissive ones by emissiveGain, with
    // ranges derived where missing (task 21). emittersOnly keeps only the
    // emissive ones, also those too dim to light anything (their glow,
    // task 24), with signal lights scaled by signalGain (task 26); signal
    // lights are left out otherwise. Ranges follow the brightness as shown:
    // times rangeGain, the exposure the view applies (task 29).
    // carsOnly: those on cars alone, moving or standing (the moving lamps'
    // maps drawn each frame and the cars' own lamps' maps, task renderer 46
    // A and C).
    void gatherLights(std::vector<LightGrid::Light> &lights, float exposure,
                      float emissiveGain, bool emittersOnly = false, float signalGain = 0.0f,
                      float rangeGain = 1.0f, bool carsOnly = false) const;
    // For traces (task renderer 46, step 0): what shadow maps of the lamps
    // nearest eye would hold (the static casters within each lamp's reach,
    // their triangles), and how many lamps reach each moving caster.
    void traceLampCasters(const std::vector<LightGrid::Light> &lights, const float *eye) const;
    // A lamp's static shadow casters (task 46): those reaching its range
    // around centre and inside its light's view, into shadowCasters, grouped
    // as planShadowCasters groups them.
    // moving: casters moving without a car (gatherMovingCasters), those in
    // reach and view taken too (a map drawn each frame: a train's head lamp).
    void planLampCasters(const float *centre, float range, const float *viewProjection,
                         const std::vector<const DrawInstance *> *moving = nullptr);
    // An instance's copies a lamp reaches and whose light's view holds them,
    // into shadowCasters.
    void takeReached(const DrawInstance &instance, const float *centre, float range, const Frustum &lightFrustum);
    // The casters moving without a car (people; RenderQueue::setLampMoving,
    // task renderer 54), gathered once a frame: their shadow level where
    // they have one, else their view's parts.
    void gatherMovingCasters(std::vector<const DrawInstance *> &casters) const;
    // Casters already chosen (a lamp's tile's people) into shadowCasters,
    // grouped as planLampCasters groups them.
    void planGivenCasters(const std::vector<const DrawInstance *> &casters);
    // Static casters still loading within a lamp's reach (by their place):
    // what its map would miss.
    int lampShapesWaiting(const float *centre, float range) const;
    // The moving cars' casters (task renderer 46 A), gathered once a frame:
    // a car's stand-ins (its shadow level) where it has them, else its
    // view's parts; a lamp's own among them (its cars', within its reach
    // and view) into shadowCasters, grouped as planLampCasters groups them.
    void gatherCarCasters(std::vector<const DrawInstance *> &casters) const;
    void planCarCasters(const std::vector<const DrawInstance *> &casters, const std::vector<const void *> &cars,
                        const float *centre, float range, const float *viewProjection);
    // A car's own lamp's casters (its map in the car's frame, task 46 C):
    // the car's parts as the view draws them (its cab's from the cab),
    // moving or standing, within its reach and view, into shadowCasters.
    void planOwnCasters(const void *car, const float *centre, float range, const float *viewProjection);
    // The cab's or car's map holding the train alone (task renderer 50):
    // the casters a train's cars own (own), or the moving casters of every
    // other owner (other trains passing), in range of the camera and inside
    // the light view, into shadowCasters.
    void planTrainCasters(const std::vector<const void *> &cars, bool own, float range, const float *viewProjection);

    std::vector<GroupPlan> groupPlans;
    std::vector<DrawCopy> plannedInstances;
    std::vector<DrawCopy> shadowCasters;
    // shadowCasters in runs of one packet (groupPlans, the instance rows).
    void groupShadowCasters();
    // Static casters the last plan misses: shapes still loading in its reach.
    int plannedShapesWaiting = 0;
    std::vector<float> instanceUpload;
    // Frame storage is cleared, not freed, so steady frames do not allocate.
    PassQueue passes[PASS_COUNT];
    // Shadow-only submissions (RenderQueue::setShadowOnly): read by the
    // shadow maps' planning only, never drawn in a view pass.
    std::vector<DrawInstance> shadowOnlyInstances;
    // Cars' stand-ins for the lamps' tiles (setLampOnly).
    std::vector<DrawInstance> lampOnlyInstances;
    // Instances moving without a car queued this frame (people): none, and
    // gatherMovingCasters skips its walk through the queue (0.07 ms at
    // Zawiercie's platform).
    int lampMovingQueued = 0;
    std::vector<float> instanceMatrices;
    // captureMatrix's last (the copies' matrices lie between); false: none.
    quint32 lastCaptured = 0;
    bool capturedAny = false;
    std::vector<CopySet> copySets;
    std::vector<float> copySpheres;
    // orderByTexture's, kept from list to list: the packets by address
    // (open addressing; an entry of another walk's stamp is free), by slot
    // (their first submission) with their instance counts, then their
    // places.
    struct PacketSlot {
        const RenderItem *packet = nullptr;
        quint32 stamp = 0;
        quint32 slot = 0;
    };
    quint32 packetSlotOf(const RenderItem *packet);
    std::vector<PacketSlot> packetSlots;
    int packetSlotShift = 64;
    quint32 packetSlotStamp = 0;
    std::vector<const RenderItem *> slotPackets;
    std::vector<quint32> slotCounts;
    std::vector<quint32> instanceSlots;
    // Texture key and slot; a texture's first slot and its run in them.
    std::vector<std::pair<quint64, quint32>> slotTextures;
    std::vector<std::array<quint32, 3>> textureRuns;
    // orderBackToFront's: the distance negated and the index.
    std::vector<std::pair<float, quint32>> distanceOrder;
    std::vector<RenderItem*> ownedItems;
    quint32 nextOrder = 0;
};

#endif /* QUEUERENDERER_H */
