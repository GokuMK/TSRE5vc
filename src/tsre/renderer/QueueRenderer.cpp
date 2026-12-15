/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/renderer/QueueRenderer.h>
#include <tsre/math3d/GLMatrix.h>
#include <tsre/renderer/RenderItem.h>
#include <tsre/renderer/RenderStats.h>
#include <QDebug>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <iterator>

quint64 QueueRenderer::textureKey(const RenderItem *item){
    if(item->material.textureId >= 0)
        return (quint64(1) << 32) | quint32(item->material.textureId);
    return item->material.textureObject;
}

bool QueueRenderer::hasMesh(const RenderItem *item){
    return item->mesh.handle.valid();
}

quint32 QueueRenderer::captureMatrix(const float *matrix){
    // An object's packets come one after another under its matrix: they
    // share one copy (59,000 instances, 6,000 objects at Prudnik's freight
    // station).
    if(capturedAny && std::memcmp(instanceMatrix(lastCaptured), matrix, 16 * sizeof(float)) == 0)
        return lastCaptured;
    lastCaptured = static_cast<quint32>(instanceMatrices.size() / 16);
    capturedAny = true;
    instanceMatrices.insert(instanceMatrices.end(), matrix, matrix + 16);
    return lastCaptured;
}

bool QueueRenderer::drawsCopies() const{
    static const bool enabled = qEnvironmentVariable("TSRE_SHAPE_COPIES", "1") != "0";
    return enabled;
}

quint32 QueueRenderer::captureCopies(const RenderItem *packet, quint32 matrix){
    const int count = packet->copies.count();
    if(count == 0)
        return 0;
    CopySet set;
    set.matrix = static_cast<quint32>(instanceMatrices.size() / 16);
    set.sphere = static_cast<quint32>(copySpheres.size() / 4);
    set.count = static_cast<quint32>(count);
    const float scale = capturedScale(matrix);
    instanceMatrices.resize(instanceMatrices.size() + size_t(count) * 16);
    copySpheres.resize(copySpheres.size() + size_t(count) * 4);
    const float *object = instanceMatrix(matrix);
    float *full = instanceMatrices.data() + size_t(set.matrix) * 16;
    float *sphere = copySpheres.data() + size_t(set.sphere) * 4;
    const float *copyMatrices = packet->copies.matrices.constData();
    const float *copyBounds = packet->copies.spheres.constData();
    for(int k = 0; k < count; ++k){
        Mat4::multiply(full + k * 16, const_cast<float *>(object), const_cast<float *>(copyMatrices + k * 16));
        placeSphere(copyBounds + k * 4, copyBounds[k * 4 + 3], object, scale, sphere + k * 4);
    }
    copySets.push_back(set);
    return static_cast<quint32>(copySets.size());
}

const float *QueueRenderer::copyMatrix(const DrawCopy &draw) const{
    const DrawInstance &instance = *draw.instance;
    return instanceMatrix(instance.copies == 0 ? instance.matrix
                                               : copySets[instance.copies - 1].matrix + draw.copy);
}

const float *QueueRenderer::copySphere(const DrawCopy &draw) const{
    const DrawInstance &instance = *draw.instance;
    return instance.copies == 0 ? instance.sphere
            : copySpheres.data() + size_t(copySets[instance.copies - 1].sphere + draw.copy) * 4;
}

quint32 QueueRenderer::copyMotion(const DrawCopy &draw) const{
    const DrawInstance &instance = *draw.instance;
    if(instance.copies == 0)
        return instance.motion;
    const CopySet &set = copySets[instance.copies - 1];
    return set.motion == 0 ? 0 : set.motion + draw.copy;
}

const float *QueueRenderer::instanceMatrix(quint32 index) const{
    return instanceMatrices.data() + index * 16;
}

void QueueRenderer::beginMotionFrame(){
    ++motionFrame;
    motionPrevious.clear();
    // Objects gone (unloaded, out of view) a while: forgotten.
    if((motionFrame & 127) == 0)
        for(auto entry = motionEntries.begin(); entry != motionEntries.end();)
            entry = entry->second.frame + 2 < motionFrame ? motionEntries.erase(entry) : std::next(entry);
}

void QueueRenderer::shiftMotion(float dx, float dz){
    // Last frame's (not yet taken this frame).
    for(auto &entry : motionEntries)
        if(entry.second.frame + 1 == motionFrame)
            for(std::array<float, 16> &matrix : entry.second.now){
                matrix[12] += dx;
                matrix[14] += dz;
            }
}

quint32 QueueRenderer::motionOf(const RenderItem *packet, const float *matrix){
    if(!animated || motionOwner == nullptr || !tracksMotion())
        return 0;
    MotionEntry &entry = motionEntries[MotionKey{motionOwner, motionPart, packet, packet->msMatrix}];
    if(entry.frame != motionFrame){
        if(entry.frame + 1 == motionFrame)
            entry.before.swap(entry.now);
        else
            entry.before.clear();
        entry.now.clear();
        entry.frame = motionFrame;
    }
    const size_t occurrence = entry.now.size();
    entry.now.emplace_back();
    std::array<float, 16> &full = entry.now.back();
    if(packet->msMatrix != nullptr)
        Mat4::multiply(full.data(), const_cast<float *>(matrix), packet->msMatrix);
    else
        std::copy(matrix, matrix + 16, full.begin());
    // New this frame (its shape loaded, it came into view): still, not the
    // static world's motion.
    motionPrevious.push_back(occurrence < entry.before.size() ? entry.before[occurrence] : full);
    return quint32(motionPrevious.size());
}

Renderer::RenderPass QueueRenderer::routePass(const RenderItem *packet,
                                                SubmitOrder order) const{
    switch(currentLayer){
    case LAYER_SKY: return PASS_SKY;
    case LAYER_DISTANT: return PASS_DISTANT;
    case LAYER_OVERLAY: return PASS_OVERLAY;
    case LAYER_WATER: return PASS_WATER;
    case LAYER_UI: return PASS_UI;
    case LAYER_SCENE: break;
    }
    if(packet->material.surface == RenderItem::SURFACE_TERRAIN)
        return PASS_TERRAIN;
    if(packet->pbr.enabled && packet->pbr.transmission > 0.0f)
        return PASS_TRANSMISSION;
    // Ordered blended layers after the alpha-tested pass's other draws
    // (Material::blendInOrder).
    if(order == SUBMIT_ORDERED)
        return packet->material.blendInOrder ? PASS_ALPHA_TEST : PASS_OPAQUE;
    const unsigned char surface = packet->drawSurface();
    if(surface == RenderItem::SURFACE_ALPHA_TEST)
        return PASS_ALPHA_TEST;
    if(surface == RenderItem::SURFACE_BLENDED)
        return PASS_BLENDED;
    return PASS_OPAQUE;
}

bool QueueRenderer::castsShadow(const RenderItem *packet) const{
    if(!shadowCasting)
        return false;
    if(currentLayer != LAYER_SCENE && currentLayer != LAYER_OVERLAY)
        return false;
    if(packet->material.surface == RenderItem::SURFACE_TERRAIN || packet->material.decal)
        return false;
    if(packet->mesh.layout != RenderItem::VNT && packet->mesh.layout != RenderItem::VNTA
            && packet->mesh.layout != RenderItem::PBR && packet->mesh.layout != RenderItem::PBR_SKINNED)
        return false;
    return packet->mesh.primitive == RenderItem::PRIMITIVE_TRIANGLES;
}

// Position of the packet origin in submission space.
void QueueRenderer::instanceOrigin(const DrawInstance &instance, float *origin) const{
    const float *matrix = instanceMatrix(instance.matrix);
    const float *ms = instance.packet->msMatrix;
    const float local[3] = {ms ? ms[12] : 0.0f, ms ? ms[13] : 0.0f, ms ? ms[14] : 0.0f};
    for(int i = 0; i < 3; ++i)
        origin[i] = matrix[i] * local[0] + matrix[4 + i] * local[1]
                + matrix[8 + i] * local[2] + matrix[12 + i];
}

float QueueRenderer::matrixScale(const float *m){
    float scale = 0.0f;
    for(int column = 0; column < 3; ++column){
        const float *axis = m + column * 4;
        scale = std::max(scale, axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
    }
    return std::sqrt(scale);
}

void QueueRenderer::sphereOf(const RenderItem *packet, const float *m, float scale, float *sphere){
    const RenderItem::Bounds &bounds = packet->bounds;
    if(!bounds.valid()){
        sphere[3] = -1.0f;
        return;
    }
    placeSphere(bounds.center, bounds.radius, m, scale, sphere);
}

void QueueRenderer::placeSphere(const float *center, float radius, const float *m, float scale, float *sphere){
    for(int i = 0; i < 3; ++i)
        sphere[i] = m[i] * center[0] + m[4 + i] * center[1] + m[8 + i] * center[2] + m[12 + i];
    sphere[3] = radius * scale;
}

float QueueRenderer::capturedScale(quint32 index){
    // The matrix's scale once for the packets sharing it (captureMatrix).
    if(index != scaleMatrix || instanceMatrices.size() < size_t(index + 1) * 16 || !scaleValid){
        scaleMatrix = index;
        scaleValid = true;
        capturedMatrixScale = matrixScale(instanceMatrix(index));
    }
    return capturedMatrixScale;
}

void QueueRenderer::visibleBounds(RenderPass pass, const float *viewProjection,
                                    std::vector<float> &spheres) const{
    spheres.clear();
    const Frustum frustum = frustumOf(viewProjection);
    std::vector<DrawCopy> draws;
    for(const std::vector<DrawInstance> *list : {&passes[pass].ordered, &passes[pass].grouped})
        for(const DrawInstance &instance : *list)
            takeCopies(instance, draws, [&](const float *sphere){
                return sphere[3] >= 0.0f && intersects(frustum, sphere, sphere[3]);
            });
    for(const DrawCopy &draw : draws){
        const float *sphere = copySphere(draw);
        spheres.insert(spheres.end(), sphere, sphere + 4);
    }
}

void QueueRenderer::queuedTextures(std::vector<int> &ids) const{
    ids.clear();
    for(const PassQueue &pass : passes)
        for(const std::vector<DrawInstance> *list : {&pass.ordered, &pass.grouped})
            for(const DrawInstance &instance : *list){
                const RenderItem *packet = instance.packet;
                ids.push_back(packet->material.textureId);
                ids.push_back(packet->material.nightTextureId);
                if(packet->pbr.enabled)
                    ids.insert(ids.end(), std::begin(packet->pbr.textures), std::end(packet->pbr.textures));
            }
    ids.erase(std::remove_if(ids.begin(), ids.end(), [](int id){ return id < 0; }), ids.end());
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
}

bool QueueRenderer::drawsBlended(const RenderItem *packet){
    return packet->drawSurface() == RenderItem::SURFACE_BLENDED;
}

bool QueueRenderer::sphereVisible(const RenderItem *packet, const float *sphere, const Frustum &frustum) const{
    if(sphere[3] < 0.0f)
        return true;
    bool inside = !frustum.enabled || intersects(frustum, sphere, sphere[3]);
    if(inside && viewLimitsEnabled)
        inside = withinLimits(packet, sphere, sphere[3]);
    if(inside)
        return true;
    if(RenderStats::inFrame())
        RenderStats::current().culledInstances++;
    return false;
}

bool QueueRenderer::withinViewLimits(const DrawInstance &instance) const{
    if(!drawnInView(instance))
        return false;
    if(!viewLimitsEnabled || instance.sphere[3] < 0.0f)
        return true;
    return withinLimits(instance.packet, instance.sphere, instance.sphere[3]);
}

bool QueueRenderer::withinLimits(const RenderItem *packet, const float *center, float radius) const{
    const bool terrain = packet->material.surface == RenderItem::SURFACE_TERRAIN;
    if(terrain && viewLimits.terrainMaxDistance <= 0.0f)
        return true;
    float distance = 0.0f;
    for(int i = 0; i < 3; ++i)
        distance += (center[i] - viewPosition[i]) * (center[i] - viewPosition[i]);
    distance = std::sqrt(distance);
    if(terrain)
        return distance - radius <= viewLimits.terrainMaxDistance;
    return distance - radius <= viewLimits.maxDistance && radius >= viewLimits.minAngularRadius * distance;
}

// Vegetation (RenderItem::Material::vegetation) only on route scenery that
// does not animate (task 48, the user, 2026-11-17). Trains' parts with
// MSTS's cruciform light materials (-9, -10: the ET22's and EN57s' mirrors)
// are not trees: they redrew vegetation's maps every frame such a train was
// near (Prudnik), skipped the sky enclosure under a hall's roof and took
// vegetation's lighter share of its shadows. An animated tree would need
// vegetation maps drawn every frame. A stop-gap until vegetation's shadows
// become transmission shadows, which moving things cast too: lift it then.
static bool vegetationInstance(const RenderItem *packet, bool animated, RenderQueue::Layer layer){
    return packet->material.vegetation && !animated && layer == RenderQueue::LAYER_SCENE;
}

void QueueRenderer::queueInstance(RenderItem *packet, const float *matrix,
                                    quint32 selectionId, SubmitOrder order, bool owned){
    if(lampOnly){
        // A car's stand-in for the lamps' tiles (task 46 A).
        if(owned || !hasMesh(packet) || !castsShadow(packet))
            return;
        DrawInstance instance;
        instance.packet = packet;
        instance.matrix = captureMatrix(matrix);
        sphereOf(packet, matrix, capturedScale(instance.matrix), instance.sphere);
        instance.copies = captureCopies(packet, instance.matrix);
        instance.order = nextOrder++;
        instance.category = RenderStats::category();
        instance.castsShadow = true;
        instance.dynamicShadow = true;
        instance.lampStatic = false;
        instance.lampOwner = currentLampOwner;
        lampOnlyInstances.push_back(instance);
        return;
    }
    if(shadowOnly){
        // A stand-in for the shadow maps only: nothing to draw without a
        // casting mesh.
        if(owned || !hasMesh(packet) || !castsShadow(packet))
            return;
        DrawInstance instance;
        instance.packet = packet;
        instance.matrix = captureMatrix(matrix);
        sphereOf(packet, matrix, capturedScale(instance.matrix), instance.sphere);
        instance.copies = captureCopies(packet, instance.matrix);
        instance.order = nextOrder++;
        instance.category = RenderStats::category();
        instance.castsShadow = true;
        instance.dynamicShadow = shadowDynamic || (animated && !currentLampStatic);
        instance.lampStatic = !instance.dynamicShadow || currentLampStatic;
        instance.lampOwner = currentLampOwner;
        instance.lampMoving = currentLampMoving && instance.dynamicShadow && !instance.lampStatic
                && currentLampOwner == nullptr;
        lampMovingQueued += instance.lampMoving ? 1 : 0;
        instance.vegetation = vegetationInstance(packet, animated, currentLayer);
        shadowOnlyInstances.push_back(instance);
        queuedPackets++;
        if(RenderStats::inFrame())
            RenderStats::current().groupedInstances++;
        return;
    }
    const RenderPass pass = routePass(packet, order);
    DrawInstance instance;
    instance.packet = packet;
    instance.matrix = captureMatrix(matrix);
    sphereOf(packet, matrix, capturedScale(instance.matrix), instance.sphere);
    instance.copies = captureCopies(packet, instance.matrix);
    instance.selectionId = selectionId != 0 ? selectionId : packet->selectionId;
    instance.order = nextOrder++;
    instance.category = RenderStats::category();
    instance.owned = owned;
    instance.castsShadow = castsShadow(packet);
    // Overlays (markers) and frame items change from frame to frame, and
    // what animates (trains, signals); a train standing a while
    // (setLampStatic) goes into the sun's cached maps too (task 48).
    instance.dynamicShadow = shadowDynamic || (animated && !currentLampStatic) || owned
            || currentLayer != LAYER_SCENE;
    instance.vegetation = vegetationInstance(packet, animated, currentLayer);
    instance.lampStatic = !instance.dynamicShadow || (currentLampStatic && !owned && currentLayer == LAYER_SCENE);
    instance.lampOwner = currentLampOwner;
    instance.lampMoving = currentLampMoving && instance.castsShadow && !instance.lampStatic && !owned
            && currentLampOwner == nullptr && currentLayer == LAYER_SCENE;
    lampMovingQueued += instance.lampMoving ? 1 : 0;
    instance.animated = animated;
    if(!owned && instance.copies == 0)
        instance.motion = motionOf(packet, instanceMatrix(instance.matrix));
    else if(!owned){
        // One after another, so their indices follow the first's.
        CopySet &set = copySets[instance.copies - 1];
        for(quint32 copy = 0; copy < set.count; ++copy){
            const quint32 motion = motionOf(packet, instanceMatrix(set.matrix + copy));
            if(copy == 0)
                set.motion = motion;
        }
        instance.motion = set.motion;
    }
    instance.lightReach = currentLightReach;
    instance.lightsShown = currentLightsShown;
    instance.lightsOn = currentLightsOn;
    instance.viewerInside = currentViewerInside;
    instance.cellBaked = currentCellBaked;
    instance.viewsOnly = currentViewsOnly;
    instance.blendedOnly = currentBlendedOnly;
    if(currentViewsOnly)
        instance.castsShadow = false;
    if((pass == PASS_BLENDED || pass == PASS_TRANSMISSION) && order == SUBMIT_GROUPED){
        // Distance from the camera to the packet origin, for back-to-front order.
        float origin[3];
        instanceOrigin(instance, origin);
        float distance = 0.0f;
        for(int i = 0; i < 3; ++i)
            distance += (origin[i] - viewPosition[i]) * (origin[i] - viewPosition[i]);
        // Sorted farther (RenderQueue::setBlendedBehind).
        if(currentBlendedBehind > 0.0f){
            const float behind = std::sqrt(distance) + currentBlendedBehind;
            distance = behind * behind;
        }
        instance.distance = distance;
    }
    if(order == SUBMIT_ORDERED)
        passes[pass].ordered.push_back(instance);
    else
        passes[pass].grouped.push_back(instance);
    if(!owned)
        queuedPackets++;
    if(RenderStats::inFrame()){
        if(owned)
            RenderStats::current().queuedItems++;
        else
            RenderStats::current().groupedInstances++;
        RenderStats::current().categories[instance.category].items++;
    }
}

void QueueRenderer::submitFrameItem(RenderItem* r){
    submitOwned(r, SUBMIT_ORDERED);
}

void QueueRenderer::submitFrameItemGrouped(RenderItem* r){
    submitOwned(r, SUBMIT_GROUPED);
}

void QueueRenderer::submitOwned(RenderItem* r, SubmitOrder order){
    if(r == NULL)
        return;
    RenderItem *queuedItem = r;
    if(r->shared){
        queuedItem = new RenderItem(*r);
        queuedItem->shared = false;
    }
    ownedItems.push_back(queuedItem);
    queueInstance(queuedItem, mvMatrix, queuedItem->selectionId, order, true);
}

void QueueRenderer::submit(RenderItem *packet, quint32 selectionId, SubmitOrder order){
    if(packet != NULL)
        queueInstance(packet, mvMatrix, selectionId, order, false);
}

void QueueRenderer::submit(const QVector<RenderItem*> &items, quint32 selectionId){
    for(RenderItem *packet : items){
        if(packet != NULL)
            queueInstance(packet, mvMatrix, selectionId, SUBMIT_GROUPED, false);
    }
}

namespace {

// An address's entry in a table of 2^(64 - shift) entries (Fibonacci
// hashing: the product's top bits).
size_t slotIndex(const void *address, int shift){
    return size_t((quint64(quintptr(address)) * 0x9E3779B97F4A7C15ull) >> shift);
}

}

quint32 QueueRenderer::packetSlotOf(const RenderItem *packet){
    if(slotPackets.size() * 2 >= packetSlots.size()){
        // Half full: twice the entries, this walk's packets in them again.
        const size_t size = std::max<size_t>(1024, packetSlots.size() * 2);
        packetSlots.assign(size, PacketSlot());
        packetSlotShift = 64;
        for(size_t rest = size; rest > 1; rest >>= 1)
            packetSlotShift--;
        packetSlotStamp = 1;
        for(size_t slot = 0; slot < slotPackets.size(); ++slot){
            size_t i = slotIndex(slotPackets[slot], packetSlotShift);
            while(packetSlots[i].stamp == packetSlotStamp)
                i = (i + 1) & (size - 1);
            packetSlots[i] = PacketSlot{slotPackets[slot], packetSlotStamp, quint32(slot)};
        }
    }
    const size_t mask = packetSlots.size() - 1;
    for(size_t i = slotIndex(packet, packetSlotShift);; i = (i + 1) & mask){
        PacketSlot &entry = packetSlots[i];
        if(entry.stamp != packetSlotStamp){
            entry = PacketSlot{packet, packetSlotStamp, quint32(slotPackets.size())};
            slotPackets.push_back(packet);
            slotCounts.push_back(0);
            return entry.slot;
        }
        if(entry.packet == packet)
            return entry.slot;
    }
}

// The order is stable across runs, unlike ordering by pointer or hash.
void QueueRenderer::orderByTexture(const std::vector<DrawInstance> &instances, std::vector<quint32> &order){
    const size_t count = instances.size();
    order.resize(count);
    if(!groupByTexture || count < 2){
        for(size_t i = 0; i < count; ++i)
            order[i] = static_cast<quint32>(i);
        return;
    }
    // The packets by their first submission, a slot each.
    if(++packetSlotStamp == 0){
        std::fill(packetSlots.begin(), packetSlots.end(), PacketSlot());
        packetSlotStamp = 1;
    }
    slotPackets.clear();
    slotCounts.clear();
    instanceSlots.resize(count);
    for(size_t i = 0; i < count; ++i){
        const quint32 slot = packetSlotOf(instances[i].packet);
        instanceSlots[i] = slot;
        slotCounts[slot]++;
    }
    // Their textures by their first packet: the slots by texture, then each
    // texture's run of them by its first slot.
    const size_t packets = slotPackets.size();
    slotTextures.resize(packets);
    for(size_t slot = 0; slot < packets; ++slot)
        slotTextures[slot] = {textureKey(slotPackets[slot]), static_cast<quint32>(slot)};
    std::sort(slotTextures.begin(), slotTextures.end());
    textureRuns.clear();
    for(size_t i = 0; i < packets; ){
        size_t j = i + 1;
        while(j < packets && slotTextures[j].first == slotTextures[i].first)
            ++j;
        textureRuns.push_back({slotTextures[i].second, static_cast<quint32>(i), static_cast<quint32>(j)});
        i = j;
    }
    std::sort(textureRuns.begin(), textureRuns.end());
    // Each slot's first place, its instances from there in submission order.
    quint32 place = 0;
    for(const std::array<quint32, 3> &run : textureRuns)
        for(quint32 k = run[1]; k < run[2]; ++k){
            quint32 &counted = slotCounts[slotTextures[k].second];
            const quint32 instancesOfSlot = counted;
            counted = place;
            place += instancesOfSlot;
        }
    for(size_t i = 0; i < count; ++i)
        order[slotCounts[instanceSlots[i]]++] = static_cast<quint32>(i);
}

bool QueueRenderer::opaqueTexelsIn(int pass, bool enabled){
    bool take = false;
    if(pass == PASS_ALPHA_TEST){
        take = enabled;
        opaqueTexelsDrawn = take;
    } else if(pass == PASS_BLENDED){
        take = enabled && !opaqueTexelsDrawn;
        opaqueTexelsDrawn = false;
    }
    twoPartBlended.clear();
    if(!take)
        return false;
    for(const DrawInstance &instance : passes[PASS_BLENDED].grouped)
        if(instance.packet->blendsInTwoParts())
            twoPartBlended.push_back(instance);
    orderByTexture(twoPartBlended, twoPartOrder);
    return !twoPartBlended.empty();
}

bool QueueRenderer::blendedInTwo(){
    static const bool enabled = qEnvironmentVariable("TSRE_BLENDED_IN_TWO", "1") != "0";
    return enabled;
}

int QueueRenderer::texelsOf(const RenderItem *packet) const{
    return blendedTexels != TEXELS_ALL && packet->blendsInTwoParts() ? blendedTexels : TEXELS_ALL;
}

QueueRenderer::PbrAlpha QueueRenderer::pbrAlphaOf(const RenderItem *packet) const{
    // The shaders' BlendedOpaqueAlpha and BlendedTranslucentAlpha.
    constexpr float OpaqueAlpha = 250.0f / 255.0f;
    constexpr float TranslucentAlpha = 4.0f / 255.0f;
    const RenderItem::Pbr &p = packet->pbr;
    switch(texelsOf(packet)){
    case TEXELS_OPAQUE:
        return {OpaqueAlpha, 2.0f, false};
    case TEXELS_TRANSLUCENT:
        return {std::min(p.alphaCutoff, TranslucentAlpha), std::min(p.alphaKeepBelow, OpaqueAlpha),
                p.blend};
    default:
        return {p.alphaCutoff, p.alphaKeepBelow, p.blend};
    }
}

void QueueRenderer::orderBackToFront(const std::vector<DrawInstance> &instances, std::vector<quint32> &order){
    const size_t count = instances.size();
    distanceOrder.resize(count);
    for(size_t i = 0; i < count; ++i)
        distanceOrder[i] = {-instances[i].distance, static_cast<quint32>(i)};
    std::sort(distanceOrder.begin(), distanceOrder.end());
    order.resize(count);
    for(size_t i = 0; i < count; ++i)
        order[i] = distanceOrder[i].second;
}

const std::vector<quint32> &QueueRenderer::groupedOrder(int pass){
    PassQueue &queue = passes[pass];
    if(queue.orderSize != queue.grouped.size() || queue.orderByTexture != groupByTexture){
        if(pass == PASS_BLENDED || pass == PASS_TRANSMISSION)
            orderBackToFront(queue.grouped, queue.order);
        else
            orderByTexture(queue.grouped, queue.order);
        queue.orderSize = queue.grouped.size();
        queue.orderByTexture = groupByTexture;
    }
    return queue.order;
}

void QueueRenderer::consumePass(PassQueue &queue){
    for(const std::vector<DrawInstance> *list : {&queue.ordered, &queue.grouped})
        for(const DrawInstance &instance : *list)
            if(!instance.owned)
                queuedPackets--;
    queue.ordered.clear();
    queue.grouped.clear();
    queue.orderSize = size_t(-1);
}

void QueueRenderer::clearQueues(){
    for(PassQueue &queue : passes)
        consumePass(queue);
    queuedPackets -= static_cast<int>(shadowOnlyInstances.size());
    shadowOnlyInstances.clear();
    lampOnlyInstances.clear();
    lampMovingQueued = 0;
    for(RenderItem *item : ownedItems)
        delete item;
    ownedItems.clear();
    instanceMatrices.clear();
    capturedAny = false;
    copySets.clear();
    copySpheres.clear();
    scaleValid = false;
    nextOrder = 0;
}

void QueueRenderer::resetFrame(){
    clearQueues();
    Renderer::resetFrame();
}

void QueueRenderer::planGroups(const std::vector<DrawInstance> &instances, const std::vector<quint32> &order){
    groupPlans.clear();
    instanceUpload.clear();
    plannedInstances.clear();
    int rows = 0;
    for(size_t i = 0; i < order.size(); ){
        const size_t run = i;
        RenderItem *item = instances[order[i]].packet;
        while(i < order.size() && instances[order[i]].packet == item)
            ++i;
        if(!hasMesh(item))
            continue;
        GroupPlan plan;
        plan.begin = plannedInstances.size();
        bool oneSelection = true;
        quint32 selection = 0;
        for(size_t k = run; k < i; ++k){
            const DrawInstance &instance = instances[order[k]];
            if(!drawnInView(instance))
                continue;
            const size_t before = plannedInstances.size();
            takeCopies(instance, plannedInstances, [&](const float *sphere){
                return sphereVisible(item, sphere, cullFrustum);
            });
            if(plannedInstances.size() == before)
                continue;
            if(before == plan.begin)
                selection = instance.selectionId;
            else if(instance.selectionId != selection)
                oneSelection = false;
        }
        plan.end = plannedInstances.size();
        plan.visible = static_cast<int>(plan.end - plan.begin);
        if(plan.visible == 0)
            continue;
        if(plan.visible >= 2 && oneSelection && instanceRowsFit(rows, plan.visible)){
            plan.base = rows;
            rows += plan.visible;
            if(instanceRowsCopied)
                for(size_t k = plan.begin; k < plan.end; ++k){
                    const float *m = copyMatrix(plannedInstances[k]);
                    instanceUpload.insert(instanceUpload.end(), m, m + 16);
                }
        }
        groupPlans.push_back(plan);
    }
}

void QueueRenderer::gatherLights(std::vector<LightGrid::Light> &lights, float exposure,
                                 float emissiveGain, bool emittersOnly, float signalGain, float rangeGain,
                                 bool carsOnly) const{
    lights.clear();
    for(const PassQueue &queue : passes){
        for(const std::vector<DrawInstance> *list : {&queue.ordered, &queue.grouped}){
            for(const DrawInstance &instance : *list){
                const RenderItem *packet = instance.packet;
                // Moving: on something moving, a train not standing (a standing
                // train's lamps keep cached maps, as a static consist's).
                const bool moving = instance.dynamicShadow && !instance.lampStatic;
                if(packet == nullptr || packet->lights.isEmpty() || (carsOnly && instance.lampOwner == nullptr))
                    continue;
                // Its object past its shape's last level, drawn on without
                // its lights (task shapes 16, MeshOnly): their glows stay.
                if(!emittersOnly && !instance.lightsShown)
                    continue;
                // Its object's lights off (its light schedule, task renderer
                // 46): its glowing surfaces' lights too, and no glows.
                if(!instance.lightsOn)
                    continue;
                const int copies = copyCount(instance);
                for(int copy = 0; copy < copies; ++copy){
                    // Model space to submission space.
                    float transform[16];
                    const float *matrix = copyMatrix({&instance, quint32(copy)});
                    if(packet->msMatrix != nullptr)
                        Mat4::multiply(transform, const_cast<float *>(matrix), packet->msMatrix);
                    else
                        std::copy(matrix, matrix + 16, transform);
                    for(const RenderItem::Light &source : packet->lights){
                        if(emittersOnly && !source.emissive)
                            continue;
                        // An ambient fill: only from inside its car (task
                        // renderer 46 C).
                        if(source.ambient && (emittersOnly || !instance.viewerInside))
                            continue;
                        if(source.signal && !emittersOnly)
                            continue;
                        LightGrid::Light light;
                        const float *p = source.position;
                        const float *d = source.direction;
                        float length = 0.0f;
                        for(int row = 0; row < 3; ++row){
                            light.position[row] = transform[row] * p[0] + transform[4 + row] * p[1]
                                    + transform[8 + row] * p[2] + transform[12 + row];
                            light.direction[row] = transform[row] * d[0] + transform[4 + row] * d[1]
                                    + transform[8 + row] * d[2];
                            length += light.direction[row] * light.direction[row];
                        }
                        // Farther from the camera than its view distance
                        // (task shapes 16).
                        if(source.viewDistance > 0.0f){
                            float squared = 0.0f;
                            for(int row = 0; row < 3; ++row)
                                squared += (light.position[row] - viewPosition[row])
                                        * (light.position[row] - viewPosition[row]);
                            if(squared > source.viewDistance * source.viewDistance)
                                continue;
                        }
                        length = std::sqrt(length);
                        for(float &component : light.direction)
                            component = length > 0.0f ? component / length : 0.0f;
                        // Scaled shapes scale their emitters.
                        const float scale = std::sqrt(transform[0] * transform[0] + transform[1] * transform[1]
                                                      + transform[2] * transform[2]);
                        const float gain = !source.emissive ? exposure
                                : (source.signal ? signalGain : emissiveGain) * scale * scale;
                        for(int c = 0; c < 3; ++c)
                            light.color[c] = source.color[c] * source.intensity * gain;
                        light.radius = source.radius * scale;
                        light.signal = source.signal;
                        light.emissive = source.emissive;
                        light.moving = moving;
                        light.owner = instance.lampOwner;
                        light.shadows = source.shadows;
                        light.ambient = source.ambient;
                        // Which light of its object it is, whatever its place
                        // now (a car's own lamp's map, task renderer 46 C).
                        const float identity[7] = {p[0], p[1], p[2], d[0], d[1], d[2], float(source.type)};
                        light.source = quint64(qHashBits(identity, sizeof(identity), 0x6a09e667U)) | 1u;
                        const float brightness = std::max({light.color[0], light.color[1], light.color[2]}) * rangeGain;
                        // Up to the default reach, or the reach its object asks
                        // for; the asset's own range can only shorten it.
                        const float reach = LightGrid::rangeFor(brightness, light.radius,
                                instance.lightReach > 0.0f ? std::min(instance.lightReach, LightGrid::MaxReach)
                                                           : LightGrid::DefaultReach);
                        light.range = source.range > 0.0f ? std::min(source.range * scale, reach) : reach;
                        light.spot = source.type == RenderItem::Light::SPOT;
                        light.cosInner = std::cos(source.innerCone);
                        light.cosOuter = std::cos(source.outerCone);
                        if(light.range > 0.0f || emittersOnly)
                            lights.push_back(light);
                    }
                }
            }
        }
    }
}

void QueueRenderer::traceLampCasters(const std::vector<LightGrid::Light> &lights, const float *eye) const{
    // The lamps (not signals) by their distance from the eye.
    std::vector<const LightGrid::Light *> lamps;
    for(const LightGrid::Light &light : lights)
        if(!light.signal && light.range > 0.0f)
            lamps.push_back(&light);
    auto distance2 = [&](const float *p){
        float d = 0.0f;
        for(int k = 0; k < 3; ++k)
            d += (p[k] - eye[k]) * (p[k] - eye[k]);
        return d;
    };
    std::sort(lamps.begin(), lamps.end(), [&](const LightGrid::Light *a, const LightGrid::Light *b){
        return distance2(a->position) < distance2(b->position);
    });
    // The casters with bounds, static and moving.
    std::vector<DrawCopy> statics, moving;
    for(const PassQueue &pass : passes)
        for(const std::vector<DrawInstance> *list : {&pass.ordered, &pass.grouped})
            for(const DrawInstance &instance : *list)
                if(instance.castsShadow && hasMesh(instance.packet) && instance.sphere[3] >= 0.0f)
                    takeCopies(instance, instance.dynamicShadow ? moving : statics, [](const float *){ return true; });
    auto triangles = [](const DrawCopy &draw){
        const RenderItem::Mesh &mesh = draw.instance->packet->mesh;
        return mesh.primitive == RenderItem::PRIMITIVE_TRIANGLES ? qint64(mesh.count / 3) : qint64(0);
    };
    auto reaches = [this](const LightGrid::Light &light, const DrawCopy &draw){
        const float *sphere = copySphere(draw);
        float d = 0.0f;
        for(int k = 0; k < 3; ++k)
            d += (sphere[k] - light.position[k]) * (sphere[k] - light.position[k]);
        const float r = light.range + sphere[3];
        return d <= r * r;
    };
    // Each of the nearest lamps' static casters.
    std::vector<int> casters;
    std::vector<qint64> tris;
    const size_t traced = std::min<size_t>(lamps.size(), 64);
    for(size_t i = 0; i < traced; ++i){
        int count = 0;
        qint64 sum = 0;
        for(const DrawCopy &draw : statics)
            if(reaches(*lamps[i], draw)){
                ++count;
                sum += triangles(draw);
            }
        casters.push_back(count);
        tris.push_back(sum);
    }
    auto summary = [](std::vector<qint64> values){
        if(values.empty())
            return QString("none");
        std::sort(values.begin(), values.end());
        return QString("median %1 max %2").arg(values[values.size() / 2]).arg(values.back());
    };
    std::vector<qint64> casterCounts(casters.begin(), casters.end());
    QStringList totals;
    for(size_t k : {size_t(8), size_t(16), size_t(32), size_t(64)}){
        if(k > traced)
            break;
        qint64 c = 0, t = 0;
        for(size_t i = 0; i < k; ++i){
            c += casters[i];
            t += tris[i];
        }
        totals << QString("%1 lamps: %2 casters %3 triangles (nearest %4 m away, farthest %5 m)").arg(k).arg(c).arg(t)
                .arg(std::sqrt(distance2(lamps[0]->position)), 0, 'f', 0)
                .arg(std::sqrt(distance2(lamps[k - 1]->position)), 0, 'f', 0);
    }
    qInfo().noquote() << "lamp-shadow trace:" << lamps.size() << "lamps," << statics.size() << "static casters,"
                      << moving.size() << "moving; a near lamp's static casters" << summary(casterCounts)
                      << "triangles" << summary(tris) << "|" << totals.join("; ");
    // The lamps reaching each moving caster near the eye (a train's parts).
    std::vector<qint64> reaching;
    for(const DrawCopy &draw : moving){
        if(distance2(copySphere(draw)) > 300.0f * 300.0f)
            continue;
        qint64 count = 0;
        for(const LightGrid::Light *lamp : lamps)
            if(reaches(*lamp, draw))
                ++count;
        reaching.push_back(count);
    }
    qInfo().noquote() << "lamp-shadow trace:" << reaching.size() << "moving casters within 300 m; lamps reaching one"
                      << summary(reaching);
}

void QueueRenderer::planShadowCasters(float range, const float *viewProjection, bool enclosure,
                                      float minRadius, ShadowCasters casters, ShadowSet set,
                                      const ShadowCover *cover){
    const Frustum lightFrustum = frustumOf(viewProjection);
    // The cover's clip space (task 48): a metre along each axis, the rows'
    // lengths.
    const float *coverMatrix = cover != nullptr && !enclosure ? cover->matrix : nullptr;
    float coverScale[3] = {};
    if(coverMatrix != nullptr)
        for(int axis = 0; axis < 3; ++axis)
            coverScale[axis] = std::sqrt(coverMatrix[axis] * coverMatrix[axis]
                                         + coverMatrix[4 + axis] * coverMatrix[4 + axis]
                                         + coverMatrix[8 + axis] * coverMatrix[8 + axis]);
    // A moving caster's shadow within the cover's ball: its bounds as a box
    // in the cover's clip space, swept along the reach, the box's farthest
    // corner inside.
    const auto covered = [&](const float *center, float radius){
        float farthest = 0.0f;
        for(int axis = 0; axis < 3; ++axis){
            const float c = coverMatrix[axis] * center[0] + coverMatrix[4 + axis] * center[1]
                    + coverMatrix[8 + axis] * center[2] + coverMatrix[12 + axis];
            const float pad = (radius + cover->margin) * coverScale[axis];
            const float low = std::min(c, c + cover->reach[axis]) - pad;
            const float high = std::max(c, c + cover->reach[axis]) + pad;
            const float out = std::max(std::fabs(low), std::fabs(high));
            farthest += out * out;
        }
        return farthest < 1.0f;
    };
    // Static casters still loading in reach, by their place (a shape's size
    // is not known before it loads): what a cached map misses.
    constexpr float WaitingReach = 100.0f;
    plannedShapesWaiting = 0;
    if(!enclosure && casters != CASTERS_DYNAMIC)
        for(const std::array<float, 3> &place : waitingShapes){
            const float dx = place[0] - viewPosition[0];
            const float dz = place[2] - viewPosition[2];
            const float reach = range + WaitingReach;
            if(dx * dx + dz * dz <= reach * reach)
                ++plannedShapesWaiting;
        }
    // Depth does not depend on draw order, so repeated packets draw instanced.
    shadowCasters.clear();
    const auto consider = [&](const DrawInstance &instance, bool terrain){
        if((!enclosure && !instance.castsShadow) || instance.viewsOnly || !hasMesh(instance.packet)
                || instance.packet->material.cell)
            return;
        // A cached map's static casters, or the moving ones on top (task 37).
        if((casters == CASTERS_STATIC && instance.dynamicShadow)
                || (casters == CASTERS_DYNAMIC && !instance.dynamicShadow))
            return;
        // The main maps or vegetation's own.
        if((set == SET_MAIN && instance.vegetation)
                || (set == SET_VEGETATION && !instance.vegetation))
            return;
        // Vegetation is never a roof (task 37), nor is what animates.
        if(enclosure && (instance.vegetation || instance.animated))
            return;
        if(!drawnInView(instance))
            return;
        takeCopies(instance, shadowCasters, [&](const float *sphere){
            // Measure the range to the bounds, so long meshes whose origin
            // is out of range still cast near the camera.
            float center[3] = {sphere[0], sphere[1], sphere[2]};
            const bool bounded = sphere[3] >= 0.0f;
            const float radius = bounded ? sphere[3] : 0.0f;
            if(!bounded)
                instanceOrigin(instance, center);
            const float dx = center[0] - viewPosition[0];
            const float dz = center[2] - viewPosition[2];
            const float reach = range + radius;
            if(dx * dx + dz * dz > reach * reach || !sphereVisible(instance.packet, sphere, lightFrustum))
                return false;
            // The far enclosure map: terrain and large objects only.
            if(!terrain && radius < minRadius)
                return false;
            // A moving caster the nearer map takes alone (task 48); one of
            // unknown size stays.
            return !(coverMatrix != nullptr && instance.dynamicShadow && bounded && covered(center, radius));
        });
    };
    for(int pass = 0; pass < PASS_COUNT; ++pass){
        // The enclosure maps: opaque, alpha-tested and blended surfaces, as
        // the shadow maps take them (thin roofs: CMK's hall); vegetation has
        // its own flag and stays out (above). Alpha-tested and blended roofs
        // were kept out for tree canopies before that flag (the user,
        // 2026-10-28).
        if(enclosure && pass != PASS_TERRAIN && pass != PASS_OPAQUE && pass != PASS_ALPHA_TEST
                && pass != PASS_BLENDED)
            continue;
        PassQueue &queue = passes[pass];
        for(const std::vector<DrawInstance> *list : {&queue.ordered, &queue.grouped})
            for(const DrawInstance &instance : *list)
                consider(instance, pass == PASS_TERRAIN);
    }
    // Stand-ins for the shadow maps (task 37); the enclosure takes the view's
    // meshes.
    if(!enclosure)
        for(const DrawInstance &instance : shadowOnlyInstances)
            consider(instance, false);
    groupShadowCasters();
}

quint64 QueueRenderer::standingSignature(float range) const{
    quint64 sum = 0;
    for(const ShadowObject &car : standingCars){
        const float dx = car.sphere[0] - viewPosition[0];
        const float dz = car.sphere[2] - viewPosition[2];
        const float reach = range + car.sphere[3];
        if(dx * dx + dz * dz <= reach * reach)
            sum += car.hash;
    }
    return sum;
}

int QueueRenderer::lampShapesWaiting(const float *centre, float range) const{
    // A shape's size is not known before it loads: by its place, with room.
    constexpr float WaitingReach = 50.0f;
    int waiting = 0;
    for(const std::array<float, 3> &place : waitingShapes){
        const float dx = place[0] - centre[0];
        const float dz = place[2] - centre[2];
        const float reach = range + WaitingReach;
        if(dx * dx + dz * dz <= reach * reach)
            ++waiting;
    }
    return waiting;
}

void QueueRenderer::planLampCasters(const float *centre, float range, const float *viewProjection,
                                    const std::vector<const DrawInstance *> *moving){
    const Frustum lightFrustum = frustumOf(viewProjection);
    plannedShapesWaiting = lampShapesWaiting(centre, range);
    shadowCasters.clear();
    const auto consider = [&](const DrawInstance &instance){
        if(!instance.castsShadow || !instance.lampStatic || !hasMesh(instance.packet) || instance.sphere[3] < 0.0f)
            return;
        takeReached(instance, centre, range, lightFrustum);
    };
    for(const PassQueue &pass : passes)
        for(const std::vector<DrawInstance> *list : {&pass.ordered, &pass.grouped})
            for(const DrawInstance &instance : *list)
                consider(instance);
    for(const DrawInstance &instance : shadowOnlyInstances)
        consider(instance);
    if(moving != nullptr)
        for(const DrawInstance *instance : *moving)
            takeReached(*instance, centre, range, lightFrustum);
    groupShadowCasters();
}

void QueueRenderer::takeReached(const DrawInstance &instance, const float *centre, float range,
                                const Frustum &lightFrustum){
    if(!drawnInView(instance))
        return;
    takeCopies(instance, shadowCasters, [&](const float *sphere){
        float d = 0.0f;
        for(int k = 0; k < 3; ++k)
            d += (sphere[k] - centre[k]) * (sphere[k] - centre[k]);
        const float reach = range + sphere[3];
        return d <= reach * reach && sphereVisible(instance.packet, sphere, lightFrustum);
    });
}

void QueueRenderer::gatherMovingCasters(std::vector<const DrawInstance *> &casters) const{
    casters.clear();
    if(lampMovingQueued == 0)
        return;
    const auto take = [&](const DrawInstance &instance){
        if(instance.lampMoving && instance.castsShadow && hasMesh(instance.packet) && instance.sphere[3] >= 0.0f)
            casters.push_back(&instance);
    };
    for(const PassQueue &pass : passes)
        for(const std::vector<DrawInstance> *list : {&pass.ordered, &pass.grouped})
            for(const DrawInstance &instance : *list)
                take(instance);
    for(const DrawInstance &instance : shadowOnlyInstances)
        take(instance);
}

void QueueRenderer::planGivenCasters(const std::vector<const DrawInstance *> &casters){
    plannedShapesWaiting = 0;
    shadowCasters.clear();
    for(const DrawInstance *instance : casters)
        takeCopies(*instance, shadowCasters, [](const float *){ return true; });
    groupShadowCasters();
}

void QueueRenderer::gatherCarCasters(std::vector<const DrawInstance *> &casters) const{
    casters.clear();
    QSet<const void *> standingIn;
    for(const DrawInstance &instance : lampOnlyInstances)
        if(instance.lampOwner != nullptr && hasMesh(instance.packet) && instance.sphere[3] >= 0.0f){
            casters.push_back(&instance);
            standingIn.insert(instance.lampOwner);
        }
    for(const PassQueue &pass : passes)
        for(const std::vector<DrawInstance> *list : {&pass.ordered, &pass.grouped})
            for(const DrawInstance &instance : *list)
                if(instance.castsShadow && !instance.lampStatic && instance.lampOwner != nullptr
                        && hasMesh(instance.packet) && instance.sphere[3] >= 0.0f
                        && !standingIn.contains(instance.lampOwner))
                    casters.push_back(&instance);
}

void QueueRenderer::planCarCasters(const std::vector<const DrawInstance *> &casters,
                                   const std::vector<const void *> &cars, const float *centre, float range,
                                   const float *viewProjection){
    const Frustum lightFrustum = frustumOf(viewProjection);
    shadowCasters.clear();
    for(const DrawInstance *instance : casters){
        if(std::find(cars.begin(), cars.end(), instance->lampOwner) == cars.end())
            continue;
        takeReached(*instance, centre, range, lightFrustum);
    }
    groupShadowCasters();
}

void QueueRenderer::planOwnCasters(const void *car, const float *centre, float range, const float *viewProjection){
    const Frustum lightFrustum = frustumOf(viewProjection);
    plannedShapesWaiting = 0;
    shadowCasters.clear();
    for(const PassQueue &pass : passes)
        for(const std::vector<DrawInstance> *list : {&pass.ordered, &pass.grouped})
            for(const DrawInstance &instance : *list){
                if(instance.lampOwner != car || !instance.castsShadow || !hasMesh(instance.packet)
                        || instance.sphere[3] < 0.0f)
                    continue;
                takeReached(instance, centre, range, lightFrustum);
            }
    groupShadowCasters();
}

void QueueRenderer::planTrainCasters(const std::vector<const void *> &cars, bool own, float range,
                                     const float *viewProjection){
    const Frustum lightFrustum = frustumOf(viewProjection);
    plannedShapesWaiting = 0;
    shadowCasters.clear();
    const auto consider = [&](const DrawInstance &instance){
        if(instance.lampOwner == nullptr || !instance.castsShadow || !hasMesh(instance.packet))
            return;
        const bool ours = std::find(cars.begin(), cars.end(), instance.lampOwner) != cars.end();
        // Another train's: only while it moves (standing, the static maps
        // hold it).
        if(ours != own || (!own && !instance.dynamicShadow) || !drawnInView(instance))
            return;
        takeCopies(instance, shadowCasters, [&](const float *sphere){
            float center[3] = {sphere[0], sphere[1], sphere[2]};
            if(sphere[3] < 0.0f)
                instanceOrigin(instance, center);
            const float dx = center[0] - viewPosition[0];
            const float dz = center[2] - viewPosition[2];
            const float reach = range + std::max(sphere[3], 0.0f);
            return dx * dx + dz * dz <= reach * reach && sphereVisible(instance.packet, sphere, lightFrustum);
        });
    };
    for(const PassQueue &pass : passes)
        for(const std::vector<DrawInstance> *list : {&pass.ordered, &pass.grouped})
            for(const DrawInstance &instance : *list)
                consider(instance);
    groupShadowCasters();
}

void QueueRenderer::groupShadowCasters(){
    std::stable_sort(shadowCasters.begin(), shadowCasters.end(),
                     [](const DrawCopy &a, const DrawCopy &b){
        return std::less<const RenderItem *>()(a.instance->packet, b.instance->packet);
    });
    groupPlans.clear();
    instanceUpload.clear();
    int rows = 0;
    for(size_t i = 0; i < shadowCasters.size(); ){
        GroupPlan plan;
        plan.begin = i;
        const RenderItem *packet = shadowCasters[i].instance->packet;
        while(i < shadowCasters.size() && shadowCasters[i].instance->packet == packet)
            ++i;
        plan.end = i;
        plan.visible = static_cast<int>(plan.end - plan.begin);
        if(plan.visible >= 2 && instanceRowsFit(rows, plan.visible)){
            plan.base = rows;
            rows += plan.visible;
            if(instanceRowsCopied)
                for(size_t k = plan.begin; k < plan.end; ++k){
                    const float *m = copyMatrix(shadowCasters[k]);
                    instanceUpload.insert(instanceUpload.end(), m, m + 16);
                }
        }
        groupPlans.push_back(plan);
    }
    // Opaque casters first (task renderer 49): drawn without the alpha
    // test's discard (RhiRenderer's opaque shadow programs), their depth
    // written early rejects the alpha-tested and blended casters' fragments
    // behind them (the ET22's cab map about 3.0 against 2.1 ms of the
    // Deck's GPU).
    // Each group keeps its instances' rows. TSRE_SHADOW_OPAQUE_FIRST=0: by
    // packet alone, as before.
    static const bool opaqueFirst = qEnvironmentVariable("TSRE_SHADOW_OPAQUE_FIRST") != "0";
    if(opaqueFirst)
        std::stable_partition(groupPlans.begin(), groupPlans.end(), [this](const GroupPlan &plan){
            return shadowCasters[plan.begin].instance->packet->drawSurface() == RenderItem::SURFACE_OPAQUE;
        });
}
