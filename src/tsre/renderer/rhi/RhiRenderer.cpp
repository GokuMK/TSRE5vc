/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include "RhiRenderer.h"
#include "RhiContext.h"
#include "RhiPassTimes.h"
#include "RhiProgram.h"
#include "RhiRenderSurface.h"
#include "RhiShaderSource.h"
#include "RhiTextures.h"
#include <tsre/renderer/UiDrawList.h>
#include <QDateTime>
#include <QDebug>
#include <QFloat16>
#include <QElapsedTimer>
#include <QSet>
#include <algorithm>
#include <cstring>
#include <limits>
#include <rhi/qshaderbaker.h>
#include <rhi/qshaderdescription.h>
#include <tsre/Game.h>
#include <settings/SettingsAccess.h>
#include "RhiAnisotropy.h"
#include <tsre/world/WorldCells.h>
#include <tsre/math3d/GLMatrix.h>
#include <tsre/ogl/GLUU.h>
#include <tsre/renderer/Mesh.h>
#include <tsre/renderer/RenderItem.h>
#include <tsre/renderer/FrameLog.h>
#include <tsre/renderer/MemoryLog.h>
#include <tsre/renderer/RenderStats.h>
#include <tsre/renderer/SelectionId.h>
#include <tsre/renderer/WaterWaves.h>
#include <tsre/shape/NightTextures.h>
#include <tsre/texture/TexLib.h>
#include <tsre/texture/Texture.h>

static QHash<QString, int> debugCounts;
static const bool traceDraws = qEnvironmentVariableIsSet("TSRE_RHI_TRACE");
// The frame copy and its depth water sees the bed through (as GLUU assigns
// them: units of PBR maps, unused by the water program).
static const int WaterSceneColorUnit = 11;
static const int WaterSceneDepthUnit = 12;
static void debugCount(const QString &key) { if (traceDraws) debugCounts[key]++; }
// Literals: no string made unless tracing (three a draw in flushTarget).
static void debugCount(const char *key) { if (traceDraws) debugCounts[QString::fromLatin1(key)]++; }

// The world's axes as a car's box (task 57): a world point lamp's cube in
// RhiRenderer::cubeFrame, the lamp at its origin, the world's axes its own.
static const RenderQueue::CarBox &worldAxes() {
    static const RenderQueue::CarBox box = [] {
        RenderQueue::CarBox axes;
        Mat4::identity(axes.toWorld);
        return axes;
    }();
    return box;
}

// The present pass's fragment shader (RhiImage.cpp).
extern const char *RhiPresentFragment;

namespace {
// The share of the sun vegetation loses deep in vegetation's shade (task 37:
// its own crown's and its neighbours', past the lit rim; the rim's share is
// the view's, GLUU::vegetationCrown): 0.9; TSRE_VEGETATION_SELF_SHADOW (0 to
// 1) tries another.
float vegetationSelfShadow() {
    static const float share = [] {
        bool ok = false;
        const float value = qEnvironmentVariable("TSRE_VEGETATION_SELF_SHADOW").toFloat(&ok);
        return ok ? std::clamp(value, 0.0f, 1.0f) : 0.9f;
    }();
    return share;
}

// The GPU memory left to TSRE, for the texture budget (TexLib::
// setGpuRoomSource; renderer task 42): what the driver allows beyond what
// TSRE uses (Vulkan's VK_EXT_memory_budget), and what QRhi's blocks hold
// unused, where a released texture's memory goes while its block stays
// counted as used. A discrete GPU's own memory; an integrated GPU's own and
// shared together, its textures taking either. TSRE_GPU_ROOM=<MB>: a
// pretend GPU allowing that much, QRhi's allocations its use (lavapipe's
// figures are the computer's RAM); TSRE_GPU_ROOM=off: not asked.
TexLib::GpuRoom gpuRoom() {
    TexLib::GpuRoom gpu;
    RhiContext *context = RhiContext::existing();
    if (context == nullptr || context->rhi() == nullptr)
        return gpu;
    const QRhiStats stats = context->rhi()->statistics();
    static const qint64 pretend = qEnvironmentVariableIntValue("TSRE_GPU_ROOM");
    if (pretend > 0) {
        gpu.allowed = pretend << 20;
        gpu.room = gpu.allowed - qint64(stats.usedBytes);
        return gpu;
    }
    const RhiContext::MemoryUse use = context->memoryUse();
    if (use.ownBudget <= 0)
        return gpu;
    gpu.allowed = use.ownBudget;
    qint64 used = use.ownUsed;
    if (!context->discreteGpu() && use.sharedBudget > 0) {
        gpu.allowed += use.sharedBudget;
        used += use.sharedUsed;
    }
    gpu.room = gpu.allowed - used + qint64(stats.unusedBytes);
    return gpu;
}

// The model matrix, the (0, 0, 0, 1) of inputs a mesh lacks, and the motion
// (index into last frame's matrices, task 38).
constexpr int InstanceFloats = 20;
constexpr quint32 ArenaChunk = 4u << 20;
// The uniform arena from the start at what the heaviest route needs (Prudnik's
// freight station about 8 MB a frame): every resource set names its buffer, so
// growing it remakes every lit draw's set in one frame (220 to 300 ms, renderer
// task 52). The instance arena (vertex input, in no set) grows from ArenaChunk.
constexpr quint32 UniformArenaChunk = 32u << 20;

const float Identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

// Float components and offset (in floats) of an attribute in a float layout.
bool layoutAttribute(RenderItem::VertexAttr layout, int location, int &size, int &offset) {
    struct Entry { int location, size, offset; };
    static const std::vector<Entry> v = {{0, 3, 0}};
    static const std::vector<Entry> vt = {{0, 3, 0}, {1, 2, 3}, {3, 1, 5}};
    static const std::vector<Entry> vnt = {{0, 3, 0}, {2, 3, 3}, {1, 2, 6}};
    static const std::vector<Entry> vnta = {{0, 3, 0}, {2, 3, 3}, {1, 2, 6}, {3, 1, 8}};
    // World cells (renderer task 55): their light kind and night layer.
    static const std::vector<Entry> cell = {{0, 3, 0}, {2, 3, 3}, {1, 2, 6}, {3, 1, 8}, {14, 1, 9}};
    static const std::vector<Entry> pbr = {{0, 3, 0}, {2, 3, 3}, {1, 2, 6}, {3, 1, 8},
                                           {4, 4, 9}, {5, 2, 13}, {6, 4, 15}};
    // Skinned (task humans 02): joints at 7, weights at 13.
    static const std::vector<Entry> pbrSkinned = {{0, 3, 0}, {2, 3, 3}, {1, 2, 6}, {3, 1, 8},
                                                  {4, 4, 9}, {5, 2, 13}, {6, 4, 15},
                                                  {7, 4, 19}, {13, 4, 23}};
    const std::vector<Entry> *entries = nullptr;
    switch (layout) {
    case RenderItem::V: entries = &v; break;
    case RenderItem::VT: entries = &vt; break;
    case RenderItem::VNT: entries = &vnt; break;
    case RenderItem::VNTA: entries = &vnta; break;
    case RenderItem::CELL: entries = &cell; break;
    case RenderItem::PBR: entries = &pbr; break;
    case RenderItem::PBR_SKINNED: entries = &pbrSkinned; break;
    default: return false;
    }
    for (const Entry &entry : *entries)
        if (entry.location == location) {
            size = entry.size;
            offset = entry.offset;
            return true;
        }
    return false;
}

QRhiVertexInputAttribute::Format floatFormat(int components) {
    switch (components) {
    case 1: return QRhiVertexInputAttribute::Float;
    case 2: return QRhiVertexInputAttribute::Float2;
    case 3: return QRhiVertexInputAttribute::Float3;
    default: return QRhiVertexInputAttribute::Float4;
    }
}

int inputComponents(QShaderDescription::VariableType type) {
    switch (type) {
    case QShaderDescription::Float: return 1;
    case QShaderDescription::Vec2: return 2;
    case QShaderDescription::Vec3: return 3;
    default: return 4;
    }
}

QRhiGraphicsPipeline::Topology topology(RenderItem::Primitive primitive) {
    switch (primitive) {
    case RenderItem::PRIMITIVE_TRIANGLE_STRIP: return QRhiGraphicsPipeline::TriangleStrip;
    case RenderItem::PRIMITIVE_TRIANGLE_FAN: return QRhiGraphicsPipeline::TriangleFan;
    case RenderItem::PRIMITIVE_LINES: return QRhiGraphicsPipeline::Lines;
    case RenderItem::PRIMITIVE_LINE_STRIP:
    case RenderItem::PRIMITIVE_LINE_LOOP: return QRhiGraphicsPipeline::LineStrip;
    case RenderItem::PRIMITIVE_POINTS: return QRhiGraphicsPipeline::Points;
    case RenderItem::PRIMITIVE_TRIANGLES: break;
    }
    return QRhiGraphicsPipeline::Triangles;
}

bool usesTerrainProgram(const RenderItem *item) {
    return item->material.surface == RenderItem::SURFACE_TERRAIN || item->terrain.paged
            || item->terrain.materialMap != 0 || !item->terrain.textureRemap.isNull();
}

bool isUnlitPass(int pass) {
    return pass == Renderer::PASS_OVERLAY || pass == Renderer::PASS_UI;
}



}

// TSRE_SELECT_DEBUG=1 (task renderer 42): the selection pass numbers what it
// draws without an id (RhiRenderer::selectionDebugInfo).
static bool selectionDebug() {
    static const bool on = qEnvironmentVariableIntValue("TSRE_SELECT_DEBUG") > 0;
    return on;
}

bool RhiRenderer::PipelineKey::operator==(const PipelineKey &o) const {
    return program == o.program && pass == o.pass && topology == o.topology && layout == o.layout
            && format == o.format && blend == o.blend && depthWrite == o.depthWrite
            && decal == o.decal && cullBack == o.cullBack && frontCw == o.frontCw
            && wireframe == o.wireframe && lineWidth == o.lineWidth && colorCount == o.colorCount
            && depthMode == o.depthMode && maxBlend == o.maxBlend && casterBias == o.casterBias;
}

size_t RhiRenderer::PipelineKeyHash::operator()(const PipelineKey &k) const {
    size_t h = std::hash<const void *>()(k.program) ^ (std::hash<const void *>()(k.pass) << 1);
    const quint32 bits = k.topology | (k.layout << 4) | (k.format << 10) | (k.blend << 12)
            | (k.depthWrite << 13) | (k.decal << 14) | (k.cullBack << 15) | (k.frontCw << 16)
            | (k.wireframe << 17) | (quint32(k.lineWidth) << 18) | (quint32(k.colorCount) << 26)
            | (quint32(k.depthMode) << 29) | (quint32(k.maxBlend) << 31);
    return h ^ (std::hash<quint32>()(bits) * 0x9E3779B97F4A7C15ull) ^ (k.casterBias ? 0x5bd1e995u : 0u);
}

bool RhiRenderer::BindingKey::operator==(const BindingKey &o) const {
    return program == o.program && uniforms == o.uniforms && textures == o.textures
            && samplers == o.samplers;
}

size_t RhiRenderer::BindingKeyHash::operator()(const BindingKey &k) const {
    size_t h = std::hash<const void *>()(k.program) ^ (std::hash<const void *>()(k.uniforms) << 1);
    for (QRhiTexture *texture : k.textures)
        h = h * 31 + std::hash<const void *>()(texture);
    for (QRhiSampler *sampler : k.samplers)
        h = h * 17 + std::hash<const void *>()(sampler);
    return h;
}

RhiRenderer::RhiRenderer(RhiContext *context)
    : context(context), rhi(context->rhi()), gluu(GLUU::get()) {
    uploadBudgetNs = qint64(std::max(0, Settings::integer("core.rendering.objectLoading.uploadBudgetMs"))) * 1000000;
    anisotropy = float(std::max(1, Settings::variant("core.rendering.anisotropicFiltering", SettingType::Enum).toInt()));
    motionExposure = std::max(0, Settings::variant("core.rendering.motionBlur", SettingType::Enum).toInt());
    motionQuality = std::clamp(Settings::variant("core.rendering.motionBlurQuality", SettingType::Enum).toInt(), 1, 2);
    antiAliasing = Settings::variant("core.rendering.antiAliasing", SettingType::Enum).toInt() == 1 ? 1 : 0;
    if (context != nullptr)
        TexLib::setGpuMemory(context->deviceMemory(), context->discreteGpu());
    if (qgetenv("TSRE_GPU_ROOM") != "off")
        TexLib::setGpuRoomSource(gpuRoom);
    // Texture loaders prepare for the formats it takes (Texture::prepareForRhi),
    // with the mipmap settings.
    Texture::readMipmapSettings();
    RhiTextures::supportsBlocks();
    uniformStride = quint32(rhi->ubufAligned(1));
    baseInstance = rhi->isFeatureSupported(QRhi::BaseInstance);
    baseVertex = rhi->isFeatureSupported(QRhi::BaseVertex);
    // Instanced draws take their matrices from the instances
    // (recordInstances).
    instanceRowsCopied = false;
    targets[TARGET_VIEW].attachments = &view;
    targets[TargetSelection].attachments = &selection;
    // Programs: the main program and its variants, selection, shadows.
    struct Definition { RhiProgram::Kind kind; const char *vertex; const char *fragment; QStringList defines; };
    // With motion blur or TAA on (tasks 38, 39), records with the motion index, and
    // moving instances' programs writing the velocity (MovingMain, ...,
    // after the kinds); the static world's motion is the blur pass's, from
    // depth, its programs as without motion blur.
    instanceFloats = motionTracked() ? InstanceFloats + 4 : InstanceFloats;
    static_assert(MovingMain == RhiProgram::KIND_COUNT, "moving programs follow the kinds");
    const QStringList velocity{"TSRE_VELOCITY"};
    std::vector<Definition> definitions = {
        {RhiProgram::MAIN, "StandardFog", mainFragment, {}},
        {RhiProgram::TERRAIN, "StandardFog", mainFragment, {"TSRE_TERRAIN"}},
        {RhiProgram::UNLIT, "StandardFog", mainFragment, {"TSRE_UNLIT"}},
        {RhiProgram::PBR, "StandardFog", "StandardFog", {"TSRE_PBR"}},
        {RhiProgram::WATER, "StandardFog", "StandardFog", {"TSRE_WATER"}},
        {RhiProgram::SELECTION, "StandardFog", "Selection", {"TSRE_TERRAIN"}},
        {RhiProgram::SHADOW, "Shadows", "Shadows", {}}};
    if (motionTracked()) {
        definitions.push_back({RhiProgram::MAIN, "StandardFog", mainFragment, velocity});
        definitions.push_back({RhiProgram::UNLIT, "StandardFog", mainFragment, velocity + QStringList{"TSRE_UNLIT"}});
        definitions.push_back({RhiProgram::PBR, "StandardFog", "StandardFog", velocity + QStringList{"TSRE_PBR"}});
    }
    // The alpha-tested pre-pass's: the main vertex shader as it is (the
    // same depth), the fragment shader's alpha test only.
    depthPrepassProgram = int(definitions.size());
    definitions.push_back({RhiProgram::MAIN, "StandardFog", mainFragment, {"TSRE_DEPTH_PREPASS"}});
    // A lamp's shadow map (task 46): the shadow program writing its depth
    // into a colour layer too.
    lampShadowProgram = int(definitions.size());
    definitions.push_back({RhiProgram::SHADOW, "Shadows", "Shadows", {"TSRE_LAMP_SHADOW"}});
    // Skinned meshes (task humans 02).
    const QStringList skinned{"TSRE_SKINNED"};
    skinnedPbrProgram = int(definitions.size());
    definitions.push_back({RhiProgram::PBR, "StandardFog", "StandardFog", skinned + QStringList{"TSRE_PBR"}});
    skinnedSelectionProgram = int(definitions.size());
    definitions.push_back({RhiProgram::SELECTION, "StandardFog", "Selection", skinned + QStringList{"TSRE_TERRAIN"}});
    skinnedShadowProgram = int(definitions.size());
    definitions.push_back({RhiProgram::SHADOW, "Shadows", "Shadows", skinned});
    skinnedLampShadowProgram = int(definitions.size());
    definitions.push_back({RhiProgram::SHADOW, "Shadows", "Shadows", skinned + QStringList{"TSRE_LAMP_SHADOW"}});
    // Opaque casters (task renderer 49): no discard.
    const QStringList opaque{"TSRE_SHADOW_OPAQUE"};
    opaqueShadowProgram = int(definitions.size());
    definitions.push_back({RhiProgram::SHADOW, "Shadows", "Shadows", opaque});
    opaqueLampShadowProgram = int(definitions.size());
    definitions.push_back({RhiProgram::SHADOW, "Shadows", "Shadows", opaque + QStringList{"TSRE_LAMP_SHADOW"}});
    // The environment cube's lit programs (task renderer 50): one filtered
    // tap of each shadow map (programFor). Programs of their own: a branch
    // in the main ones, never taken, made the ET22 cab's view 9 ms slower.
    const QStringList cheap{"TSRE_SHADOW_CHEAP"};
    cubeMainProgram = int(definitions.size());
    definitions.push_back({RhiProgram::MAIN, "StandardFog", mainFragment, cheap});
    cubeTerrainProgram = int(definitions.size());
    definitions.push_back({RhiProgram::TERRAIN, "StandardFog", mainFragment, cheap + QStringList{"TSRE_TERRAIN"}});
    cubePbrProgram = int(definitions.size());
    definitions.push_back({RhiProgram::PBR, "StandardFog", "StandardFog", cheap + QStringList{"TSRE_PBR"}});
    cubeWaterProgram = int(definitions.size());
    definitions.push_back({RhiProgram::WATER, "StandardFog", "StandardFog", cheap + QStringList{"TSRE_WATER"}});
    cubeSkinnedPbrProgram = int(definitions.size());
    definitions.push_back({RhiProgram::PBR, "StandardFog", "StandardFog", cheap + skinned + QStringList{"TSRE_PBR"}});
    // World cells (renderer task 55): drawn only by the secondary views, with
    // the cube's one-tap shadows.
    cellProgram = int(definitions.size());
    definitions.push_back({RhiProgram::MAIN, "StandardFog", mainFragment, cheap + QStringList{"TSRE_CELL"}});
    for (const Definition &definition : definitions) {
        auto program = std::make_unique<RhiProgram>();
        program->kind = definition.kind;
        program->source = &context->program(definition.vertex, definition.fragment, definition.defines);
        if (program->valid())
            reflect(*program);
        programs.push_back(std::move(program));
    }

    dummy2D = rhi->newTexture(QRhiTexture::RGBA8, QSize(1, 1));
    dummy2D->create();
    dummyArray = rhi->newTextureArray(QRhiTexture::RGBA8, 1, QSize(1, 1));
    dummyArray->create();
    dummyCube = rhi->newTexture(QRhiTexture::RGBA8, QSize(1, 1), 1, QRhiTexture::CubeMap);
    dummyCube->create();
    dummyDepth = rhi->newTexture(QRhiTexture::D32F, QSize(1, 1), 1, QRhiTexture::RenderTarget);
    dummyDepth->create();
    dummyBlack = rhi->newTexture(QRhiTexture::RGBA8, QSize(1, 1));
    dummyBlack->create();
    // No fog: nothing added, everything let through (Haze.glsl).
    if (rhi->isFeatureSupported(QRhi::ThreeDimensionalTextures)) {
        dummy3D = rhi->newTexture(QRhiTexture::RGBA8, 1, 1, 1, 1, QRhiTexture::ThreeDimensional);
        dummy3D->create();
    }
    shadowSampler = rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
                                    QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
    shadowSampler->setTextureCompareOp(QRhiSampler::LessOrEqual);
    shadowSampler->create();
    // White placeholders; the depth stand-in is cleared to the far plane.
    QRhiResourceUpdateBatch *batch = RhiTextures::updates();
    if (batch != nullptr) {
        QImage white(1, 1, QImage::Format_RGBA8888);
        white.fill(Qt::white);
        batch->uploadTexture(dummy2D, white);
        QImage black(1, 1, QImage::Format_RGBA8888);
        black.fill(Qt::black);
        batch->uploadTexture(dummyBlack, black);
        QRhiTextureUploadDescription arrayUpload(QRhiTextureUploadEntry(0, 0, QRhiTextureSubresourceUploadDescription(white)));
        batch->uploadTexture(dummyArray, arrayUpload);
        QVarLengthArray<QRhiTextureUploadEntry, 6> faces;
        for (int face = 0; face < 6; ++face)
            faces.append(QRhiTextureUploadEntry(face, 0, QRhiTextureSubresourceUploadDescription(white)));
        QRhiTextureUploadDescription cubeUpload;
        cubeUpload.setEntries(faces.cbegin(), faces.cend());
        batch->uploadTexture(dummyCube, cubeUpload);
        if (dummy3D != nullptr) {
            // Black, alpha 1: no fog's light, all let through.
            batch->uploadTexture(dummy3D, QRhiTextureUploadEntry(0, 0, QRhiTextureSubresourceUploadDescription(black)));
        }
    }
}

RhiRenderer::~RhiRenderer() {
    if (RhiRenderSurface *s = surface())
        s->setFrameEnd(nullptr);
    // A read in flight writes into latestDepth when it completes.
    if (latestDepth && latestDepth->pending)
        rhi->finish();
    clearQueues();
    releaseResources();
    if (lampBoxItem != nullptr) {
        Meshes::release(lampBoxItem->mesh.handle);
        delete lampBoxItem;
        lampBoxItem = nullptr;
    }
}

void RhiRenderer::releaseResources() {
    passTimes.reset();
    uiDrawer.reset();
    pendingUi = nullptr;
    releaseViewTargets();
    for (auto &entry : uiTextures) {
        entry.second.drawer.reset();
        entry.second.target.reset();
        entry.second.pass.reset();
        RhiTextures::release(entry.first);
    }
    uiTextures.clear();
    for (auto &entry : pipelines)
        delete entry.second;
    pipelines.clear();
    for (auto &entry : resourceSets)
        delete entry.second;
    resourceSets.clear();
    for (QRhiShaderResourceBindings *set : retiredLayouts)
        delete set;
    retiredLayouts.clear();
    for (QRhiSampler *&sampler : samplers) {
        delete sampler;
        sampler = nullptr;
    }
    for (auto &program : programs)
        program->layout = nullptr;
    delete overlayPipeline;
    overlayPipeline = nullptr;
    delete overlayBindings;
    overlayBindings = nullptr;
    delete overlayTexture;
    overlayTexture = nullptr;
    delete presentPipeline;
    presentPipeline = nullptr;
    delete presentBindings;
    presentBindings = nullptr;
    delete presentSampler;
    presentSampler = nullptr;
    releaseAmbientOcclusion();
    releaseBloom();
    releaseGlowSplats();
    releaseGlowClear();
    releaseLightShafts();
    releaseFog();
    releaseRain();
    releaseExhaust();
    releaseMotionBlur();
    releaseTemporal();
    delete motionTable;
    motionTable = nullptr;
    releaseTerrainShade();
    releaseCloudResources();
    releaseSkyResources();
    releaseEnclosureOpenness();
    releaseLuminance();
    delete presentUniforms;
    delete presentLinear;
    delete dummyBlack;
    presentUniforms = nullptr;
    presentLinear = nullptr;
    dummyBlack = nullptr;
    releaseEnvironment();
    releaseReflection();
    delete sceneCopy;
    sceneCopy = nullptr;
    delete waterWaveArray;
    waterWaveArray = nullptr;
    releaseDepthProbe();
    releaseWaterDepth();
    releaseLights();
    releaseAttachments(view);
    releaseAttachments(selection);
    for (Attachments &map : shadowMaps)
        releaseAttachments(map);
    for (Attachments &cache : shadowCaches)
        releaseAttachments(cache);
    carShadowMap.sharedPass = nullptr;
    releaseAttachments(carShadowMap);
    passingShadowMap.sharedPass = nullptr;
    releaseAttachments(passingShadowMap);
    releaseAttachments(cabShadowMap);
    delete uniformArena.buffer;
    uniformArena.buffer = nullptr;
    delete instanceArena.buffer;
    instanceArena.buffer = nullptr;
    delete dummy2D;
    delete dummyArray;
    delete dummyCube;
    delete dummyDepth;
    delete dummy3D;
    delete shadowSampler;
    dummy2D = dummyArray = dummyCube = dummyDepth = dummy3D = nullptr;
    shadowSampler = nullptr;
}

RhiRenderSurface *RhiRenderer::surface() const {
    return static_cast<RhiRenderSurface *>(viewSurface);
}

bool RhiRenderer::programsReady() const {
    for (const auto &program : programs)
        if (!program->valid())
            return false;
    return true;
}

RhiProgram *RhiRenderer::variant(int index) {
    if (index < 0 || index >= int(programs.size()) || !programs[size_t(index)]->valid())
        return nullptr;
    return programs[size_t(index)].get();
}

void RhiRenderer::useProgram(Program program) {
    baseProgram = program;
    currentVariant = variant(program == PROGRAM_SELECTION ? RhiProgram::SELECTION
                             : program == PROGRAM_SHADOW ? RhiProgram::SHADOW : RhiProgram::MAIN);
    fogLodOverride = false;
}

RhiProgram *RhiRenderer::programFor(const RenderItem *item, int pass, bool moving) {
    // Skinned meshes (task humans 02): their own programs, no velocity; in
    // an unlit pass as any PBR packet.
    const bool skinned = item->skin.rows != nullptr && item->mesh.layout == RenderItem::PBR_SKINNED;
    if (baseProgram == PROGRAM_SELECTION)
        return variant(skinned ? skinnedSelectionProgram : int(RhiProgram::SELECTION));
    if (baseProgram == PROGRAM_SHADOW) {
        if (skinned)
            return variant(lampShadowDrawing ? skinnedLampShadowProgram : skinnedShadowProgram);
        // Opaque casters without the alpha test (task renderer 49): early
        // depth, what lies behind them skipped. The shadow program's discard
        // (the alpha test, the terrain's gaps) made every caster's depth
        // late: the cab's and a coach's maps, layers of floors, seats and
        // roofs, cost 3.0 and 1.1 ms of the Deck's GPU, about 2.1 and 0.7
        // with these programs, drawn first (QueueRenderer::
        // groupShadowCasters). Opaque as the view draws them (an opaque MSTS
        // part whatever its texture's alpha; PBR's OPAQUE).
        // TSRE_SHADOW_OPAQUE=0: as before.
        static const bool opaqueCasters = qEnvironmentVariable("TSRE_SHADOW_OPAQUE") != "0";
        if (opaqueCasters && item->drawSurface() == RenderItem::SURFACE_OPAQUE)
            return variant(lampShadowDrawing ? opaqueLampShadowProgram : opaqueShadowProgram);
        return variant(lampShadowDrawing ? lampShadowProgram : int(RhiProgram::SHADOW));
    }
    // The environment cube's faces: the lit programs reading the shadow maps
    // with one filtered tap each (task renderer 50: a 256 px face's texel is
    // far wider than the filters, which took 34 to 52 % of the cube's GPU
    // time). TSRE_SHADOW_FILTER_CHEAP=0: the full filters there too; =view:
    // the main view's static items too (for measuring).
    static const QString cheapMode = qEnvironmentVariable("TSRE_SHADOW_FILTER_CHEAP");
    const bool cheap = cheapMode == "view" ? !moving
            : cheapMode != "0" && secondaryView && cubeLikeTarget();
    if (item->material.cell)
        return variant(cellProgram);
    if (skinned && !isUnlitPass(pass) && !usesTerrainProgram(item))
        return variant(cheap ? cubeSkinnedPbrProgram : skinnedPbrProgram);
    if (usesTerrainProgram(item))
        return variant(cheap ? cubeTerrainProgram : int(RhiProgram::TERRAIN));
    // Moving instances write the velocity (task 38).
    if (isUnlitPass(pass))
        return variant(moving ? MovingUnlit : RhiProgram::UNLIT);
    if (item->pbr.enabled)
        return variant(cheap ? cubePbrProgram : moving ? int(MovingPbr) : int(RhiProgram::PBR));
    if (item->water.enabled)
        return variant(cheap ? cubeWaterProgram : int(RhiProgram::WATER));
    return variant(cheap ? cubeMainProgram : moving ? int(MovingMain) : int(RhiProgram::MAIN));
}

// The values GLUU::setMatrixUniforms gives a program, from the GLUU fields.
float RhiRenderer::cloudSkyLight() const {
    const CloudResources &c = cloudResources;
    if (!c.skyValid || !cloudsWanted())
        return 1.0f;
    // Under the clouds' cover the sky's light through them (the sun's light
    // through them is the sun's share, through their shadow). Into a broken
    // field their sunlit sides scatter the sun's light down besides: the
    // light through them again, the sun's on the ground against the sky's,
    // more where they are many among gaps, none under a closed deck (the sun
    // would count twice there).
    auto linear = [](const float *colour) {
        return 0.2126f * std::pow(std::max(colour[0], 0.0f), 2.2f) + 0.7152f * std::pow(std::max(colour[1], 0.0f), 2.2f)
                + 0.0722f * std::pow(std::max(colour[2], 0.0f), 2.2f);
    };
    const float *l = Game::sunLightDirection;
    const float length = std::sqrt(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]);
    const float rise = length > 0.0f ? std::max(l[1] / length, 0.0f) : 0.0f;
    const float skyLight = linear(gluu->ambientColor);
    const float sunOverSky = skyLight > 1e-5f ? linear(gluu->diffuseColor) * rise / skyLight : 0.0f;
    const float cover = c.skyCover, through = c.skyThrough;
    return (1.0f - cover) + cover * through + cover * (1.0f - cover) * through * sunOverSky;
}

void RhiRenderer::writeViewUniforms(RhiProgram *program) {
    float corrected[16];
    const QMatrix4x4 correction = targetCorrection();
    Mat4::multiply(corrected, const_cast<float *>(correction.constData()), gluu->pMatrix);
    program->setMat4("uPMatrix", corrected);
    // Last frame's (task 38): this projection with last frame's view (the
    // main view's motion); elsewhere this one, no motion.
    if (viewMotion.valid) {
        float previous[16];
        Mat4::multiply(previous, gluu->pMatrix, viewMotion.world);
        Mat4::multiply(previous, const_cast<float *>(correction.constData()), previous);
        program->setMat4("uPrevPMatrix", previous);
        float reference[16];
        Mat4::multiply(reference, gluu->pMatrix, viewMotion.reference);
        Mat4::multiply(reference, const_cast<float *>(correction.constData()), reference);
        program->setMat4("uRefPMatrix", reference);
    } else {
        program->setMat4("uPrevPMatrix", corrected);
        program->setMat4("uRefPMatrix", corrected);
    }
    program->setMat4("uFMatrix", gluu->fMatrix);
    program->setFloat("lod", fogLodOverride ? fogLod : Game::objectLod);
}

void RhiRenderer::writeFrameUniforms(RhiProgram *program) {
    if (program == nullptr)
        return;
    writeViewUniforms(program);
    float corrected[16];
    if (program->kind == RhiProgram::SHADOW) {
        // The shadow program draws with the light's matrix.
        const QMatrix4x4 shadowCorrection = openGlRowCorrection();
        Mat4::multiply(corrected, const_cast<float *>(shadowCorrection.constData()), gluu->pShadowMatrix);
        program->setMat4("uShadowPMatrix", corrected);
    } else {
        program->setMat4("uShadowPMatrix", gluu->pShadowMatrix);
    }
    program->setMat4("uShadow2PMatrix", gluu->pShadowMatrix2);
    program->setMat4("uShadow0PMatrix", gluu->pShadowMatrix0);
    program->setMat4("uCabShadowMatrix", gluu->cabShadowMatrix);
    program->setVec("cabShadowParams", gluu->cabShadowParams[0], gluu->cabShadowParams[1],
                    gluu->cabShadowParams[2], gluu->cabShadowParams[3]);
    program->setVec("cabShadowFilter", gluu->cabShadowFilter[0], gluu->cabShadowFilter[1],
                    gluu->cabShadowFilter[2], gluu->cabShadowFilter[3]);
    program->setVec("cabShadowWorld", gluu->cabShadowWorld[0], gluu->cabShadowWorld[1],
                    gluu->cabShadowWorld[2], gluu->cabShadowWorld[3]);
    program->set("dynamicShadowCells", dynamicCells, int(sizeof(dynamicCells)));
    program->setMat4("uMVMatrix", gluu->mvMatrix);
    program->setMat4("uMSMatrix", gluu->objStrMatrix);
    // Sharper or softer textures (core.rendering.textureLodBias); with TAA
    // half a level sharper in the main view (task 39: its blend over the
    // jitter's phases softened them; TSRE_TAA_LODBIAS for tuning).
    static const float temporalLodBias = qEnvironmentVariableIsSet("TSRE_TAA_LODBIAS")
            ? qEnvironmentVariable("TSRE_TAA_LODBIAS").toFloat() : -0.5f;
    const bool temporalView = antiAliasing == 1 && !secondaryView && currentTarget == TARGET_VIEW;
    program->setFloat("textureLodBias", Texture::lodBias + (temporalView ? temporalLodBias : 0.0f));
    // With auto exposure (task 29) the light of the sun and the sky in the
    // scene's scale (display colours: linear light by sceneLight); unlit
    // shading and emissive colour are designed for the screen: undone by the
    // exposure.
    const float scene = sceneScaleDisplay();
    program->setVec("skyColor", gluu->fogColor[0] * scene, gluu->fogColor[1] * scene, gluu->fogColor[2] * scene,
                    gluu->fogColor[3]);
    // The air's haze with a physical sky (Haze.glsl), in place of the fog.
    float hazeValues[4];
    hazeParameters(hazeValues);
    program->setVec("hazeParams", hazeValues[0], hazeValues[1], hazeValues[2], hazeValues[3]);
    if (hazeValues[2] > 0.0f) {
        program->setVec("hazeSun", haze.sun[0], haze.sun[1]);
        float ring[8][4];
        for (int i = 0; i < 8; ++i) {
            for (int k = 0; k < 3; ++k)
                ring[i][k] = haze.ring[i][k] * scene;
            ring[i][3] = 1.0f;
        }
        program->set("hazeRing", ring, int(sizeof(ring)));
    }
    // The sky's light from above for the classic shade (StandardFog.fs
    // ambientLight); w 0: the environment cube's.
    if (hazeValues[2] > 0.0f)
        program->setVec("skyAbove", haze.above[0], haze.above[1], haze.above[2], 1.0f);
    else
        program->setVec("skyAbove", 0.0f, 0.0f, 0.0f, 0.0f);
    program->setVec("diffuseColor", gluu->diffuseColor[0] * scene, gluu->diffuseColor[1] * scene,
                    gluu->diffuseColor[2] * scene, gluu->diffuseColor[3]);
    // The sky's light through the clouds overhead (display colour).
    const float sky = scene * std::pow(cloudSkyLight(), 1.0f / 2.2f);
    program->setVec("ambientColor", gluu->ambientColor[0] * sky, gluu->ambientColor[1] * sky,
                    gluu->ambientColor[2] * sky, gluu->ambientColor[3]);
    const float exposure = autoExposure();
    program->setFloat("unlitScale", std::pow(1.0f / exposure, 1.0f / 2.2f));
    program->setFloat("emissiveScale", 1.0f / exposure);
    // The highlights' light (linear), in the scene's scale as the sun's.
    const float sceneLight = std::pow(scene, 2.2f);
    program->setVec("specularColor", gluu->specularColor[0] * sceneLight, gluu->specularColor[1] * sceneLight,
                    gluu->specularColor[2] * sceneLight, gluu->specularColor[3]);
    program->setVec("lightDirection", Game::sunLightDirection[0], Game::sunLightDirection[1],
                    Game::sunLightDirection[2]);
    writeCloudShadowUniforms(program);
    writeFogUniforms(program);
    float shadePlace[4], shadeParams[4];
    terrainShadePlace(shadePlace, shadeParams);
    program->setVec("terrainShadePlace", shadePlace[0], shadePlace[1], shadePlace[2], shadePlace[3]);
    program->setVec("terrainShadeParams", shadeParams[0], shadeParams[1], shadeParams[2], shadeParams[3]);
    // The sky enclosure (task 27): off leaves lamps and ambient as before.
    const bool enclosed = enclosure.enabled && enclosureDrawn && enclosureMap.valid();
    program->setMat4("skyEnclosureMatrix", enclosure.viewProjection);
    program->setVec("skyEnclosureParams", enclosed ? 1.0f : 0.0f, enclosure.metresPerDepth, enclosure.filter,
                    enclosure.ambientFloor);
    const bool farEnclosed = enclosed && enclosure.farEnabled && enclosureFarDrawn && enclosureFarMap.valid();
    program->setMat4("skyEnclosureFarMatrix", enclosure.farViewProjection);
    program->setVec("skyEnclosureFar", farEnclosed ? 1.0f : 0.0f, enclosure.farFilter);
    program->setVec("skyEnclosureOpen", enclosed && enclosureOpen[0].valid ? 1.0f : 0.0f,
                    farEnclosed && enclosureOpen[1].valid ? 1.0f : 0.0f);
    // With auto exposure lamps keep one scale (gathered at it), enclosed or
    // not: the exposure finds the tunnel dark.
    program->setFloat("localLightDay", enclosed && !exposureActive() ? gluu->localLightAdaptation : 1.0f);
    // Vegetation's shadow maps (task 37), and how vegetation takes them:
    // the sun it loses in its own crown's rim and deep in it or behind its
    // neighbours.
    program->setInt("vegetationShadowsOn", shadowCaches[3].valid() && Game::shadowsEnabled > 0 ? 1 : 0);
    // The dynamic maps' depth bias against the static ones' (task 48).
    program->setVec("dynamicShadowBias", gluu->dynamicShadowBias[0], gluu->dynamicShadowBias[1],
                    gluu->dynamicShadowBias[2]);
    program->setFloat("vegetationSelfShadow", vegetationSelfShadow());
    program->setVec("vegetationCrown", gluu->vegetationCrown[0], gluu->vegetationCrown[1],
                    gluu->vegetationCrown[2], gluu->vegetationCrown[3]);
    // MSTS night textures (task 35): the scale of their light, set by the
    // view with the lamps' rule.
    const NightTextures::Frame &night = NightTextures::frame();
    program->setFloat("nightScale", night.scale);
    program->setFloat("nightEnclosedScale", night.enclosedScale);
    program->setFloat("isAlpha", gluu->alpha);
    program->setFloat("alphaTest", gluu->alphaTest);
    program->setFloat("textureEnabled", 1.0f);
    program->setFloat("enableNormals", 1.0f);
    program->setFloat("secondTexEnabled", 0.0f);
    program->setVec("terrainTextureRemap", 0.0f, 0.0f, 0.0f);
    program->setInt("shadowsEnabled", Game::shadowsEnabled);
    program->setFloat("colorBrightness", gluu->currentBrightness);
    program->setFloat("fogDensity", gluu->fogDensity);
    // Pixels per unit at distance 1 in the main view: emissive surfaces
    // fade their glow into the glow splats as they shrink (task 24).
    program->setFloat("glowFocal", sceneProjection[1] * float(std::max(1, view.size.height())) * 0.5f);
    program->setUint("selectionId", 0);
    program->setFloat("shadow1Res", gluu->shadow1Res);
    program->setFloat("shadow2Res", gluu->shadow2Res);
    program->setFloat("shadow2Bias", gluu->shadow2Bias);
    program->setVec("shadowMapScale", gluu->shadowMapScale[0], gluu->shadowMapScale[1],
                    gluu->shadowMapScale[2], gluu->shadowMapScale[3]);
    program->setVec("shadowNormalOffset", gluu->shadowNormalOffset[0], gluu->shadowNormalOffset[1],
                    gluu->shadowNormalOffset[2]);
    program->setVec("shadowDepthBias", gluu->shadowDepthBias[0], gluu->shadowDepthBias[1]);
    program->setVec("shadowLightDirection", gluu->shadowLightDirection[0],
                    gluu->shadowLightDirection[1], gluu->shadowLightDirection[2]);
    program->setVec("cameraPosition", gluu->cameraPosition[0], gluu->cameraPosition[1],
                    gluu->cameraPosition[2]);
    program->setFloat("environmentMapLevels", float(gluu->environmentMapLevels));
    program->setFloat("waterTime", GLUU::animationSeconds());
    const WaterWaves::Wind wind = WaterWaves::settingsWind();
    const float windDirection = float(wind.direction * M_PI / 180.0);
    program->setVec("waterWind", std::sin(windDirection), -std::cos(windDirection),
                    float(wind.speed), 0.0f);
    program->setVec("waterReflectionView", gluu->waterReflectionView[0], gluu->waterReflectionView[1],
                    gluu->waterReflectionView[2], gluu->waterReflectionView[3]);
    program->setVec("waterReflectionPlane", gluu->waterReflectionPlane[0], gluu->waterReflectionPlane[1],
                    gluu->waterReflectionPlane[2], gluu->waterReflectionPlane[3]);
    program->setVec("clipPlane", gluu->clipPlane[0], gluu->clipPlane[1], gluu->clipPlane[2],
                    gluu->clipPlane[3]);
    program->setInt("terrainPaged", 0);
    program->setInt("terrainMaterialEnabled", 0);
    writeLightUniforms(program);
}

void RhiRenderer::applyFrameUniforms() {
    fogLodOverride = false;
    for (auto &program : programs)
        if (program->valid())
            writeFrameUniforms(program.get());
}

void RhiRenderer::applyViewUniforms() {
    fogLodOverride = false;
    for (auto &program : programs)
        if (program->valid())
            writeViewUniforms(program.get());
}

// A band's uniforms. The cube's faces, all drawn in a row, share the frame's
// own: written by the cube's first band in a frame, then only the view's.
void RhiRenderer::applyBandUniforms() {
    if (secondaryView && currentTarget == TargetEnvironment) {
        if (environmentUniformsFrame == frameSerial) {
            applyViewUniforms();
            return;
        }
        environmentUniformsFrame = frameSerial;
    }
    applyFrameUniforms();
}

void RhiRenderer::setFogLod(float lod) {
    fogLod = lod;
    fogLodOverride = true;
    for (auto &program : programs)
        if (program->valid())
            program->setFloat("lod", lod);
}

namespace {
// The uniforms every draw sets (writeItemUniforms, recordDraw), found once
// per program (RhiProgram::listedMembers) instead of by name for every draw.
const char *const ItemUniformNames[] = {
    "enableNormals", "colorBrightness", "materialTransparency", "materialVegetation", "blendedTexels",
    "selectionId", "terrainTextureRemap", "secondTexEnabled", "uMSMatrix", "terrainPaged",
    "textureEnabled", "shapeColor", "nightTextureEnabled", "terrainMaterialEnabled", "materialSpecular",
    "nightStrength", "alphaTest", "shadowAlphaDrop"};
enum ItemUniform {
    UniformEnableNormals, UniformColorBrightness, UniformMaterialTransparency, UniformMaterialVegetation,
    UniformBlendedTexels, UniformSelectionId, UniformTerrainTextureRemap, UniformSecondTexEnabled,
    UniformMsMatrix, UniformTerrainPaged, UniformTextureEnabled, UniformShapeColor,
    UniformNightTextureEnabled, UniformTerrainMaterialEnabled, UniformMaterialSpecular, UniformNightStrength,
    UniformAlphaTest, UniformShadowAlphaDrop, ItemUniformCount};
static_assert(sizeof(ItemUniformNames) / sizeof(ItemUniformNames[0]) == ItemUniformCount);

const RhiProgram::Member *const *itemUniforms(RhiProgram *program) {
    return program->listedMembers(ItemUniformNames, ItemUniformCount);
}

// A PBR material's (writeItemUniforms), set for every PBR draw: by name they
// cost a lookup each, 22 a draw.
const char *const PbrUniformNames[] = {
    "pbrBaseColor", "pbrMetallicRoughness", "pbrEmissive", "pbrEmissiveExposure", "pbrGlowRadius",
    "pbrGlowScale", "pbrGlowEnclosed", "pbrNormalScale", "pbrOcclusionStrength", "pbrAlphaCutoff",
    "pbrAlphaKeepBelow", "pbrBlend", "pbrUnlit", "pbrClearcoat",
    "pbrSpecular", "pbrIor", "pbrTransmission", "pbrAttenuationColor", "pbrDiffuseTransmission",
    "pbrTexCoords", "pbrUvTransforms", "pbrUvTransform", "pbrTextures"};
enum PbrUniform {
    PbrBaseColor, PbrMetallicRoughness, PbrEmissive, PbrEmissiveExposure, PbrGlowRadius, PbrGlowScale,
    PbrGlowEnclosed, PbrNormalScale, PbrOcclusionStrength, PbrAlphaCutoff, PbrAlphaKeepBelow, PbrBlend, PbrUnlit,
    PbrClearcoat,
    PbrSpecular, PbrIor, PbrTransmission, PbrAttenuationColor, PbrDiffuseTransmission,
    PbrTexCoords, PbrUvTransforms, PbrUvTransformArray, PbrTextures, PbrUniformCount};
static_assert(sizeof(PbrUniformNames) / sizeof(PbrUniformNames[0]) == PbrUniformCount);

const RhiProgram::Member *const *pbrUniforms(RhiProgram *program) {
    return program->listedMembers(PbrUniformNames, PbrUniformCount);
}
void setPbrFloat(RhiProgram *program, PbrUniform uniform, float value) {
    program->setAt(pbrUniforms(program)[uniform], &value, 4);
}
void setPbrInt(RhiProgram *program, PbrUniform uniform, qint32 value) {
    program->setAt(pbrUniforms(program)[uniform], &value, 4);
}
void setPbrVec(RhiProgram *program, PbrUniform uniform, float x, float y, float z = 0.0f, float w = 0.0f) {
    const float v[4] = {x, y, z, w};
    program->setAt(pbrUniforms(program)[uniform], v, 16);
}
// members: itemUniforms(program), found once a draw (found for each value,
// they cost 1.3 ms a frame at Prudnik's freight station).
using ItemMembers = const RhiProgram::Member *const *;
void setFloatAt(RhiProgram *program, ItemMembers members, ItemUniform uniform, float value) {
    program->setAt(members[uniform], &value, 4);
}
void setIntAt(RhiProgram *program, ItemMembers members, ItemUniform uniform, qint32 value) {
    program->setAt(members[uniform], &value, 4);
}
void setVecAt(RhiProgram *program, ItemMembers members, ItemUniform uniform, float x, float y, float z = 0.0f,
              float w = 0.0f) {
    const float v[4] = {x, y, z, w};
    program->setAt(members[uniform], v, 16);
}

// Texture slots whose texture depends on the draw's item (recordDraw): its
// texture and its detail texture or the scene copy (0, 1), terrain
// materials, PBR maps and water layers (4-7, 11-17, 21, 33), its night
// texture and its terrain data. Every other slot depends on the frame only
// and is taken from the program's first draw in a batch: a slot filled
// from the item must be listed here.
bool itemTextureSlot(int binding) {
    switch (binding) {
    case 0: case 1: case 4: case 5: case 6: case 7: case 11: case 12: case 13: case 14:
    case 15: case 16: case 17: case 21: case 33:
        return true;
    default:
        return binding == RhiShaderSource::NightTextureBinding
                || binding == RhiShaderSource::TerrainPatchDataBinding;
    }
}
}

RhiRenderer::SlotCache *RhiRenderer::slotCacheFor(const RhiProgram *program) {
    // Draws in a row mostly share their program.
    if (lastSlotCache < slotCaches.size() && slotCaches[lastSlotCache].program == program)
        return &slotCaches[lastSlotCache];
    for (size_t i = 0; i < slotCaches.size(); ++i)
        if (slotCaches[i].program == program) {
            lastSlotCache = i;
            return &slotCaches[i];
        }
    lastSlotCache = slotCaches.size();
    slotCaches.emplace_back();
    slotCaches.back().program = program;
    return &slotCaches.back();
}

// The values applyItemState and its neighbours set in the OpenGL renderer.
// The alpha a shadow caster's texels need to cast (the sun's maps and the
// lamps'), and the alpha from which they no longer do (0: none):
// - blended parts only where nearly opaque (BlendedShadowAlpha): tinted glass
//   lets the light through, the frames painted in its texture cast; a
//   blended packet keeping only what is below a cut (alphaKeepBelow, a
//   MaSzyna part's translucent rest) not from there;
// - parts with a cut of their own (PBR's alphaCutoff: MASK, a MaSzyna
//   .mat's opacity) at it, as drawn; PBR's opaque parts whole (glTF's
//   OPAQUE ignores the alpha);
// - vegetation and the legacy alpha-tested and opaque parts at the shared
//   cut, as before (task 37's tree shadows were tuned with it);
// - everything at the shared cut in the sky enclosure maps (task 27): a
//   glass roof still covers, keeping the rain off.
// The user, 2026-11-16: the ET22's cab windows (glass alpha 0.5, the
// livery's windows 0.4) threw full shadows at the shared 0.3.
void RhiRenderer::shadowAlphaCut(const RenderItem *item, bool vegetation, float &cut, float &drop) const {
    constexpr float BlendedShadowAlpha = 0.9f;
    cut = gluu->alphaTest;
    drop = 0.0f;
    if (vegetation || enclosureTarget(currentTarget))
        return;
    if (item->drawSurface() == RenderItem::SURFACE_BLENDED) {
        cut = BlendedShadowAlpha;
        if (item->pbr.enabled && item->pbr.alphaKeepBelow <= 1.0f)
            drop = item->pbr.alphaKeepBelow;
    } else if (item->pbr.enabled) {
        cut = item->pbr.alphaCutoff;
    }
}

void RhiRenderer::writeItemUniforms(RhiProgram *program, RenderItem *item, quint32 selectionId,
                                    bool vegetation) {
    const ItemMembers members = itemUniforms(program);
    setFloatAt(program, members, UniformEnableNormals, item->material.lit ? 1.0f : 0.0f);
    setFloatAt(program, members, UniformColorBrightness, item->material.brightness);
    setFloatAt(program, members, UniformMaterialTransparency, 1.0f - item->material.opacity);
    // Vegetation is never under a roof: no sky enclosure lookups (task 37).
    // Only route scenery's (task 48: QueueRenderer's vegetationInstance).
    const bool asVegetation = item->material.vegetation && vegetation;
    setIntAt(program, members, UniformMaterialVegetation, asVegetation ? 1 : 0);
    // MSTS specular light materials (task shapes 13).
    setFloatAt(program, members, UniformMaterialSpecular, item->material.specularPower);
    setFloatAt(program, members, UniformNightStrength, item->material.nightStrength);
    setIntAt(program, members, UniformBlendedTexels, texelsOf(item));
    if (program->kind == RhiProgram::SHADOW) {
        float cut = 0.0f, drop = 0.0f;
        shadowAlphaCut(item, asVegetation, cut, drop);
        setFloatAt(program, members, UniformAlphaTest, cut);
        setFloatAt(program, members, UniformShadowAlphaDrop, drop);
    }
    // A world cell's blended parts cut at the view's alpha (renderer task 55).
    if (item->material.cell)
        setFloatAt(program, members, UniformAlphaTest, WorldCells::blendedCut(secondaryView));
    program->setAt(members[UniformSelectionId], &selectionId, 4);
    const QVector3D remap = item->terrain.textureRemap;
    setVecAt(program, members, UniformTerrainTextureRemap, remap.x(), remap.y(), remap.z());
    const float detailScale = item->material.textured && !selectionId ? item->material.detailScale : 0.0f;
    setFloatAt(program, members, UniformSecondTexEnabled, detailScale);
    program->setAt(members[UniformMsMatrix], item->msMatrix != nullptr ? item->msMatrix : Identity, 64);
    setIntAt(program, members, UniformTerrainPaged, item->terrain.paged ? 1 : 0);
    if (item->terrain.paged) {
        program->setInt("terrainVerticesPerPatch", item->terrain.verticesPerPatch);
        program->setInt("terrainPatchSide", item->terrain.patchSide);
        program->setFloat("terrainSampleSpacing", item->terrain.sampleSpacing);
        program->setInt("terrainApplyGaps", item->terrain.applyGaps ? 1 : 0);
        program->setInt("terrainMapPass", item->terrain.mapPass ? 1 : 0);
        // The patch slot comes from the vertex index, which on Direct3D
        // leaves out the draw's base vertex (TerrainPatch.glsl).
        const bool vertexIdWithoutBase = rhi->backend() == QRhi::D3D11
                || rhi->backend() == QRhi::D3D12;
        program->setInt("terrainVertexBase", vertexIdWithoutBase ? item->mesh.baseVertex : 0);
    }
    if (program->kind == RhiProgram::PBR && item->pbr.enabled) {
        const RenderItem::Pbr &p = item->pbr;
        setPbrVec(program, PbrBaseColor, p.baseColor[0], p.baseColor[1], p.baseColor[2], p.baseColor[3]);
        setPbrVec(program, PbrMetallicRoughness, p.metallic, p.roughness);
        setPbrVec(program, PbrEmissive, p.emissive[0], p.emissive[1], p.emissive[2]);
        setPbrFloat(program, PbrEmissiveExposure, p.emissiveExposure);
        // The size of the emitters standing in for an emissive surface: its
        // glow fades into theirs as they shrink below 3 pixels (task 24).
        float glowRadius = 0.0f;
        int emitters = 0;
        for (const RenderItem::Light &light : item->lights)
            if (light.emissive) {
                glowRadius += light.radius;
                ++emitters;
            }
        setPbrFloat(program, PbrGlowRadius, emitters > 0 ? glowRadius / emitters : 0.0f);
        // Glow follows the lamps' light (task 21): it fades by day and goes
        // with local lights turned off; the lenses' colour stays. Signal
        // lights keep more of it by day (task 26); the sun all of it.
        float glowScale = 1.0f;
        if (p.glow != RenderItem::Pbr::GLOW_FULL) {
            const float daylight = p.glow == RenderItem::Pbr::GLOW_SIGNAL ? signalScale()
                                                                          : gluu->localLightAdaptation;
            glowScale = Game::localLightsEnabled ? daylight : 0.0f;
        }
        setPbrFloat(program, PbrGlowScale, glowScale);
        // Enclosed (task 27), glow keeps its night strength.
        setPbrFloat(program, PbrGlowEnclosed, p.glow == RenderItem::Pbr::GLOW_FULL || exposureActive() ? glowScale
                                             : (Game::localLightsEnabled ? 1.0f : 0.0f));
        setPbrFloat(program, PbrNormalScale, p.normalScale);
        setPbrFloat(program, PbrOcclusionStrength, p.occlusionStrength);
        const PbrAlpha alpha = pbrAlphaOf(item);
        setPbrFloat(program, PbrAlphaCutoff, alpha.cutoff);
        setPbrFloat(program, PbrAlphaKeepBelow, alpha.keepBelow);
        setPbrInt(program, PbrBlend, alpha.blend ? 1 : 0);
        setPbrInt(program, PbrUnlit, p.unlit ? 1 : 0);
        setPbrVec(program, PbrClearcoat, p.clearcoat, p.clearcoatRoughness, p.clearcoatNormalScale);
        setPbrVec(program, PbrSpecular, p.specularColor[0], p.specularColor[1], p.specularColor[2],
                        p.specular);
        setPbrFloat(program, PbrIor, p.ior);
        setPbrVec(program, PbrTransmission, p.transmission, p.thickness, p.attenuationDistance,
                        sceneCopyLevels);
        setPbrVec(program, PbrAttenuationColor, p.attenuationColor[0], p.attenuationColor[1],
                        p.attenuationColor[2]);
        setPbrVec(program, PbrDiffuseTransmission, p.diffuseTransmissionColor[0], p.diffuseTransmissionColor[1],
                        p.diffuseTransmissionColor[2], p.diffuseTransmission);
        int texCoords = 0;
        int transformed = 0;
        float transforms[RenderItem::Pbr::MAP_COUNT * 6];
        for (int map = 0; map < RenderItem::Pbr::MAP_COUNT; ++map) {
            if (p.texCoords[map] != 0)
                texCoords |= 1 << map;
            std::copy(p.uvTransforms[map].rows, p.uvTransforms[map].rows + 6, transforms + map * 6);
            if (!p.uvTransforms[map].identity())
                transformed |= 1 << map;
        }
        setPbrInt(program, PbrTexCoords, texCoords);
        setPbrInt(program, PbrUvTransforms, transformed);
        if (transformed != 0)
            program->setVec3ArrayAt(pbrUniforms(program)[PbrUvTransformArray], transforms, RenderItem::Pbr::MAP_COUNT * 2);
    }
}

QRhiTexture *RhiRenderer::packetTexture(const RenderItem *item, bool &mipmapped) {
    mipmapped = false;
    unsigned int handle = 0;
    if (item->material.textureId < 0) {
        handle = item->material.textureObject;
        // Released for memory: it loads again under the same handle.
        if (RhiTextures::evicted(handle))
            TexLib::reloadEvicted(handle);
    } else {
        const auto found = TexLib::mtex.find(item->material.textureId);
        if (found == TexLib::mtex.end() || found->second == nullptr)
            return nullptr;
        Texture *texture = found->second;
        TexLib::reloadReleased(texture);
        // Shape textures (legacy shapes): mipmapped by the setting.
        if (!textureReady(item->material.textureId, texture,
                          Texture::shapeMipmaps.load(std::memory_order_relaxed) ? 1 : 0))
            return nullptr;
        if (texture->tex == nullptr)
            return nullptr;
        handle = texture->tex[0];
        if (TexLib::disabledTextures.value(int(handle), 0) == 1)
            return nullptr;
    }
    mipmapped = RhiTextures::sampledWithMipmaps(handle);
    return RhiTextures::texture(handle);
}

QRhiTexture *RhiRenderer::waterWaves() {
    const int n = WaterWaves::Size;
    if (waterWaveArray == nullptr) {
        waterWaveArray = rhi->newTextureArray(QRhiTexture::RGBA16F, WaterWaves::Cascades,
                                              QSize(n, n), 1, QRhiTexture::MipMapped);
        if (!waterWaveArray->create()) {
            delete waterWaveArray;
            waterWaveArray = nullptr;
            return dummyArray;
        }
        waterWaveSerial = 0;
    }
    if (WaterWaves::shared().update(GLUU::animationSeconds(), WaterWaves::settingsWind(),
                                    Game::animationFrozen, waterWaveSerial, waterWaveTexels)) {
        QVector<QRhiTextureUploadEntry> entries;
        for (int level = 0; level < WaterWaves::Levels; ++level) {
            const int side = n >> level;
            const quint32 bytes = quint32(side) * side * 4 * sizeof(qfloat16);
            for (int c = 0; c < WaterWaves::Cascades; ++c) {
                const qfloat16 *texels = waterWaveTexels.data() + WaterWaves::levelOffset(level)
                        + size_t(c) * side * side * 4;
                QRhiTextureSubresourceUploadDescription description(texels, bytes);
                description.setSourceSize(QSize(side, side));
                entries.append(QRhiTextureUploadEntry(c, level, description));
            }
        }
        QRhiTextureUploadDescription upload;
        upload.setEntries(entries.cbegin(), entries.cend());
        RhiTextures::updates()->uploadTexture(waterWaveArray, upload);
    }
    return waterWaveArray;
}

QRhiSampler *RhiRenderer::sampler(bool mipmaps, bool clamp, bool nearest) {
    return wrapSampler(mipmaps, clamp ? 1 : 0, clamp ? 1 : 0, nearest);
}

QRhiSampler *RhiRenderer::wrapSampler(bool mipmaps, int addressU, int addressV, bool nearest) {
    const int key = (mipmaps ? 1 : 0) | (nearest ? 2 : 0) | (addressU << 2) | (addressV << 4);
    if (samplers[key] != nullptr)
        return samplers[key];
    auto mode = [](int address) {
        return address == 1 ? QRhiSampler::ClampToEdge
                            : address == 2 ? QRhiSampler::Mirror : QRhiSampler::Repeat;
    };
    const QRhiSampler::Filter filter = nearest ? QRhiSampler::Nearest : QRhiSampler::Linear;
    QRhiSampler *created = rhi->newSampler(filter, filter,
                                           mipmaps ? QRhiSampler::Linear : QRhiSampler::None,
                                           mode(addressU), mode(addressV));
    created->create();
    // Textures' mipmaps blur surfaces seen at a slant: anisotropic filtering
    // (core.rendering.anisotropicFiltering), which QRhi has no setting for.
    if (mipmaps && !nearest) {
        const float level = RhiAnisotropy::apply(rhi, created, anisotropy);
        if (!anisotropyLogged) {
            anisotropyLogged = true;
            qInfo().noquote() << "QRhi: anisotropic filtering"
                              << (level > 1.0f ? QStringLiteral("%1x").arg(double(level))
                                               : anisotropy > 1.0f ? QStringLiteral("not available")
                                                                   : QStringLiteral("off"));
        }
    }
    samplers[key] = created;
    return created;
}

// Whether a texture is on the GPU, made now if it may be (task renderer 43).
// A budgeted one waits for the idle time while the frames leave some; a
// large one (in parts) waits for it under a frame-rate limit even in a
// frame without idle time, until it has waited MaxIdleWaitMs: then it goes
// in parts from the frames' budget, as without a limit. Others are made
// within the frame's budget, as before.
bool RhiRenderer::textureReady(int id, Texture *texture, int mipmaps) {
    if (texture->glLoaded || !texture->loaded)
        return texture->glLoaded;
    if (!idleClock.isValid())
        idleClock.start();
    const qint64 now = idleClock.elapsed();
    const bool shapeMipmaps = mipmaps > 0;
    const bool budgeted = uploadBudgeted && !uploadsUnlimited;
    auto waitedTooLong = [&] {
        const auto since = idleSince.constFind(id);
        return since != idleSince.cend() && now - *since > MaxIdleWaitMs;
    };
    if (texture->rhiPartsPending()) {
        // Its parts go in the idle time; in the frames' budget without a
        // limit, or after waiting too long; the rest at once in a frame that
        // shows everything at once.
        if (uploadsUnlimited || (!idleUploadsOn && (!idleUploadsPossible || waitedTooLong()) && mayUpload())) {
            QElapsedTimer made;
            made.start();
            texture->uploadRhiParts(uploadsUnlimited ? std::numeric_limits<qint64>::max() : frameRoomBytes());
            creation.textureNs += made.nsecsElapsed();
            idleSince[id] = now;
        }
        if (!texture->glLoaded) {
            ++uploadsDeferred;
            return false;
        }
        idleSince.remove(id);
        return true;
    }
    // TSRE_IDLE_UPLOADS=0: as before task 43 (no parts), for comparisons.
    static const bool parts = qgetenv("TSRE_IDLE_UPLOADS") != "0";
    const bool large = parts && texture->rhiUploadBytes() > IdlePartBytes && texture->canUploadRhiParts(shapeMipmaps);
    if (budgeted && (idleUploadsOn || (idleUploadsPossible && large && !waitedTooLong()))) {
        if (!idleSince.contains(id))
            idleSince.insert(id, now);
        queueIdleTexture(id, mipmaps);
        ++uploadsDeferred;
        return false;
    }
    if (!mayUpload()) {
        ++uploadsDeferred;
        return false;
    }
    QElapsedTimer made;
    made.start();
    if (large && budgeted) {
        // In parts from the frames' budget (no idle time came).
        if (texture->beginRhiParts(shapeMipmaps)) {
            texture->uploadRhiParts(frameRoomBytes());
            if (texture->rhiPartsPending())
                partTextures.push_back(id);
        }
        idleSince[id] = now;
    } else if (mipmaps < 0) {
        texture->GLTextures();
    } else {
        texture->GLTextures(shapeMipmaps);
    }
    ++creation.textures;
    creation.textureNs += made.nsecsElapsed();
    if (texture->glLoaded)
        idleSince.remove(id);
    return texture->glLoaded;
}

void RhiRenderer::queueIdleTexture(int id, int mipmaps) {
    if (!idleTextureIds.contains(id)) {
        idleTextureIds.insert(id);
        idleTextures.push_back({id, mipmaps});
    }
}

// After the frame is shown, in the idle time before the next tick. Large
// textures (over IdlePartBytes) go in parts: their GPU memory made in one
// idle phase (the allocation, 31 to 40 ms for a 4096 x 4096 RGBA texture
// on the Deck, cannot be split: the CPU's time), their levels copied over
// the next ones as far as the GPU's spare time goes; the others whole, while their
// making and the copy of what they queued (at the measured speed) fit. The
// first item always goes, as the frame's budget makes its first. The
// copies are submitted in a swap chain frame that presents nothing, which
// does not wait for the GPU (an offscreen frame waits for the frame just
// shown: 32 ms a phase on the Deck). Entries made meanwhile are dropped
// first; with none left nothing is submitted.
int RhiRenderer::idleUploads(qint64 cpuNs, qint64 gpuNs) {
    auto textureOf = [](int id) -> Texture * {
        const auto found = TexLib::mtex.find(id);
        return found != TexLib::mtex.end() ? found->second : nullptr;
    };
    for (auto it = idleTextures.begin(); it != idleTextures.end();) {
        const Texture *texture = textureOf(it->id);
        if (texture != nullptr && !texture->glLoaded && texture->loaded && !texture->rhiPartsPending()) {
            ++it;
        } else {
            idleTextureIds.remove(it->id);
            it = idleTextures.erase(it);
        }
    }
    partTextures.erase(std::remove_if(partTextures.begin(), partTextures.end(), [&](int id) {
        const Texture *texture = textureOf(id);
        return texture == nullptr || !texture->rhiPartsPending();
    }), partTextures.end());
    for (auto it = idleSince.begin(); it != idleSince.end();) {
        const Texture *texture = textureOf(it.key());
        if (texture == nullptr || texture->glLoaded)
            it = idleSince.erase(it);
        else
            ++it;
    }
    RhiRenderSurface *s = surface();
    if ((idleTextures.empty() && partTextures.empty()) || rhi == nullptr || cpuNs <= 0 || gpuNs <= 0 || s == nullptr)
        return 0;
    QElapsedTimer clock;
    clock.start();
    const qint64 bytesBefore = RhiTextures::bytesQueued();
    int made = 0;
    auto copyNs = [&] { return qint64(double(RhiTextures::bytesQueued() - bytesBefore) * idleCopyNsPerByte); };
    // The copy's room in bytes, of half the GPU's spare time.
    auto copyRoom = [&] { return qint64(double(gpuNs / 2 - copyNs()) / idleCopyNsPerByte); };
    // Parts of the textures begun before.
    for (int id : partTextures) {
        const qint64 room = copyRoom();
        if (made > 0 && room <= 0)
            break;
        textureOf(id)->uploadRhiParts(std::max<qint64>(room, 1));
        ++made;
    }
    size_t t = 0;
    while (t < idleTextures.size()) {
        const IdleTexture wanted = idleTextures[t];
        Texture *texture = textureOf(wanted.id);
        const bool mipmaps = wanted.mipmaps < 0 ? false : wanted.mipmaps > 0;
        if (texture->rhiUploadBytes() > IdlePartBytes && texture->canUploadRhiParts(mipmaps)) {
            // Its GPU memory now, within the CPU's time (an allocation's
            // time at the copy's speed, roughly as measured on the Deck).
            const qint64 allocationNs = qint64(double(texture->rhiUploadBytes()) * 0.4);
            if (made > 0 && clock.nsecsElapsed() + allocationNs > cpuNs / 2)
                break;
            ++t;
            idleTextureIds.remove(wanted.id);
            if (texture->beginRhiParts(mipmaps)) {
                partTextures.push_back(wanted.id);
                if (copyRoom() > 0)
                    texture->uploadRhiParts(copyRoom());
            }
            ++made;
            continue;
        }
        if (made > 0 && (copyRoom() <= 0 || clock.nsecsElapsed() + copyNs() > cpuNs / 2))
            break;
        ++t;
        idleTextureIds.remove(wanted.id);
        if (wanted.mipmaps < 0)
            texture->GLTextures();
        else
            texture->GLTextures(wanted.mipmaps > 0);
        ++made;
    }
    idleTextures.erase(idleTextures.begin(), idleTextures.begin() + std::ptrdiff_t(t));
    const qint64 bytes = RhiTextures::bytesQueued() - bytesBefore;
    qint64 recordNs = 0;
    QElapsedTimer wait;
    wait.start();
    auto record = [&](QRhiCommandBuffer *cb) {
        QElapsedTimer copy;
        copy.start();
        if (QRhiResourceUpdateBatch *textures = RhiTextures::takeUpdates())
            cb->resourceUpdate(textures);
        recordNs = copy.nsecsElapsed();
    };
    // No frame to submit in: the copies go with the next frame's.
    if (bytes > 0)
        s->submitBetweenFrames(record);
    const qint64 waitNs = wait.nsecsElapsed() - recordNs;
    // The copy's speed for the next time, from batches large enough to tell.
    if (bytes > (1 << 20))
        idleCopyNsPerByte = 0.75 * idleCopyNsPerByte + 0.25 * (double(recordNs) / double(bytes));
    FrameLog::add(FrameLog::IdleMs, clock.nsecsElapsed() / 1e6);
    FrameLog::add(FrameLog::IdleMade, made);
    FrameLog::add(FrameLog::IdleCopyMs, recordNs / 1e6);
    FrameLog::add(FrameLog::IdleWaitMs, waitNs / 1e6);
    return made;
}

QRhiTexture *RhiRenderer::libraryTexture(int textureId, bool &mipmapped) {
    mipmapped = false;
    const auto found = TexLib::mtex.find(textureId);
    if (found == TexLib::mtex.end() || found->second == nullptr)
        return nullptr;
    Texture *texture = found->second;
    TexLib::reloadReleased(texture);
    if (!textureReady(textureId, texture, -1) || texture->tex == nullptr)
        return nullptr;
    const unsigned int handle = texture->tex[0];
    if (TexLib::disabledTextures.value(int(handle), 0) == 1)
        return nullptr;
    mipmapped = RhiTextures::sampledWithMipmaps(handle);
    return RhiTextures::texture(handle);
}

float RhiRenderer::copyFrameForTransmission() {
    // Secondary views and the selection program use no copy: transmissive
    // surfaces there see the environment.
    if (secondaryView || baseProgram != PROGRAM_MAIN || currentTarget != TARGET_VIEW
            || !view.valid())
        return 0.0f;
    RhiRenderSurface *s = surface();
    if (s == nullptr || s->frame().commandBuffer == nullptr)
        return 0.0f;
    flushTarget();
    if (sceneCopy == nullptr || sceneCopy->pixelSize() != view.size
            || sceneCopy->format() != view.color->format()) {
        delete sceneCopy;
        sceneCopy = rhi->newTexture(view.color->format(), view.size, 1,
                                    QRhiTexture::MipMapped | QRhiTexture::UsedWithGenerateMips);
        if (!sceneCopy->create()) {
            delete sceneCopy;
            sceneCopy = nullptr;
            return 0.0f;
        }
    }
    QRhiResourceUpdateBatch *batch = rhi->nextResourceUpdateBatch();
    batch->copyTexture(sceneCopy, view.color);
    batch->generateMips(sceneCopy);
    s->frame().commandBuffer->resourceUpdate(batch);
    return 1.0f + std::floor(std::log2(float(std::max(view.size.width(), view.size.height()))));
}

float RhiRenderer::copyFrameForWater() {
    // Secondary views and the selection program draw water without the
    // bed, as does the setting.
    if (!Settings::boolean("core.rendering.water.depth"))
        return 0.0f;
    const float levels = copyFrameForTransmission();
    if (levels <= 0.0f || !copyDepthForWater())
        return 0.0f;
    return levels;
}

bool RhiRenderer::copyDepthForWater() {
    // The depth texture is the view's depth attachment, so water reads a
    // copy: a pass of its own after the frame so far (flushed by the colour
    // copy) writes each texel's depth to a float texture.
    RhiRenderSurface *s = surface();
    QRhiCommandBuffer *cb = s->frame().commandBuffer;
    WaterDepth &copy = waterDepth;
    if (copy.copy != nullptr && copy.copy->pixelSize() != view.size)
        releaseWaterDepth();
    if (copy.copy == nullptr) {
        static const char *fragment = R"(#version 440
layout(location = 0) out vec4 result;
layout(binding = 0) uniform sampler2D depthTexture;
void main() {
    result = vec4(texelFetch(depthTexture, ivec2(gl_FragCoord.xy), 0).r);
}
)";
        copy.copy = rhi->newTexture(QRhiTexture::R32F, view.size, 1, QRhiTexture::RenderTarget);
        copy.sampler = rhi->newSampler(QRhiSampler::Nearest, QRhiSampler::Nearest, QRhiSampler::None,
                                       QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
        if (!copy.copy->create() || !copy.sampler->create()) {
            releaseWaterDepth();
            return false;
        }
        copy.target = rhi->newTextureRenderTarget({QRhiColorAttachment(copy.copy)});
        copy.pass = copy.target->newCompatibleRenderPassDescriptor();
        copy.target->setRenderPassDescriptor(copy.pass);
        copy.bindings = rhi->newShaderResourceBindings();
        copy.bindings->setBindings({QRhiShaderResourceBinding::sampledTexture(
                0, QRhiShaderResourceBinding::FragmentStage, view.depth, copy.sampler)});
        copy.boundDepth = view.depth;
        copy.pipeline = rhi->newGraphicsPipeline();
        copy.pipeline->setShaderStages(
                {{QRhiShaderStage::Vertex, bakeInline(fullScreenVertex(rhi).constData(), QShader::VertexStage, rhi)},
                 {QRhiShaderStage::Fragment, bakeInline(fragment, QShader::FragmentStage, rhi)}});
        copy.pipeline->setShaderResourceBindings(copy.bindings);
        copy.pipeline->setRenderPassDescriptor(copy.pass);
        if (!copy.target->create() || !copy.bindings->create() || !copy.pipeline->create()) {
            releaseWaterDepth();
            return false;
        }
    }
    if (copy.boundDepth != view.depth) {
        // The view was recreated.
        copy.bindings->setBindings({QRhiShaderResourceBinding::sampledTexture(
                0, QRhiShaderResourceBinding::FragmentStage, view.depth, copy.sampler)});
        copy.bindings->create();
        copy.boundDepth = view.depth;
    }
    cb->beginPass(copy.target, Qt::black, {1.0f, 0});
    cb->setGraphicsPipeline(copy.pipeline);
    cb->setViewport(QRhiViewport(0, 0, view.size.width(), view.size.height()));
    cb->setShaderResources(copy.bindings);
    cb->draw(3);
    cb->endPass();
    return true;
}

void RhiRenderer::releaseWaterDepth() {
    WaterDepth &copy = waterDepth;
    delete copy.pipeline;
    delete copy.bindings;
    delete copy.target;
    delete copy.pass;
    delete copy.sampler;
    delete copy.copy;
    copy = WaterDepth();
}

void RhiRenderer::beginFrameIfNeeded() {
    RhiRenderSurface *s = surface();
    const quint64 serial = s != nullptr ? s->frameSerial() : 0;
    if (serial == frameSerial)
        return;
    frameSerial = serial;
    if (RhiPassTimes *timer = passTimer())
        timer->frame();
    if (traceDraws)
        qInfo().noquote() << "rhi-trace frame uniform bytes" << uniformArena.data.size()
                          << "instance bytes" << instanceArena.data.size();
    uniformArena.data.clear();
    uniformArena.uploaded = 0;
    ++uniformArena.frame;
    instanceArena.data.clear();
    instanceArena.uploaded = 0;
    for (TargetState &state : targets) {
        state.draws.clear();
        state.keys.clear();
        state.bindings.clear();
        state.clearColor = state.clearDepth = false;
    }
    targets[TARGET_VIEW].attachments = &view;
    targets[TargetSelection].attachments = &selection;
    currentTarget = TARGET_VIEW;
    Meshes::collectGarbageRhi();
    // Library textures over their memory budget go (task textures 04), then
    // every released texture with the resource sets made with it: no draw
    // of this frame holds one yet.
    TexLib::residencyFrame();
    forgetRetiredTextures();
    drawUiTextures();
}

bool RhiRenderer::textureComing(const RenderItem *item) const {
    if (item->material.textureId < 0)
        return RhiTextures::evicted(item->material.textureObject);
    const auto found = TexLib::mtex.find(item->material.textureId);
    if (found == TexLib::mtex.end() || found->second == nullptr)
        return false;
    const Texture *texture = found->second;
    return !texture->missing && !texture->error;
}

void RhiRenderer::forgetRetiredTextures() {
    const std::vector<QRhiTexture *> retired = RhiTextures::takeRetired();
    if (retired.empty())
        return;
    forgetResourceSets(QSet<QRhiTexture *>(retired.cbegin(), retired.cend()));
    for (QRhiTexture *texture : retired)
        texture->deleteLater();
}

void RhiRenderer::forgetResourceSets(const QSet<QRhiTexture *> &gone) {
    for (auto it = resourceSets.begin(); it != resourceSets.end();) {
        const BindingKey &key = it->first;
        const bool uses = std::any_of(key.textures.cbegin(), key.textures.cend(),
                                      [&gone](QRhiTexture *texture) { return gone.contains(texture); });
        if (!uses) {
            ++it;
            continue;
        }
        // A program's layout set stays alive: its pipelines are made with it
        // (only its layout counts there, never its textures).
        const bool layout = std::any_of(programs.cbegin(), programs.cend(),
                                        [&it](const std::unique_ptr<RhiProgram> &program) {
                                            return program && program->layout == it->second;
                                        });
        if (layout)
            retiredLayouts.push_back(it->second);
        else if (it->second != nullptr)
            it->second->deleteLater();
        it = resourceSets.erase(it);
    }
}

bool RhiRenderer::createAttachments(Attachments &attachments, QRhiTexture::Format colorFormat,
                                    const QSize &size, QRhiTexture::Flags colorFlags,
                                    QRhiTexture::Format secondFormat,
                                    QRhiTexture::Format thirdFormat,
                                    QRhiTexture::Format fourthFormat) {
    releaseAttachments(attachments);
    attachments.size = size;
    attachments.ownsColor = attachments.ownsDepth = true;
    attachments.colorLayer = attachments.colorLevel = 0;
    if (colorFormat != QRhiTexture::UnknownFormat) {
        attachments.color = rhi->newTexture(colorFormat, size, 1, QRhiTexture::RenderTarget | colorFlags);
        if (!attachments.color->create()) {
            releaseAttachments(attachments);
            return false;
        }
    }
    if (secondFormat != QRhiTexture::UnknownFormat) {
        attachments.color2 = rhi->newTexture(secondFormat, size, 1, QRhiTexture::RenderTarget);
        if (!attachments.color2->create()) {
            releaseAttachments(attachments);
            return false;
        }
    }
    if (thirdFormat != QRhiTexture::UnknownFormat) {
        // With the velocity, motion blur copies the glow (task 38).
        attachments.color3 = rhi->newTexture(thirdFormat, size, 1,
                                             fourthFormat != QRhiTexture::UnknownFormat
                                                     ? QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource
                                                     : QRhiTexture::Flags(QRhiTexture::RenderTarget));
        if (!attachments.color3->create()) {
            releaseAttachments(attachments);
            return false;
        }
    }
    if (fourthFormat != QRhiTexture::UnknownFormat) {
        attachments.color4 = rhi->newTexture(fourthFormat, size, 1, QRhiTexture::RenderTarget);
        if (!attachments.color4->create()) {
            releaseAttachments(attachments);
            return false;
        }
    }
    attachments.depth = rhi->newTexture(QRhiTexture::D32F, size, 1, QRhiTexture::RenderTarget);
    if (!attachments.depth->create()) {
        releaseAttachments(attachments);
        return false;
    }
    return buildTargets(attachments);
}

bool RhiRenderer::buildTargets(Attachments &attachments) {
    for (int clears = 0; clears < 4; ++clears) {
        QRhiTextureRenderTargetDescription description;
        if (attachments.color != nullptr) {
            QRhiColorAttachment color(attachments.color);
            color.setLayer(attachments.colorLayer);
            color.setLevel(attachments.colorLevel);
            if (attachments.color4 != nullptr)
                description.setColorAttachments({color, QRhiColorAttachment(attachments.color2),
                                                 QRhiColorAttachment(attachments.color3),
                                                 QRhiColorAttachment(attachments.color4)});
            else if (attachments.color3 != nullptr)
                description.setColorAttachments({color, QRhiColorAttachment(attachments.color2),
                                                 QRhiColorAttachment(attachments.color3)});
            else if (attachments.color2 != nullptr)
                description.setColorAttachments({color, QRhiColorAttachment(attachments.color2)});
            else
                description.setColorAttachments({color});
        }
        if (attachments.depth != nullptr)
            description.setDepthTexture(attachments.depth);
        QRhiTextureRenderTarget::Flags flags;
        if (!(clears & 1))
            flags |= QRhiTextureRenderTarget::PreserveColorContents;
        if (!(clears & 2))
            flags |= QRhiTextureRenderTarget::PreserveDepthStencilContents;
        QRhiTextureRenderTarget *target = rhi->newTextureRenderTarget(description, flags);
        attachments.passes[clears] = target->newCompatibleRenderPassDescriptor();
        target->setRenderPassDescriptor(attachments.passes[clears]);
        attachments.targets[clears] = target;
        if (!target->create()) {
            releaseAttachments(attachments);
            return false;
        }
    }
    return true;
}

void RhiRenderer::releaseAttachments(Attachments &attachments) {
    QRhiRenderPassDescriptor *pass = attachments.pipelinePass();
    if (pass != nullptr) {
        for (auto it = pipelines.begin(); it != pipelines.end(); ) {
            if (it->first.pass == pass) {
                delete it->second;
                it = pipelines.erase(it);
            } else {
                ++it;
            }
        }
    }
    delete attachments.skyTarget;
    delete attachments.skyPass;
    attachments.skyTarget = nullptr;
    attachments.skyPass = nullptr;
    for (int clears = 0; clears < 4; ++clears) {
        delete attachments.targets[clears];
        delete attachments.passes[clears];
        attachments.targets[clears] = nullptr;
        attachments.passes[clears] = nullptr;
    }
    if (attachments.ownsColor) {
        delete attachments.color;
        delete attachments.color2;
        delete attachments.color3;
        delete attachments.color4;
    }
    attachments.color2 = attachments.color3 = attachments.color4 = nullptr;
    if (attachments.ownsDepth)
        delete attachments.depth;
    attachments.color = attachments.depth = nullptr;
    attachments.size = QSize();
}

bool RhiRenderer::ensureViewTarget(const QSize &size) {
    // HDR draws into floats; ambient occlusion needs the ambient light
    // share, bloom the glow (and, as its outputs are numbered, the ambient
    // share before it).
    const QRhiTexture::Format format = viewFormat();
    // The velocity (task 38) after the glow and the ambient share: with it
    // both exist, so the outputs keep their numbers.
    const bool velocity = tracksMotion();
    const bool glow = bloomEnabled() || velocity;
    const bool ambient = ambientOcclusionQuality() > 0 || glow;
    if (view.valid() && view.size == size && view.color->format() == format
            && (view.color2 != nullptr) == ambient && (view.color3 != nullptr) == glow
            && (view.color4 != nullptr) == velocity)
        return true;
    delete presentBindings;
    presentBindings = nullptr;
    releaseAmbientOcclusion();
    releaseBloom();
    releaseGlowClear();
    // Everything else drawing into or reading the view's textures: the new
    // ones can take the old ones' addresses, so a pointer comparison would
    // keep targets and resource sets of deleted textures (changing tone
    // mapping, which keeps the size, crashed; user, 2026-10-12).
    releaseLightShafts();
    releaseFog();
    releaseRain();
    releaseExhaust();
    // The clouds' maps (weather, cover, shadow, the sky's light) read none of
    // them and stay: released with them, a resized window's frame lost its
    // cloud shadows (user, 2026-10-14).
    releaseMainCloudView();
    // Auto exposure keeps its last measurement: a resized view is the same
    // scene (dropped, it eased towards no correction until the next one).
    const bool measured = luminance.measured;
    const float measuredLog2 = luminance.measuredLog2;
    releaseLuminance();
    luminance.measured = measured;
    luminance.measuredLog2 = measuredLog2;
    waterDepth.boundDepth = nullptr;
    depthProbe.boundDepth = nullptr;
    releaseMotionBlur();
    return createAttachments(view, format, size, QRhiTexture::UsedAsTransferSource,
                             ambient ? QRhiTexture::RGBA8 : QRhiTexture::UnknownFormat,
                             glow ? QRhiTexture::RGBA16F : QRhiTexture::UnknownFormat,
                             velocity ? velocityFormat() : QRhiTexture::UnknownFormat);
}

void RhiRenderer::releaseGlowClear() {
    delete glowClear;
    delete glowClearPass;
    glowClear = nullptr;
    glowClearPass = nullptr;
    delete velocityClear;
    delete velocityClearPass;
    velocityClear = nullptr;
    velocityClearPass = nullptr;
}

bool RhiRenderer::targetReady() {
    RhiRenderSurface *s = surface();
    if (s == nullptr || s->frame().commandBuffer == nullptr)
        return false;
    if (currentTarget == TARGET_VIEW)
        return ensureViewTarget(s->frame().pixelSize);
    const Attachments *attachments = targets[currentTarget].attachments;
    return attachments != nullptr && attachments->valid();
}

RhiRenderer::TargetState &RhiRenderer::target() {
    return targets[currentTarget];
}

void RhiRenderer::bindTarget(Target target) {
    beginFrameIfNeeded();
    if (currentTarget != target)
        flushTarget();
    currentTarget = target;
}

bool RhiRenderer::beginSelection(int width, int height) {
    beginFrameIfNeeded();
    if (!targetReady() && currentTarget == TARGET_VIEW)
        return false;
    selectionFlush = true;
    flushTarget();
    selectionFlush = false;
    const QSize size(std::max(1, width), std::max(1, height));
    if ((!selection.valid() || selection.size != size)
            && !createAttachments(selection, QRhiTexture::R32UI, size,
                                  QRhiTexture::UsedAsTransferSource))
        return false;
    std::copy(viewportRect, viewportRect + 4, selectionViewport);
    setViewport(0, 0, size.width(), size.height());
    currentTarget = TargetSelection;
    selectionDebugDraws.clear();
    TargetState &state = target();
    state.clearColor = state.clearDepth = true;
    state.color = Qt::black;
    selectionRead = false;
    selectionIds.clear();
    return true;
}

QString RhiRenderer::selectionDebugInfo(quint32 id) const {
    const SelectionIdCodec::DecodedSelection decoded = SelectionIdCodec::decode(id);
    if (!decoded.valid || decoded.kind != SelectionIdCodec::Kind::DebugDraw)
        return QString();
    if (decoded.primaryId >= selectionDebugDraws.size())
        return QString("draw %1: the last selection pass made only %2")
                .arg(decoded.primaryId).arg(selectionDebugDraws.size());
    const SelectionDebugDraw &d = selectionDebugDraws[decoded.primaryId];
    static const char *const PassNames[PASS_COUNT] = {"sky", "distant", "terrain", "opaque", "alpha test",
                                                      "blended", "overlay", "water", "transmission", "ui"};
    const char *passName = d.pass >= 0 && d.pass < PASS_COUNT ? PassNames[d.pass] : "unknown";
    // Where the first instance is and how large its axes are (a broken
    // transform shows here).
    const float *m = d.matrix;
    bool finite = true;
    for (float value : d.matrix)
        finite = finite && std::isfinite(value);
    const auto axis = [m](int c) {
        return std::sqrt(m[c * 4] * m[c * 4] + m[c * 4 + 1] * m[c * 4 + 1] + m[c * 4 + 2] * m[c * 4 + 2]);
    };
    QString texture = "untextured";
    if (d.textured && d.textureId >= 0) {
        const auto found = TexLib::mtex.find(d.textureId);
        texture = found != TexLib::mtex.end() && found->second != nullptr
                ? QString("texture \"%1\"").arg(found->second->pathid)
                : QString("texture %1 (no longer in the library)").arg(d.textureId);
    } else if (d.textured) {
        texture = QString("texture object %1").arg(d.textureObject);
    }
    // Where the mesh's data lies, and whether this draw reads past it.
    const Meshes::RhiPlace &p = d.place;
    const auto storage = [](int chunk, quint32 offset, quint32 size, const char *what) {
        if (size == 0)
            return QString("no %1 storage").arg(what);
        if (chunk == -1)
            return QString("a %1 buffer of its own, %2 bytes").arg(what).arg(size);
        if (chunk == -2)
            return QString("%1 bytes at %2 of a %3 chunk its pool no longer has").arg(size).arg(offset).arg(what);
        return QString("%1 bytes at %2 of %3 chunk %4").arg(size).arg(offset).arg(what).arg(chunk);
    };
    static const char *const FormatNames[] = {"float", "terrain height-normal", "buffer"};
    const int format = int(p.format);
    QString mesh = QString("mesh %1/%2").arg(d.range.handle.index).arg(d.range.handle.generation);
    if (!p.live) {
        mesh += " (released since)";
    } else {
        mesh += QString(", %1 vertices of %2 floats, %3 vertex bytes in %4")
                        .arg(format >= 0 && format < 3 ? FormatNames[format] : "unknown")
                        .arg(int(p.layout)).arg(p.vertexBytes)
                        .arg(storage(p.vertexChunk, p.vertexOffset, p.vertexSize, "vertex"));
        const RenderItem::Mesh &r = d.range;
        const bool floats = p.format == MeshData::FloatLayout;
        const quint64 stride = quint64(std::max(1, int(p.layout))) * sizeof(float);
        if (!r.indexed) {
            const quint64 end = (quint64(r.first) + r.count) * stride;
            mesh += QString("; draws vertices %1 to %2").arg(r.first).arg(quint64(r.first) + r.count);
            if (floats)
                mesh += end <= quint64(p.vertexBytes) ? QString(", within its data")
                        : end <= p.vertexSize ? QString(", past its data by %1 bytes, within its storage")
                                                        .arg(end - quint64(p.vertexBytes))
                                              : QString(", PAST ITS STORAGE by %1 bytes").arg(end - p.vertexSize);
        } else {
            Meshes::RhiPlace indices = p;
            if (p.sharedIndices.valid()) {
                const Meshes::RhiPlace shared = Meshes::rhiPlace(p.sharedIndices);
                indices.indexChunk = shared.vertexChunk;
                indices.indexOffset = shared.vertexOffset;
                indices.indexSize = shared.vertexSize;
            }
            const quint64 indexSize = r.indexType == RenderItem::INDEX_U32 ? 4 : 2;
            const quint64 end = quint64(r.indexOffset) + quint64(r.count) * indexSize;
            mesh += QString("; draws %1 indices (%2-bit) from byte %3, base vertex %4, indices in %5%6")
                            .arg(r.count).arg(indexSize * 8).arg(r.indexOffset).arg(r.baseVertex)
                            .arg(storage(indices.indexChunk, indices.indexOffset, indices.indexSize, "index"))
                            .arg(p.sharedIndices.valid() ? QString(" (mesh %1's)").arg(p.sharedIndices.index)
                                                         : QString());
            mesh += end <= indices.indexSize ? QString(", within it")
                                             : QString(", PAST IT by %1 bytes").arg(end - indices.indexSize);
        }
    }
    return QString("draw %1 of %2 in the selection pass: %3, %4 pass, %5 instance(s) from (%6, %7, %8) m, "
                   "axes %9 %10 %11%12; %13; %14")
            .arg(decoded.primaryId).arg(selectionDebugDraws.size())
            .arg(RenderStats::categoryName(static_cast<RenderStats::Category>(d.category))).arg(passName)
            .arg(d.instances).arg(m[12], 0, 'f', 1).arg(m[13], 0, 'f', 1).arg(m[14], 0, 'f', 1)
            .arg(axis(0), 0, 'g', 4).arg(axis(1), 0, 'g', 4).arg(axis(2), 0, 'g', 4)
            .arg(finite ? QString() : QString(" (NOT FINITE)"))
            .arg(texture).arg(mesh);
}

quint32 RhiRenderer::readSelection(int x, int y) {
    if (!selection.valid() || x < 0 || y < 0 || x >= selection.size.width()
            || y >= selection.size.height())
        return 0;
    if (!selectionRead) {
        selectionRead = true;
        const int previous = currentTarget;
        currentTarget = TargetSelection;
        flushTarget();
        currentTarget = previous;
        RhiRenderSurface *s = surface();
        if (s == nullptr || s->frame().commandBuffer == nullptr)
            return 0;
        // The ids are needed now: wait for the GPU, which completes the
        // readback within the frame.
        QRhiReadbackResult result;
        QRhiResourceUpdateBatch *batch = rhi->nextResourceUpdateBatch();
        batch->readBackTexture(QRhiReadbackDescription(selection.color), &result);
        s->frame().commandBuffer->resourceUpdate(batch);
        debugCount("call finish (selection)");
        rhi->finish();
        selectionIds = result.data;
        if (traceDraws) {
            int nonZero = 0;
            for (qsizetype i = 0; i + 4 <= selectionIds.size(); i += 4)
                nonZero += selectionIds.at(i) || selectionIds.at(i + 1) || selectionIds.at(i + 2)
                        || selectionIds.at(i + 3);
            qInfo().noquote() << "rhi-trace selection read bytes" << selectionIds.size() << "of"
                              << qsizetype(selection.size.width()) * selection.size.height() * 4
                              << "non-zero ids" << nonZero;
        }
    }
    if (selectionIds.size() < qsizetype(selection.size.width()) * selection.size.height() * 4)
        return 0;
    // Rows come top first unless the backend's framebuffer has y up.
    const int row = rhi->isYUpInFramebuffer() ? y : selection.size.height() - 1 - y;
    quint32 id = 0;
    std::memcpy(&id, selectionIds.constData()
                + (qsizetype(row) * selection.size.width() + x) * 4, sizeof(id));
    return id;
}

void RhiRenderer::endSelection() {
    if (currentTarget == TargetSelection)
        flushTarget();
    currentTarget = TARGET_VIEW;
    setViewport(selectionViewport[0], selectionViewport[1], selectionViewport[2],
                selectionViewport[3]);
}

void RhiRenderer::createShadowMaps(int nearSize, int middleSize, int farSize, int divisor) {
    beginFrameIfNeeded();
    const int sizes[3] = {nearSize, middleSize, farSize};
    dynamicDivisor = std::clamp(divisor, 1, 2);
    for (int map = 0; map < 3; ++map) {
        // The static map is its cache (beginShadowCache), at this size; the
        // frame's map holds what moves (task 48).
        staticSizes[map] = std::max(1, sizes[map]);
        const int dynamicSize = std::max(1, staticSizes[map] / dynamicDivisor);
        const QSize size(dynamicSize, dynamicSize);
        if (!shadowMaps[map].valid() || shadowMaps[map].size != size)
            createAttachments(shadowMaps[map], QRhiTexture::UnknownFormat, size, {});
        shadowMaps[map].openGlRows = true;
        targets[TARGET_SHADOW_NEAR + map].attachments = &shadowMaps[map];
    }
    // The cab's (16 MB at 2048): 2048 (cabShadowSize).
    const QSize cabSize(cabShadowSize(), cabShadowSize());
    if (!cabShadowMap.valid() || cabShadowMap.size != cabSize)
        createAttachments(cabShadowMap, QRhiTexture::UnknownFormat, cabSize, {});
    cabShadowMap.openGlRows = true;
    targets[TARGET_SHADOW_CAB].attachments = carShadow && carShadowMap.valid() ? &carShadowMap : &cabShadowMap;
}

int RhiRenderer::frameShadowMapSize(int map) const {
    return map >= 0 && map < 3 ? std::max(1, staticSizes[map] / dynamicDivisor) : 0;
}

bool RhiRenderer::beginShadowCache(int map) {
    beginFrameIfNeeded();
    if (map < 0 || map > 5)
        return false;
    flushTarget();
    Attachments &cache = shadowCaches[map];
    const int side = staticSizes[map % 3];
    const QSize size(side, side);
    if ((!cache.valid() || cache.size != size)
            && !createAttachments(cache, QRhiTexture::UnknownFormat, size, {}))
        return false;
    // Rows as the maps have them: the readers take both with one matrix.
    cache.openGlRows = true;
    targets[TargetShadowCache + map].attachments = &cache;
    currentTarget = TargetShadowCache + map;
    TargetState &state = target();
    state.clearColor = false;
    state.clearDepth = true;
    setViewport(0, 0, size.width(), size.height());
    return true;
}

QRhiTexture *RhiRenderer::staticShadowDepth(int map) const {
    const Attachments &cache = shadowCaches[map];
    return cache.valid() ? cache.depth : dummyDepth;
}

// The volumetric light shafts march the far maps through the air around
// the camera.
bool RhiRenderer::farShadowInAir() const {
    return Game::lightShafts == 2;
}

QRhiTexture *RhiRenderer::dynamicShadowDepth(int map) const {
    return shadowMaps[map].valid() ? shadowMaps[map].depth : dummyDepth;
}

// The cab's map's size: TSRE_CAB_SHADOW_SIZE (512 to 4096), else 2048
// whatever the near map's size (task renderer 50, the user, 2026-11-24:
// cached, it is drawn only when it changes; the setting Interior shadows
// chooses its filter). It followed the near map's dynamic size before
// (task 48: 2048 at a 4096 near map with half-size dynamic maps).
int RhiRenderer::cabShadowSize() const {
    static const int forced = [] {
        bool ok = false;
        const int s = qEnvironmentVariable("TSRE_CAB_SHADOW_SIZE").toInt(&ok);
        return ok ? std::clamp(s, 512, 4096) : 0;
    }();
    return forced > 0 ? forced : 2048;
}

// The car's map (task renderer 49): made the first time the camera is in a
// car, made again when the cab's size changed; drawn with the cab map's
// pipelines (the same depth format: compatible passes).
void RhiRenderer::setCarShadowMap(bool car) {
    carShadow = car;
    if (car) {
        const QSize size(cabShadowWidth(), cabShadowHeight());
        if (!carShadowMap.valid() || carShadowMap.size != size) {
            beginFrameIfNeeded();
            // Its release leaves the cab's pipelines alone.
            carShadowMap.sharedPass = nullptr;
            if (!createAttachments(carShadowMap, QRhiTexture::UnknownFormat, size, {}))
                carShadow = false;
            carShadowMap.openGlRows = true;
        }
        carShadowMap.sharedPass = cabShadowMap.valid() ? cabShadowMap.passes[0] : nullptr;
    }
    targets[TARGET_SHADOW_CAB].attachments = carShadow ? &carShadowMap : &cabShadowMap;
}

// A car's map: TSRE_CAR_SHADOW_SIZE texels along (512 to 8192), a quarter
// of that across; else twice as long as the cab's is wide, as many texels
// as the cab's (4096 x 1024 at a 2048 cab map: 6 mm texels over a Bhp's
// 24 m; the user, 2026-11-24: 2048 x 512 had a quarter of the cab's).
// Its drawing is fill-bound (a coach's floors, seats and roofs over each
// other): 4096 x 1024 cost 4.4 ms of the Deck's GPU, 2048 x 512 1.1 ms,
// with the whole column every frame (task renderer 49); cached, only when
// it is drawn again (task 50).
static int carShadowLength(int cabSize) {
    static const int forced = [] {
        bool ok = false;
        const int s = qEnvironmentVariable("TSRE_CAR_SHADOW_SIZE").toInt(&ok);
        return ok ? std::clamp(s, 512, 8192) : 0;
    }();
    return forced > 0 ? forced : std::min(2 * cabSize, 8192);
}

// The cab's or car's map holding the train alone (task renderer 50): the
// train's own casters into the bound target (the cab's), when its cache asks.
void RhiRenderer::renderTrainShadowCasters(const std::vector<const void *> &cars, float range, int statsSlot,
                                           const float *viewProjection) {
    beginFrameIfNeeded();
    if (!targetReady())
        return;
    planTrainCasters(cars, true, range, viewProjection);
    recordCasters(statsSlot);
}

// The trains passing through its column: planned every frame, drawn into
// their own small map only when there are any (none, nothing bound, cleared
// or read). With the cab map's pipelines (a compatible pass).
int RhiRenderer::renderPassingShadowCasters(const std::vector<const void *> &cars, float range, int statsSlot,
                                            const float *viewProjection) {
    beginFrameIfNeeded();
    planTrainCasters(cars, false, range, viewProjection);
    if (shadowCasters.empty())
        return 0;
    const QSize size(std::max(1, cabShadowWidth() / 2), std::max(1, cabShadowHeight() / 2));
    if (!passingShadowMap.valid() || passingShadowMap.size != size) {
        passingShadowMap.sharedPass = nullptr;
        if (!createAttachments(passingShadowMap, QRhiTexture::UnknownFormat, size, {}))
            return 0;
        passingShadowMap.openGlRows = true;
    }
    passingShadowMap.sharedPass = cabShadowMap.valid() ? cabShadowMap.passes[0] : nullptr;
    targets[TARGET_SHADOW_PASSING].attachments = &passingShadowMap;
    bindTarget(TARGET_SHADOW_PASSING);
    clear(true, true);
    setViewport(0, 0, size.width(), size.height());
    if (!targetReady())
        return 0;
    recordCasters(statsSlot);
    return int(shadowCasters.size());
}

int RhiRenderer::cabShadowWidth() const {
    return carShadow ? carShadowLength(cabShadowSize()) : cabShadowSize();
}

int RhiRenderer::cabShadowHeight() const {
    return carShadow ? std::max(1, carShadowLength(cabShadowSize()) / 4) : cabShadowSize();
}

bool RhiRenderer::enclosureTarget(int which) const {
    return which == TargetEnclosure || which == TargetEnclosureFar || which == TargetEnclosureBottom
            || which == TargetEnclosureFarBottom;
}

bool RhiRenderer::beginSkyEnclosure(int size, int map) {
    beginFrameIfNeeded();
    flushTarget();
    if (map < 0 || map > 3)
        return false;
    Attachments *maps[4] = {&enclosureMap, &enclosureFarMap, &enclosureBottomMap, &enclosureFarBottomMap};
    const int which[4] = {TargetEnclosure, TargetEnclosureFar, TargetEnclosureBottom, TargetEnclosureFarBottom};
    Attachments &attachments = *maps[map];
    const QSize pixels(std::max(1, size), std::max(1, size));
    if ((!attachments.valid() || attachments.size != pixels)
            && !createAttachments(attachments, QRhiTexture::UnknownFormat, pixels, {}))
        return false;
    // Rows in OpenGL's order, as the shadow maps: the lit shaders look it up
    // the same way.
    attachments.openGlRows = true;
    targets[which[map]].attachments = &attachments;
    currentTarget = which[map];
    TargetState &state = target();
    state.clearColor = false;
    state.clearDepth = true;
    setViewport(0, 0, pixels.width(), pixels.height());
    if (map == 0)
        enclosureDrawn = true;
    else if (map == 1)
        enclosureFarDrawn = true;
    // A map drawn anew: its openness waits for its view from below.
    if (map < 2)
        enclosureOpen[map].valid = false;
    return true;
}

void RhiRenderer::renderEnclosureCasters(float range, int statsSlot, const float *viewProjection, float minRadius) {
    beginFrameIfNeeded();
    if (!enclosureTarget(currentTarget) || !targetReady())
        return;
    // Both views, from above and below, take alpha-tested and blended
    // surfaces (thin roofs; track beds, tunnel tubes).
    planShadowCasters(range, viewProjection, true, minRadius);
    recordCasters(statsSlot);
}

namespace {

// How open the sky is around a point of an enclosure map, from 8 rays out
// to the radius over the maps: under cover a ray goes on; at the first
// column without cover it finds an opening if that column's surface lies
// low in the space under the cover here (the cutting at a tunnel's portal,
// the ground beside a viaduct or a bridge), and is blocked if it rises
// nearly to the cover (the rock beside a tunnel). An opening adds the more
// light the nearer it is. A column has cover where its highest surface (the
// map from above) lies more than 3 m over its floor: its lowest surface (the
// view from below, its rows the other way round), or for points on and over
// the ground no deeper than just under the ground (the terrain's heights).
// Both are kept: the openness from the floor on the ground for points over
// it, from the lowest for points under it (a tunnel, under a hill or a house
// on it).
const char *OpennessFragment = R"(#version 440
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 result;
layout(std140, binding = 0) uniform Openness {
    vec4 params; // radius (map coordinates), metres per depth unit, 1 with the ground
};
layout(binding = 1) uniform sampler2D topMap;
layout(binding = 2) uniform sampler2D bottomMap;
// The terrain's heights under the map, metres over its middle height; below
// -10000 where none is loaded.
layout(binding = 3) uniform sampler2D groundMap;

const int Steps = 12;
// An opening's surface lies within 5 m of the floor, or in the lower 60 %
// of the space between the floor and the cover over it. (The floor is the
// lowest surface: by a river, the river bed under a bridge lies well below
// the ground its arches stand on; measured from it alone, the fields beside
// the bridge rose like walls, user 2026-10-12.)
const float OpeningHeight = 5.0;
const float OpeningShare = 0.6;
// A hollow deeper than this under its cover is measured from this deep: the
// lowest surface the view from below finds can lie far under the floor one
// stands on (ground under a hollow embankment or station shape, objects sunk
// under the terrain). From 14 m under a platform roof at Prudnik the tracks
// beside it rose like walls: no opening found, the platform deep and black
// with the sun kept out, the rest of the roof open (the user, 2026-10-28).
// Light comes in under cover from the sides; deeper floors do not move them.
// (The floor on the ground keeps buried objects out now; this stays for the
// lowest floor's openness.)
const float DeepestHollow = 10.0;
// The floor on the ground lies no deeper than this under it (track beds and
// ballast sunk a little into the terrain).
const float GroundMargin = 1.0;
// params.x, the rays' reach, is this many metres (RouteEditorGLWidget's
// OpenRadius).
const float RadiusMetres = 30.0;

bool opening(float surfaceOverFloor, float coverOverFloor) {
    return surfaceOverFloor < max(OpeningHeight, OpeningShare * coverOverFloor);
}

float topAt(vec2 p) { return textureLod(topMap, p, 0.0).r; }
float bottomAt(vec2 p) { return textureLod(bottomMap, vec2(p.x, 1.0 - p.y), 0.0).r; }

// The ground's height under a column as the view from below has it (both
// views start the same distance from the map's middle height: a top's is 1
// less its depth from above), or -1 without the ground's heights.
float groundAt(vec2 p) {
    if (params.z <= 0.0)
        return -1.0;
    float height = textureLod(groundMap, p, 0.0).r;
    return height < -10000.0 ? -1.0 : 0.5 + height / params.y;
}

// A column's floor: its lowest surface (the view from below); on the ground
// (ground true) no deeper than GroundMargin under it: for what stands on
// and over the ground, what lies under the terrain is buried. An embankment
// shape sunk under a Prudnik platform was the floor of the open platform
// beside a roof: a hollow there, dark (no opening found from that deep),
// and the roof's edge over it darkened the sunlit platform under its eave
// in a block of the embankment's outline (the user, 2026-10-28).
float floorAt(vec2 p, bool ground) {
    float lowest = bottomAt(p);
    float g = ground ? groundAt(p) : -1.0;
    return g < 0.0 ? lowest : max(lowest, g - GroundMargin / params.y);
}

// A column without cover: open sky (1), unless it is solid ground rising
// nearly to the cover of a hollow beside it (the rock beside a tunnel, where
// points moved off the walls land): 0. (All of them 0 darkened the ground
// along a viaduct's footprint: filtered against the hollow's value under
// the deck, user 2026-10-12.)
float uncovered(vec2 p, float top, float step, bool ground) {
    for (int d = 0; d < 8; ++d) {
        float angle = float(d) * 0.785398;
        for (int s = 1; s <= 2; ++s) {
            vec2 q = p + vec2(cos(angle), sin(angle)) * step * float(s);
            float floorThere = floorAt(q, ground);
            float coverThere = (1.0 - topAt(q) - floorThere) * params.y;
            if (coverThere > 3.0 && !opening((1.0 - top - floorThere) * params.y, coverThere))
                return 0.0;
        }
    }
    return 1.0;
}

// How open the sky is over this column, from its floor (floorAt, its depth
// in the view from below: floorHere).
float openness(float topHere, bool ground, out float floorHere) {
    float floorDepth = floorAt(uv, ground);
    floorHere = floorDepth;
    // Points in a hollow (cover over a floor) look for openings; in columns
    // without cover the floor is the top itself.
    float coverHere = (1.0 - topHere - floorDepth) * params.y;
    if (coverHere > DeepestHollow) {
        floorDepth = 1.0 - topHere - DeepestHollow / params.y;
        coverHere = DeepestHollow;
    }
    float hollow = smoothstep(2.0, 4.0, coverHere);
    // Steps of about 1.5 m (the rays' are 2.5 m).
    float open = hollow < 1.0 ? uncovered(uv, topHere, params.x / float(Steps) * 0.6, ground) : 1.0;
    if (hollow <= 0.0)
        return open;
    float light = 0.0;
    for (int d = 0; d < 8; ++d) {
        float angle = float(d) * 0.785398 + 0.2;
        vec2 direction = vec2(cos(angle), sin(angle)) * (params.x / float(Steps));
        for (int s = 1; s <= Steps; ++s) {
            vec2 q = uv + direction * float(s);
            float top = topAt(q);
            // The views from above and below start the same distance from
            // the map's middle height: the top there over the floor here.
            // A column whose top lies low is open above it, whatever lies
            // under it: tracks over an underpass are a hollow too (their
            // highest surface over the underpass floor), and a ray walked on
            // over them as if still under the roof (2026-10-28).
            if (opening((1.0 - top - floorDepth) * params.y, coverHere)) {
                // Falling off as an opening's view does with distance.
                float near = 1.0 - float(s - 1) / float(Steps);
                light += near * near;
                break;
            }
            // High and over a hollow: the cover goes on.
            if ((1.0 - top - floorAt(q, ground)) * params.y > 3.0)
                continue;
            // High and solid: a wall.
            break;
        }
    }
    // Two open sides near by (a viaduct's arches) light it fully.
    return mix(open, clamp(light * 0.5, 0.0, 1.0), hollow);
}

void main() {
    float topHere = topAt(uv);
    // How far in under cover (g, read by the lit shaders): the distance to
    // the nearest column whose top lies more than 2 m under this column's
    // (the cover's edge), out to 4.5 m (1), from 16 directions in 0.5 m
    // steps. From the tops alone, for every column: the view from below plays
    // no part, so what lies under the ground (an embankment shape sunk under
    // the terrain at Prudnik) does not count; the lit shaders take it only
    // where cover lies over the point itself. The shade's colour and light
    // change from it, gradually from a roof's edge in (the user,
    // 2026-10-28). (A share of the points around stayed near 1 at an edge: a
    // hard, stepped change there under the eave of a roof.)
    // Ground at the foot of a higher cover (open ground beside a roof or a
    // wall: a top more than 2 m higher within 2.5 m, a map texel and more)
    // is not under it: 0. With no lower edge around it, it read 1, and the
    // texture's filter carried that into the roof's edge beside it, in the
    // map's blocks (a sunlit strip under an eave at Prudnik).
    float around;
    {
        float step = params.x / RadiusMetres * 0.5;
        float nearest = 4.5;
        bool foot = false;
        for (int d = 0; d < 16 && !foot; ++d) {
            vec2 direction = vec2(cos(float(d) * 0.392699), sin(float(d) * 0.392699)) * step;
            for (int s = 1; s <= 9; ++s) {
                float metres = float(s) * 0.5;
                float rise = (topHere - topAt(uv + direction * float(s))) * params.y;
                if (metres <= 2.5 && rise > 2.0) {
                    foot = true;
                    break;
                }
                if (metres - 0.25 < nearest && rise < -2.0)
                    nearest = metres - 0.25;
                if (metres > 2.5 && metres - 0.25 >= nearest)
                    break;
            }
        }
        around = foot ? 0.0 : nearest / 4.5;
    }
    // The openness from the floor on the ground (r), for points over it, and
    // from the lowest floor (a), for points under it: a tunnel under a hill
    // or a house on it, an underpass under a platform. b: the floor on the
    // ground's height over the map's middle height (m), for the lit shaders
    // to tell which (ShadowSampling.glsl, pointOpenness): smooth as the
    // ground, also across a roof's edge.
    float floorOnGround, unused;
    float onGround = openness(topHere, true, floorOnGround);
    float lowest = params.z > 0.0 ? openness(topHere, false, unused) : onGround;
    result = vec4(onGround, around, (floorOnGround - 0.5) * params.y, lowest);
}
)";


}

void RhiRenderer::finishSkyEnclosure(bool far, float radius, float metresPerDepth, const float *ground,
                                      int groundSize) {
    beginFrameIfNeeded();
    // The view from below.
    flushTarget();
    RhiRenderSurface *s = surface();
    if (s == nullptr || s->frame().commandBuffer == nullptr)
        return;
    Attachments &top = far ? enclosureFarMap : enclosureMap;
    Attachments &bottom = far ? enclosureFarBottomMap : enclosureBottomMap;
    if (!top.valid() || !bottom.valid())
        return;
    EnclosureOpenness &o = enclosureOpen[far ? 1 : 0];
    constexpr int Size = 256;
    if (o.texture == nullptr) {
        // Half floats: b holds a height in metres.
        o.texture = rhi->newTexture(QRhiTexture::RGBA16F, QSize(Size, Size), 1, QRhiTexture::RenderTarget);
        o.uniforms = rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 16);
        if (!o.texture->create() || !o.uniforms->create()) {
            releaseEnclosureOpenness();
            return;
        }
        o.target = rhi->newTextureRenderTarget({QRhiColorAttachment(o.texture)});
        o.pass = o.target->newCompatibleRenderPassDescriptor();
        o.target->setRenderPassDescriptor(o.pass);
        if (!o.target->create()) {
            releaseEnclosureOpenness();
            return;
        }
    }
    // The ground's heights: half floats (a decimetre or two near the map's
    // middle height); a texel bound without them.
    const bool hasGround = ground != nullptr && groundSize > 0;
    const QSize groundPixels = hasGround ? QSize(groundSize, groundSize) : QSize(1, 1);
    if (o.ground == nullptr || (hasGround && o.ground->pixelSize() != groundPixels)) {
        // The bindings go with it (a new texture may take the old one's place).
        delete o.bindings;
        o.bindings = nullptr;
        delete o.ground;
        const auto format = rhi->isTextureFormatSupported(QRhiTexture::R16F) ? QRhiTexture::R16F
                                                                               : QRhiTexture::R32F;
        o.ground = rhi->newTexture(format, groundPixels);
        if (!o.ground->create()) {
            releaseEnclosureOpenness();
            return;
        }
    }
    if (o.bindings == nullptr || o.boundTop != top.depth || o.boundBottom != bottom.depth
            || o.boundGround != o.ground) {
        delete o.bindings;
        const auto fragment = QRhiShaderResourceBinding::FragmentStage;
        o.bindings = rhi->newShaderResourceBindings();
        o.bindings->setBindings({QRhiShaderResourceBinding::uniformBuffer(0, fragment, o.uniforms),
                                 QRhiShaderResourceBinding::sampledTexture(1, fragment, top.depth,
                                                                           sampler(false, true, true)),
                                 QRhiShaderResourceBinding::sampledTexture(2, fragment, bottom.depth,
                                                                           sampler(false, true, true)),
                                 QRhiShaderResourceBinding::sampledTexture(3, fragment, o.ground,
                                                                           sampler(false, true))});
        o.bindings->create();
        o.boundTop = top.depth;
        o.boundBottom = bottom.depth;
        o.boundGround = o.ground;
    }
    if (opennessPipeline == nullptr) {
        static QShader vertex, fragment;
        if (!vertex.isValid()) {
            vertex = bakeInline(fullScreenVertex(rhi).constData(), QShader::VertexStage, rhi);
            fragment = bakeInline(OpennessFragment, QShader::FragmentStage, rhi);
        }
        opennessPipeline = rhi->newGraphicsPipeline();
        opennessPipeline->setShaderStages({{QRhiShaderStage::Vertex, vertex}, {QRhiShaderStage::Fragment, fragment}});
        opennessPipeline->setShaderResourceBindings(o.bindings);
        opennessPipeline->setRenderPassDescriptor(o.pass);
        if (!opennessPipeline->create()) {
            delete opennessPipeline;
            opennessPipeline = nullptr;
            return;
        }
    }
    const float params[4] = {radius, metresPerDepth, hasGround ? 1.0f : 0.0f, 0.0f};
    QRhiResourceUpdateBatch *batch = rhi->nextResourceUpdateBatch();
    if (hasGround) {
        const size_t count = size_t(groundSize) * groundSize;
        QByteArray bytes;
        if (o.ground->format() == QRhiTexture::R16F) {
            bytes.resize(int(count * sizeof(qfloat16)));
            qfloat16 *out = reinterpret_cast<qfloat16 *>(bytes.data());
            for (size_t i = 0; i < count; ++i)
                out[i] = qfloat16(std::clamp(ground[i], EnclosureNoGround, 60000.0f));
        } else {
            bytes = QByteArray(reinterpret_cast<const char *>(ground), int(count * sizeof(float)));
        }
        batch->uploadTexture(o.ground, QRhiTextureUploadEntry(0, 0, QRhiTextureSubresourceUploadDescription(bytes)));
    }
    batch->updateDynamicBuffer(o.uniforms, 0, sizeof(params), params);
    QRhiCommandBuffer *cb = s->frame().commandBuffer;
    cb->beginPass(o.target, Qt::black, {1.0f, 0}, batch);
    cb->setGraphicsPipeline(opennessPipeline);
    cb->setViewport(QRhiViewport(0, 0, float(Size), float(Size)));
    cb->setShaderResources(o.bindings);
    cb->draw(3);
    cb->endPass();
    o.valid = true;
}

void RhiRenderer::releaseEnclosureOpenness() {
    for (EnclosureOpenness &o : enclosureOpen) {
        delete o.bindings;
        delete o.target;
        delete o.pass;
        delete o.uniforms;
        delete o.texture;
        delete o.ground;
        o = EnclosureOpenness();
    }
    delete opennessPipeline;
    opennessPipeline = nullptr;
}

void RhiRenderer::setSkyEnclosure(const SkyEnclosure &next) {
    enclosure = next;
}

bool RhiRenderer::openGlRowTarget() const {
    const Attachments *attachments = targets[currentTarget].attachments;
    return attachments != nullptr && attachments->openGlRows;
}

QMatrix4x4 RhiRenderer::targetCorrection() const {
    return openGlRowTarget() ? openGlRowCorrection() : rhi->clipSpaceCorrMatrix();
}

QMatrix4x4 RhiRenderer::openGlRowCorrection() const {
    QMatrix4x4 correction = rhi->clipSpaceCorrMatrix();
    // Where the framebuffer's y points down, rows would come out flipped
    // against OpenGL's texture coordinates.
    if (!rhi->isYUpInFramebuffer())
        correction.scale(1.0f, -1.0f, 1.0f);
    return correction;
}

bool RhiRenderer::setBlending(bool enabled) {
    const bool previous = blending;
    blending = enabled;
    return previous;
}

void RhiRenderer::clear(bool color, bool depth, const float *clearColor) {
    beginFrameIfNeeded();
    TargetState &state = target();
    if ((color || depth) && !state.draws.empty())
        flushTarget();
    // As glClearColor: the colour of this and later clears.
    if (clearColor != nullptr) {
        // The sky's colour, in the scene's scale with auto exposure.
        const float scene = sceneScaleDisplay();
        nextClearColor = QColor::fromRgbF(std::min(clearColor[0] * scene, 1.0f), std::min(clearColor[1] * scene, 1.0f),
                                          std::min(clearColor[2] * scene, 1.0f), 1.0f);
    }
    if (color)
        state.color = nextClearColor;
    state.clearColor = state.clearColor || color;
    state.clearDepth = state.clearDepth || depth;
}

void RhiRenderer::setViewport(int x, int y, int width, int height) {
    viewportRect[0] = x;
    viewportRect[1] = y;
    viewportRect[2] = width;
    viewportRect[3] = height;
}

void RhiRenderer::viewport(int *rectangle) const {
    std::copy(viewportRect, viewportRect + 4, rectangle);
}

QByteArray RhiRenderer::readNow(QRhiTexture *texture, QSize *size) {
    RhiRenderSurface *s = surface();
    if (texture == nullptr || s == nullptr || s->frame().commandBuffer == nullptr)
        return QByteArray();
    flushTarget();
    QRhiReadbackResult result;
    QRhiResourceUpdateBatch *batch = rhi->nextResourceUpdateBatch();
    batch->readBackTexture(QRhiReadbackDescription(texture), &result);
    s->frame().commandBuffer->resourceUpdate(batch);
    // Within a frame this submits the work so far and completes readbacks.
    debugCount("call finish (readNow)");
    rhi->finish();
    if (size != nullptr)
        *size = result.pixelSize;
    return result.data;
}

namespace {
// A probed depth in the view's depth range. The scene band draws into
// [0, 0.98] of it; OpenGL clears depth before it instead, so farther bands
// read as the far plane.
float bandDepth(float depth, float rangeNear, float rangeFar) {
    if (depth >= rangeFar || rangeFar <= rangeNear)
        return 1.0f;
    return std::clamp((depth - rangeNear) / (rangeFar - rangeNear), 0.0f, 1.0f);
}
}

float RhiRenderer::readDepth(int x, int y) {
    if (!recordDepthProbe(x, y))
        return 1.0f;
    const QByteArray data = readNow(depthProbe.result);
    if (data.size() < 4)
        return 1.0f;
    float depth = 1.0f;
    std::memcpy(&depth, data.constData(), sizeof(depth));
    return bandDepth(depth, depthRange[0], depthRange[1]);
}

float RhiRenderer::readDepthLatest(int x, int y) {
    if (!latestDepth)
        latestDepth = std::make_unique<LatestDepth>();
    LatestDepth *latest = latestDepth.get();
    if (!latest->valid) {
        // Nothing read yet: wait for this one.
        latest->depth = readDepth(x, y);
        latest->valid = true;
        return latest->depth;
    }
    if (!latest->pending && recordDepthProbe(x, y)) {
        latest->pending = true;
        const float rangeNear = depthRange[0], rangeFar = depthRange[1];
        latest->result.completed = [latest, rangeNear, rangeFar] {
            float depth = 1.0f;
            if (latest->result.data.size() >= 4)
                std::memcpy(&depth, latest->result.data.constData(), sizeof(depth));
            latest->depth = bandDepth(depth, rangeNear, rangeFar);
            latest->pending = false;
        };
        QRhiResourceUpdateBatch *batch = rhi->nextResourceUpdateBatch();
        batch->readBackTexture(QRhiReadbackDescription(depthProbe.result), &latest->result);
        surface()->frame().commandBuffer->resourceUpdate(batch);
    }
    return latest->depth;
}

bool RhiRenderer::recordDepthProbe(int x, int y) {
    beginFrameIfNeeded();
    if (currentTarget != TARGET_VIEW || !targetReady() || x < 0 || y < 0
            || x >= view.size.width() || y >= view.size.height())
        return false;
    RhiRenderSurface *s = surface();
    QRhiCommandBuffer *cb = s->frame().commandBuffer;
    flushTarget();
    DepthProbe &probe = depthProbe;
    if (probe.pipeline == nullptr) {
        static const char *vertex = R"(#version 440
void main() {
    vec2 corner = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    gl_Position = vec4(corner * 2.0 - 1.0, 0.0, 1.0);
}
)";
        static const char *fragment = R"(#version 440
layout(location = 0) out vec4 result;
layout(binding = 0) uniform sampler2D depthTexture;
layout(std140, binding = 1) uniform Probe { ivec4 position; };
void main() {
    result = vec4(texelFetch(depthTexture, position.xy, 0).r);
}
)";
        probe.result = rhi->newTexture(QRhiTexture::R32F, QSize(1, 1), 1,
                                       QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource);
        probe.uniforms = rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 16);
        probe.sampler = rhi->newSampler(QRhiSampler::Nearest, QRhiSampler::Nearest, QRhiSampler::None,
                                        QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
        if (!probe.result->create() || !probe.uniforms->create() || !probe.sampler->create()) {
            releaseDepthProbe();
            return false;
        }
        probe.target = rhi->newTextureRenderTarget({QRhiColorAttachment(probe.result)});
        probe.pass = probe.target->newCompatibleRenderPassDescriptor();
        probe.target->setRenderPassDescriptor(probe.pass);
        probe.bindings = rhi->newShaderResourceBindings();
        probe.bindings->setBindings({
            QRhiShaderResourceBinding::sampledTexture(0, QRhiShaderResourceBinding::FragmentStage,
                                                      view.depth, probe.sampler),
            QRhiShaderResourceBinding::uniformBuffer(1, QRhiShaderResourceBinding::FragmentStage,
                                                     probe.uniforms)});
        probe.boundDepth = view.depth;
        probe.pipeline = rhi->newGraphicsPipeline();
        probe.pipeline->setShaderStages({{QRhiShaderStage::Vertex, bakeInline(vertex, QShader::VertexStage, rhi)},
                                         {QRhiShaderStage::Fragment, bakeInline(fragment, QShader::FragmentStage, rhi)}});
        probe.pipeline->setShaderResourceBindings(probe.bindings);
        probe.pipeline->setRenderPassDescriptor(probe.pass);
        if (!probe.target->create() || !probe.bindings->create() || !probe.pipeline->create()) {
            releaseDepthProbe();
            return false;
        }
    }
    if (probe.boundDepth != view.depth) {
        // The view was recreated (resized).
        probe.bindings->setBindings({
            QRhiShaderResourceBinding::sampledTexture(0, QRhiShaderResourceBinding::FragmentStage,
                                                      view.depth, probe.sampler),
            QRhiShaderResourceBinding::uniformBuffer(1, QRhiShaderResourceBinding::FragmentStage,
                                                     probe.uniforms)});
        probe.bindings->create();
        probe.boundDepth = view.depth;
    }
    // y counts from the bottom, as glReadPixels does.
    const qint32 position[4] = {x, rhi->isYUpInFramebuffer() ? y : view.size.height() - 1 - y, 0, 0};
    QRhiResourceUpdateBatch *batch = rhi->nextResourceUpdateBatch();
    batch->updateDynamicBuffer(probe.uniforms, 0, 16, position);
    cb->beginPass(probe.target, Qt::black, {1.0f, 0}, batch);
    cb->setGraphicsPipeline(probe.pipeline);
    cb->setViewport(QRhiViewport(0, 0, 1, 1));
    cb->setShaderResources(probe.bindings);
    cb->draw(3);
    cb->endPass();
    return true;
}

void RhiRenderer::readColor(int x, int y, int width, int height, unsigned char *rgba) {
    std::fill(rgba, rgba + qsizetype(width) * height * 4, 0);
    beginFrameIfNeeded();
    if (currentTarget != TARGET_VIEW || !targetReady())
        return;
    QSize size;
    QByteArray data = readNow(view.color, &size);
    // A float view (HDR) as 8-bit colour, clipped.
    if (view.color->format() == QRhiTexture::RGBA16F
            && data.size() >= qsizetype(size.width()) * size.height() * 8) {
        QByteArray bytes(qsizetype(size.width()) * size.height() * 4, '\0');
        const qfloat16 *halves = reinterpret_cast<const qfloat16 *>(data.constData());
        for (qsizetype i = 0; i < bytes.size(); ++i)
            bytes[i] = char(std::clamp(int(float(halves[i]) * 255.0f + 0.5f), 0, 255));
        data = bytes;
    }
    if (data.size() < qsizetype(size.width()) * size.height() * 4)
        return;
    // Rows from the bottom, as glReadPixels returns them.
    for (int row = 0; row < height; ++row) {
        const int sourceY = y + row;
        if (sourceY < 0 || sourceY >= size.height())
            continue;
        const int stored = rhi->isYUpInFramebuffer() ? sourceY : size.height() - 1 - sourceY;
        for (int column = 0; column < width; ++column) {
            const int sourceX = x + column;
            if (sourceX < 0 || sourceX >= size.width())
                continue;
            std::memcpy(rgba + (qsizetype(row) * width + column) * 4,
                        data.constData() + (qsizetype(stored) * size.width() + sourceX) * 4, 4);
        }
    }
}

void RhiRenderer::releaseDepthProbe() {
    DepthProbe &probe = depthProbe;
    delete probe.pipeline;
    delete probe.bindings;
    delete probe.target;
    delete probe.pass;
    delete probe.sampler;
    delete probe.uniforms;
    delete probe.result;
    probe = DepthProbe();
}

void RhiRenderer::setSceneProjection(const float *projection, float zNear, float zFar) {
    beginFrameIfNeeded();
    if (secondaryView || currentTarget != TARGET_VIEW)
        return;
    sceneProjection[0] = projection[0];
    sceneProjection[1] = projection[5];
    sceneProjection[2] = zNear;
    sceneProjection[3] = zFar;
    sceneDepthRange[0] = depthRange[0];
    sceneDepthRange[1] = depthRange[1];
    sceneProjectionValid = true;
}

void RhiRenderer::beginViewBand(const LayeredView &view, ViewBand band) {
    if (!view.projection)
        return;
    prepareLights();
    gatherGlowSplats();
    float projection[16];
    float viewMatrix[16];
    std::copy(view.view, view.view + 16, viewMatrix);
    frontCw = view.mirrorPlane != nullptr || view.flipped;
    // Each band gets a slice of the depth range, farther bands behind nearer
    // ones, in place of the depth clears between bands.
    if (band == BAND_SKY) {
        view.projection(0.2f, view.sceneFar, projection);
        Mat4::multiply(gluu->fMatrix, projection, viewMatrix);
        view.projection(100.0f, 10000.0f, projection);
        setSkyInverse(projection, viewMatrix);
        Mat4::multiply(gluu->pMatrix, projection, viewMatrix);
        applyBandUniforms();
        setFogLod(0.0f);
        setCullView(nullptr);
        depthRange[0] = 0.99f;
        depthRange[1] = 1.0f;
        return;
    }
    if (band == BAND_SCENE) {
        // The clouds of every view read it.
        float scene[16];
        view.projection(0.2f, view.sceneFar, scene);
        bandScale[currentTarget][0] = scene[0];
        bandScale[currentTarget][1] = scene[5];
    }
    if (band == BAND_SCENE && !secondaryView && currentTarget == TARGET_VIEW) {
        // Ambient occlusion reads this band's depth back.
        float scene[16];
        view.projection(0.2f, view.sceneFar, scene);
        sceneProjection[0] = scene[0];
        sceneProjection[1] = scene[5];
        sceneProjection[2] = 0.2f;
        sceneProjection[3] = view.sceneFar;
        sceneDepthRange[0] = 0.0f;
        sceneDepthRange[1] = 0.98f;
        sceneProjectionValid = true;
    }
    if (band == BAND_DISTANT && !secondaryView && currentTarget == TARGET_VIEW)
        distantFar = view.distantFar;
    if (band == BAND_DISTANT) {
        if (view.mirrorPlane != nullptr) {
            // Below the plane only the water bed would show; clip it just
            // under the surface so banks meet the water without a gap.
            const float *plane = view.mirrorPlane;
            const float clip[4] = {plane[0], plane[1], plane[2], plane[3] + 0.05f};
            std::copy(clip, clip + 4, gluu->clipPlane);
        } else if (view.clipPlane != nullptr) {
            // A mirror's glass (task 53): what lies 1 cm in front of it on,
            // not the glass's own square (2 mm out of its face) nor its
            // housing behind it.
            const float *plane = view.clipPlane;
            const float clip[4] = {plane[0], plane[1], plane[2], plane[3] - 0.01f};
            std::copy(clip, clip + 4, gluu->clipPlane);
        }
        view.projection(600.0f, view.distantFar, projection);
        depthRange[0] = 0.98f;
        depthRange[1] = 0.99f;
    } else {
        view.projection(0.2f, view.sceneFar, projection);
        depthRange[0] = 0.0f;
        depthRange[1] = 0.98f;
    }
    // TAA (task 39): the main view drawn a fraction of a pixel off, a
    // clip-space shift (the sky band smooth, mirrors and other targets not).
    if (antiAliasing == 1 && viewMotionTaken && !secondaryView && currentTarget == TARGET_VIEW
            && view.mirrorPlane == nullptr && !plainImage && this->view.valid()) {
        // The editor's overlays are drawn after the resolve, without it.
        if (band == BAND_SCENE) {
            Mat4::multiply(overlayProjection, projection, viewMatrix);
            overlayProjectionValid = true;
        }
        float shift[16];
        Mat4::identity(shift);
        shift[12] = 2.0f * temporalJitter[0] / float(std::max(1, this->view.size.width()));
        shift[13] = 2.0f * temporalJitter[1] / float(std::max(1, this->view.size.height()));
        Mat4::multiply(projection, shift, projection);
    }
    Mat4::multiply(gluu->pMatrix, projection, viewMatrix);
    applyBandUniforms();
    setCullView(gluu->pMatrix);
    if (band == BAND_SCENE)
        setViewLimits(view.limits);
}

void RhiRenderer::endView(const LayeredView &view) {
    if (view.mirrorPlane == nullptr)
        prepareGlowSplats();
    setViewLimits(nullptr);
    setCullView(nullptr);
    if (view.mirrorPlane != nullptr || view.clipPlane != nullptr) {
        const float keep[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        std::copy(keep, keep + 4, gluu->clipPlane);
        applyFrameUniforms();
    }
    frontCw = false;
    depthRange[0] = 0.0f;
    depthRange[1] = 1.0f;
}

quint32 RhiRenderer::appendUniforms(RhiProgram *program) {
    std::vector<char> &data = uniformArena.data;
    const quint32 size = quint32(program->block.size());
    // Unchanged since the program's last block this frame: that one (the
    // arena only grows within a frame), without comparing 1.4 KB a draw.
    if (!program->blockChanged && program->appendedFrame == uniformArena.frame) {
        uniformArena.lastOffset = program->appendedOffset;
        uniformArena.lastSize = size;
        return program->appendedOffset;
    }
    // A draw with the values of the one before shares its block, so the two
    // keep one resource binding.
    quint32 offset = uniformArena.lastOffset;
    if (data.empty() || uniformArena.lastSize != size
            || std::memcmp(data.data() + uniformArena.lastOffset, program->block.data(), size) != 0) {
        offset = quint32((data.size() + uniformStride - 1) / uniformStride * uniformStride);
        data.resize(offset + size);
        std::memcpy(data.data() + offset, program->block.data(), size);
        uniformArena.lastOffset = offset;
        uniformArena.lastSize = size;
    }
    program->blockChanged = false;
    program->appendedFrame = uniformArena.frame;
    program->appendedOffset = offset;
    return offset;
}

quint32 RhiRenderer::appendInstances(const float *const *matrices, int count, const quint32 *motions) {
    std::vector<char> &data = instanceArena.data;
    const quint32 offset = quint32(data.size());
    data.resize(offset + quint32(count) * instanceStride());
    float *out = reinterpret_cast<float *>(data.data() + offset);
    static const float defaults[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const quint32 capacity = quint32(MotionTableRows * RhiShaderSource::MotionMatricesPerRow);
    const bool motion = instanceFloats > InstanceFloats;
    for (int i = 0; i < count; ++i) {
        float *record = out + i * instanceFloats;
        std::memcpy(record, matrices[i], 16 * sizeof(float));
        std::memcpy(record + 16, defaults, sizeof(defaults));
        if (motion) {
            const quint32 index = motions != nullptr && motions[i] <= capacity ? motions[i] : 0;
            record[20] = float(index);
            record[21] = record[22] = record[23] = 0.0f;
        }
    }
    return offset;
}

QRhiBuffer *RhiRenderer::uploadArena(Arena &arena, QRhiBuffer::UsageFlags usage,
                                     QRhiResourceUpdateBatch *batch) {
    const quint32 size = quint32(arena.data.size());
    // QRhi's Direct3D 11 backend copies all of a Dynamic buffer after each
    // update, and the arenas are updated once per target, about ten times a
    // frame: there the instances go to a Static buffer (updated by range)
    // and the uniforms (Dynamic only) to a buffer sized to the data.
    const bool copiesWhole = rhi->backend() == QRhi::D3D11;
    const bool staticBuffer = copiesWhole && !usage.testFlag(QRhiBuffer::UniformBuffer);
    if (arena.buffer == nullptr || arena.buffer->size() < size) {
        // Grows between frames; within a frame the buffer stays. Out of
        // memory, a buffer of the data's size is tried, then none: the
        // target's draws are left out and the next one tries again (renderer
        // task 42: a buffer QRhi could not create has no memory to draw from).
        const quint32 capacity = copiesWhole ? std::max(65536u, size + size / 2)
                                             : std::max(usage.testFlag(QRhiBuffer::UniformBuffer)
                                                                ? UniformArenaChunk : ArenaChunk, size * 2);
        QRhiBuffer *grown = nullptr;
        for (const quint32 tried : {capacity, std::max(size, 4u)}) {
            grown = rhi->newBuffer(staticBuffer ? QRhiBuffer::Static : QRhiBuffer::Dynamic, usage, tried);
            if (MemoryLog::created(grown, usage.testFlag(QRhiBuffer::UniformBuffer) ? "uniform arena"
                                                                                     : "instance arena"))
                break;
            delete grown;
            grown = nullptr;
            if (tried <= size)
                break;
        }
        if (grown == nullptr)
            return nullptr;
        if (arena.buffer != nullptr)
            arena.buffer->deleteLater();
        arena.buffer = grown;
        arena.uploaded = 0;
    }
    if (size > arena.uploaded) {
        // Vulkan: written into this frame's copy of the buffer directly.
        // updateDynamicBuffer copies each range into an allocation of its
        // own and later into every frame in flight's copy: 3-4 ms a frame of
        // copies and multi-megabyte allocations at Prudnik's freight
        // station. Everything a frame draws with is written within it, so
        // the other copies need nothing; the arenas never take
        // updateDynamicBuffer there (QRhi: the two do not mix).
        char *mapped = rhi->backend() == QRhi::Vulkan && !staticBuffer
                ? arena.buffer->beginFullDynamicBufferUpdateForCurrentFrame() : nullptr;
        if (mapped != nullptr) {
            std::memcpy(mapped + arena.uploaded, arena.data.data() + arena.uploaded, size - arena.uploaded);
            arena.buffer->endFullDynamicBufferUpdateForCurrentFrame();
        } else if (staticBuffer) {
            batch->uploadStaticBuffer(arena.buffer, arena.uploaded, size - arena.uploaded,
                                      arena.data.data() + arena.uploaded);
        } else {
            batch->updateDynamicBuffer(arena.buffer, arena.uploaded, size - arena.uploaded,
                                       arena.data.data() + arena.uploaded);
        }
        arena.uploaded = size;
    }
    return arena.buffer;
}

QRhiGraphicsPipeline *RhiRenderer::pipeline(const PipelineKey &key) {
    auto found = pipelines.find(key);
    if (found != pipelines.end())
        return found->second;
    QElapsedTimer made;
    made.start();
    struct Count {
        Creation &c; QElapsedTimer &t;
        ~Count() {
            ++c.pipelines;
            c.pipelineNs += t.nsecsElapsed();
            FrameLog::add(FrameLog::PipelinesMade, 1.0);
            FrameLog::add(FrameLog::PipelineMs, t.nsecsElapsed() / 1e6);
        }
    } count{creation, made};
    const RhiProgram *program = key.program;
    QRhiGraphicsPipeline *ps = rhi->newGraphicsPipeline();
    ps->setShaderStages({{QRhiShaderStage::Vertex, program->source->vertex},
                         {QRhiShaderStage::Fragment, program->source->fragment}});
    // Binding 0: the mesh; binding 1: per-instance model matrix and the
    // (0, 0, 0, 1) values of inputs the mesh does not have.
    const RenderItem::VertexAttr layout = static_cast<RenderItem::VertexAttr>(key.layout);
    const bool terrainVertex = key.format == MeshData::TerrainHeightNormal;
    QRhiVertexInputLayout inputLayout;
    inputLayout.setBindings({{terrainVertex ? 8u : quint32(std::max(1, int(layout)) * sizeof(float))},
                             {quint32(instanceStride()), QRhiVertexInputBinding::PerInstance}});
    QVarLengthArray<QRhiVertexInputAttribute, 16> attributes;
    for (const QShaderDescription::InOutVariable &input : program->inputs) {
        const int location = input.location;
        int size = 0, offset = 0;
        if (location >= 8 && location <= 11) {
            attributes.append({1, location, QRhiVertexInputAttribute::Float4,
                               quint32((location - 8) * 16)});
        } else if (location == 12) {
            attributes.append({1, 12, QRhiVertexInputAttribute::Float4, 80});
        } else if (terrainVertex && location == 0) {
            attributes.append({0, 0, QRhiVertexInputAttribute::Float, 0});
        } else if (terrainVertex && location == 2) {
            attributes.append({0, 2, QRhiVertexInputAttribute::UNormByte4, 4});
        } else if (!terrainVertex && layoutAttribute(layout, location, size, offset)) {
            attributes.append({0, location, floatFormat(size), quint32(offset * sizeof(float))});
        } else {
            attributes.append({1, location, floatFormat(inputComponents(input.type)), 64});
        }
    }
    inputLayout.setAttributes(attributes.cbegin(), attributes.cend());
    ps->setVertexInputLayout(inputLayout);
    ps->setTopology(static_cast<QRhiGraphicsPipeline::Topology>(key.topology));
    ps->setCullMode(key.cullBack ? QRhiGraphicsPipeline::Back : QRhiGraphicsPipeline::None);
    ps->setFrontFace(key.frontCw ? QRhiGraphicsPipeline::CW : QRhiGraphicsPipeline::CCW);
    ps->setDepthTest(!key.maxBlend);
    ps->setDepthWrite(!key.maxBlend && key.depthMode != DepthEqual && key.depthWrite && !key.decal);
    ps->setDepthOp(key.depthMode == DepthEqual ? QRhiGraphicsPipeline::Equal : QRhiGraphicsPipeline::Less);
    if (key.decal) {
        ps->setDepthBias(-2);
        ps->setSlopeScaledDepthBias(-2.0f);
    }
    // The cab map's casters pushed back by their slope to the sun: 1 (the
    // user, 2026-11-16: it clears banding lines in rare cases), else
    // TSRE_CAB_SHADOW_SLOPE (0 none); read once.
    if (key.casterBias) {
        static const float slope = qEnvironmentVariableIsSet("TSRE_CAB_SHADOW_SLOPE")
                ? qEnvironmentVariable("TSRE_CAB_SHADOW_SLOPE").toFloat() : 1.0f;
        if (slope > 0.0f)
            ps->setSlopeScaledDepthBias(slope);
    }
    QRhiGraphicsPipeline::TargetBlend blend;
    if (key.maxBlend) {
        blend.enable = true;
        blend.srcColor = blend.dstColor = blend.srcAlpha = blend.dstAlpha = QRhiGraphicsPipeline::One;
        blend.opColor = blend.opAlpha = QRhiGraphicsPipeline::Max;
    } else if (key.blend) {
        blend.enable = true;
        blend.srcColor = QRhiGraphicsPipeline::SrcAlpha;
        blend.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
        blend.srcAlpha = QRhiGraphicsPipeline::SrcAlpha;
        blend.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    }
    if (key.depthMode == DepthOnly && key.colorCount > 0) {
        // The pre-pass writes depth only.
        QRhiGraphicsPipeline::TargetBlend none;
        none.colorWrite = QRhiGraphicsPipeline::ColorMask();
        QVarLengthArray<QRhiGraphicsPipeline::TargetBlend, 4> blends(key.colorCount, none);
        ps->setTargetBlends(blends.cbegin(), blends.cend());
    } else if (key.colorCount > 0 && (key.blend || key.maxBlend || key.colorCount > 1))
    {
        QVarLengthArray<QRhiGraphicsPipeline::TargetBlend, 4> blends(key.colorCount, blend);
        // The velocity (task 38): the scene's shaders' draws that write
        // the depth, the pixel's owner; translucent ones and decals leave
        // what lies behind them its motion. Unblended: the pipelines of
        // every draw blend (as the OpenGL renderer's did), which leaves
        // opaque and alpha-tested surfaces as they are: they write alpha 1.
        if (key.colorCount > 3) {
            QRhiGraphicsPipeline::TargetBlend velocity;
            velocity.enable = false;
            velocity.colorWrite = program->writesVelocity && key.depthWrite && !key.decal
                    ? QRhiGraphicsPipeline::ColorMask(QRhiGraphicsPipeline::R | QRhiGraphicsPipeline::G
                                                      | QRhiGraphicsPipeline::B | QRhiGraphicsPipeline::A)
                    : QRhiGraphicsPipeline::ColorMask();
            blends[3] = velocity;
        }
        ps->setTargetBlends(blends.cbegin(), blends.cend());
    }
    if (key.wireframe && rhi->isFeatureSupported(QRhi::NonFillPolygonMode))
        ps->setPolygonMode(QRhiGraphicsPipeline::Line);
    if (key.lineWidth > 1 && rhi->isFeatureSupported(QRhi::WideLines))
        ps->setLineWidth(key.lineWidth);
    ps->setShaderResourceBindings(program->layout);
    ps->setRenderPassDescriptor(key.pass);
    if (!ps->create()) {
        qWarning() << "QRhi renderer: pipeline creation failed, program kind" << program->kind
                   << "(" << program->samplers.size() << "samplers)";
        delete ps;
        ps = nullptr;
    }
    pipelines.emplace(key, ps);
    return ps;
}

QRhiShaderResourceBindings *RhiRenderer::bindings(const BindingKey &key) {
    auto found = resourceSets.find(key);
    if (found != resourceSets.end())
        return found->second;
    QElapsedTimer made;
    made.start();
    struct Count {
        Creation &c; QElapsedTimer &t;
        ~Count() { ++c.bindings; c.bindingNs += t.nsecsElapsed(); }
    } count{creation, made};
    const RhiProgram *program = key.program;
    QVarLengthArray<QRhiShaderResourceBinding, 24> entries;
    const auto stages = QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage;
    entries.append(QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(
                       RhiShaderSource::UniformBlockBinding, stages, key.uniforms,
                       quint32(program->block.size())));
    for (size_t i = 0; i < program->samplers.size(); ++i)
        entries.append(QRhiShaderResourceBinding::sampledTexture(
                           program->samplers[i].binding, stages, key.textures[i], key.samplers[i]));
    QRhiShaderResourceBindings *set = rhi->newShaderResourceBindings();
    set->setBindings(entries.cbegin(), entries.cend());
    if (!set->create()) {
        qWarning() << "QRhi renderer: resource set creation failed";
        delete set;
        set = nullptr;
    }
    resourceSets.emplace(key, set);
    RhiProgram *mutableProgram = const_cast<RhiProgram *>(program);
    if (mutableProgram->layout == nullptr)
        mutableProgram->layout = set;
    return set;
}

// The texture and sampler of a program's slot that depends on the frame
// only (the environment cube, the shadow maps, the fog volume, the sky
// enclosure's maps, the terrain's shade, the fog's floor, the clouds'
// shadow, the lamps' grid): false for any other (the item's own).
bool RhiRenderer::frameSlot(int binding, int type, QRhiTexture *&keyTexture, QRhiSampler *&keySampler) {
    QRhiTexture *texture = nullptr;
    QRhiSampler *slotSampler = sampler(true, false);
    switch (type) {
    case 2:
        texture = dummyCube;
        if (binding == EnvironmentMap::TextureUnit && environment.sampled != nullptr) {
            texture = environment.sampled;
            slotSampler = environment.sampler;
        }
        break;
    case 3: {
        texture = dummyDepth;
        slotSampler = shadowSampler;
        const bool shadows = Game::shadowsEnabled > 0;
        // The static maps: the caches (task 48).
        const int map = binding == 9 ? 0 : binding == 2 ? 1 : binding == 3 ? 2 : -1;
        if (map >= 0 && shadows)
            texture = staticShadowDepth(map);
        // What moves, in maps of its own (task 48).
        const int dynamic = binding - RhiShaderSource::DynamicShadowBinding;
        if (dynamic >= 0 && dynamic < 3 && shadows)
            texture = dynamicShadowDepth(dynamic);
        // Vegetation's (task 37): its caches.
        const int vegetation = binding - RhiShaderSource::VegetationShadowBinding;
        if (vegetation >= 0 && vegetation < 3 && shadows)
            texture = staticShadowDepth(3 + vegetation);
        // The cab's, while the view rides a cab; a car's, while the camera
        // is in one (task renderer 49).
        if (binding == RhiShaderSource::CabShadowBinding && Game::shadowsEnabled > 0
                && gluu->cabShadowParams[0] > 0.0f) {
            const Attachments &map = carShadow ? carShadowMap : cabShadowMap;
            if (map.valid())
                texture = map.depth;
        }
        // The trains passing through its column, while one does (task
        // renderer 50).
        if (binding == RhiShaderSource::PassingShadowBinding && Game::shadowsEnabled > 0
                && gluu->cabShadowParams[0] > 0.0f && gluu->cabShadowWorld[1] > 0.0f && passingShadowMap.valid())
            texture = passingShadowMap.depth;
        break;
    }
    case 4:
        // The fog volume (task 33): the main view's, once filled.
        texture = dummy3D;
        slotSampler = sampler(false, true);
        if (binding == RhiShaderSource::FogVolumeBinding && !secondaryView
                && currentTarget == TARGET_VIEW && fogWanted() && createFog(fogQuality(), view.size)
                && fogResources.filled) {
            texture = fogResources.integrated;
            slotSampler = fogResources.linear;
        }
        break;
    case 0:
        texture = dummy2D;
        if (binding == RhiShaderSource::SkyEnclosureBinding) {
            if (enclosureMap.valid() && enclosureDrawn) {
                texture = enclosureMap.depth;
                slotSampler = sampler(false, true, true);
            }
        } else if (binding == RhiShaderSource::SkyEnclosureFarBinding) {
            if (enclosureFarMap.valid() && enclosureFarDrawn) {
                texture = enclosureFarMap.depth;
                slotSampler = sampler(false, true, true);
            }
        } else if (binding == RhiShaderSource::SkyEnclosureOpenBinding
                   || binding == RhiShaderSource::SkyEnclosureFarOpenBinding) {
            const EnclosureOpenness &o
                    = enclosureOpen[binding == RhiShaderSource::SkyEnclosureFarOpenBinding ? 1 : 0];
            if (o.valid && o.texture != nullptr) {
                texture = o.texture;
                slotSampler = sampler(false, true);
            }
        } else if (binding == RhiShaderSource::TerrainShadeBinding) {
            if (terrainShadeReady()) {
                texture = shadeResources.texture;
                slotSampler = sampler(false, true);
            }
        } else if (binding == RhiShaderSource::FogFloorBinding) {
            if (fogResources.filled && fogResources.floor != nullptr && fogWanted()) {
                texture = fogResources.floor;
                slotSampler = sampler(false, true);
            }
        } else if (binding == RhiShaderSource::CloudShadowBinding) {
            if (cloudResources.shadow != nullptr && cloudResources.shadowValid) {
                texture = cloudResources.shadow;
                slotSampler = sampler(false, true);
            }
        } else if (binding >= 22 && binding <= 24) {
            QRhiTexture *grid[3] = {lightData, lightCells, lightIndices};
            if (grid[binding - 22] != nullptr && !lightGrid.empty()) {
                texture = grid[binding - 22];
                slotSampler = sampler(false, true, true);
            }
        } else {
            return false;
        }
        break;
    case 1:
        // The lamps' static shadow maps (task 46), fine and coarse.
        if (binding == RhiShaderSource::LampShadowBinding || binding == RhiShaderSource::LampShadowCoarseBinding) {
            QRhiTexture *maps = lampShadowSets[binding == RhiShaderSource::LampShadowBinding ? 0 : 1].array;
            if (maps == nullptr)
                return false;
            texture = maps;
            slotSampler = sampler(false, true, true);
            break;
        }
        return false;
    default:
        return false;
    }
    keyTexture = texture;
    keySampler = slotSampler;
    return true;
}

void RhiRenderer::recordDraw(RenderItem *item, const float *const *matrices, int count,
                             quint32 selectionId, int pass, int category, const quint32 *motions,
                             bool vegetation) {
    if (count <= 0 || !hasMesh(item)) {
        debugCount("skip-nomesh");
        return;
    }
    // A view's own glass (or a display showing it): not sampled where it
    // is drawn (task 53).
    if (drawingViewTexture != 0 && item->material.textureId < 0 && item->material.textureObject == drawingViewTexture
            && currentTarget == TargetViewSurface)
        return;
    bool moving = false;
    for (int i = 0; motions != nullptr && motionTracked() && i < count && !moving; ++i)
        moving = motions[i] > 0;
    RhiProgram *program = programFor(item, pass, moving);
    if (program == nullptr)
        return;
    // The alpha-tested pre-pass: the main program's whole-texel draws in
    // two; any other drawn once, as before (the depth test keeps the two
    // kinds in order).
    quint8 depthMode = DepthNormal;
    if (prepassMode != DepthNormal) {
        const bool twoSteps = program->kind == RhiProgram::MAIN && !program->writesVelocity
                && !item->material.decal && !item->material.cell && texelsOf(item) == TEXELS_ALL
                && selectionId == 0;
        if (prepassMode == DepthOnly) {
            if (!twoSteps || variant(depthPrepassProgram) == nullptr)
                return;
            program = variant(depthPrepassProgram);
            depthMode = DepthOnly;
        } else if (twoSteps) {
            depthMode = DepthEqual;
        }
    }
    if (program != currentVariant) {
        // A newly used program receives the frame values again, as in OpenGL.
        currentVariant = program;
        writeFrameUniforms(program);
        if (fogLodOverride)
            program->setFloat("lod", fogLod);
    }
    if (frameBatch == nullptr)
        frameBatch = rhi->nextResourceUpdateBatch();
    // World items' and trains' first uploads go within the frame's budget
    // (trains' since task 43; TSRE_IDLE_UPLOADS=0: not, as before it).
    static const bool trainsBudgeted = qgetenv("TSRE_IDLE_UPLOADS") != "0";
    uploadBudgeted = (category == RenderStats::CategoryWorld
                      || (category == RenderStats::CategoryTrains && trainsBudgeted))
            && item->material.surface != RenderItem::SURFACE_TERRAIN;
    Meshes::RhiBuffers buffers;
    const bool mayMake = mayUpload();
    bool uploaded = false;
    qint64 uploadNs = 0;
    const bool meshReady = Meshes::prepareRhi(item->mesh.handle, rhi, frameBatch, buffers, mayMake, &uploaded,
                                              &uploadNs);
    // Uploads only (the budget, the stats): looking up a mesh already there
    // is the draw's own cost.
    if (uploaded)
        creation.meshNs += uploadNs;
    if (!meshReady
            || buffers.format == MeshData::Buffer) {
        if (!meshReady && !mayMake)
            ++uploadsDeferred;
        if (!meshReady)
            ++waitingDraws;
        debugCount("skip-prepare");
        return;
    }
    if (traceDraws)
        debugCount(QString("draw kind%1 format%2 pass%3 indexed%4").arg(program->kind)
                   .arg(int(buffers.format)).arg(pass).arg(item->mesh.indexed));
    writeItemUniforms(program, item, selectionId, vegetation);
    // A skinned mesh's joint matrices (task humans 02): std140 vec4s, three
    // a joint.
    if (item->skin.rows != nullptr) {
        static const char *const JointRows = "jointRows";
        if (const RhiProgram::Member *rows = program->member(JointRows))
            program->setAt(rows, item->skin.rows,
                           std::min(item->skin.joints, RenderItem::Skin::MaxJoints) * 3 * 16);
    }
    const ItemMembers members = itemUniforms(program);

    // Textures: the packet texture on 0, the detail texture on 1, stand-ins
    // elsewhere.
    BindingKey bindingKey;
    bindingKey.program = program;
    bool mipmapped = false;
    QRhiTexture *base = nullptr;
    if (item->material.textured && selectionId == 0) {
        base = packetTexture(item, mipmapped);
        // Drawn once its texture is there: not magenta while it loads or
        // waits for the upload budget (only a failed one is).
        if (base == nullptr && textureComing(item)) {
            ++waitingDraws;
            debugCount("skip-texture");
            return;
        }
        if (base != nullptr) {
            setFloatAt(program, members, UniformTextureEnabled, 1.0f);
        } else {
            setFloatAt(program, members, UniformTextureEnabled, 0.0f);
            setVecAt(program, members, UniformShapeColor, 1.0f, 0.0f, 1.0f, 1.0f);
        }
    } else if (item->material.textured) {
        setFloatAt(program, members, UniformTextureEnabled, 0.0f);
        setVecAt(program, members, UniformShapeColor, 1.0f, 0.0f, 1.0f, 1.0f);
    } else {
        setFloatAt(program, members, UniformTextureEnabled, 0.0f);
        setVecAt(program, members, UniformShapeColor, item->material.color[0], item->material.color[1],
                 item->material.color[2], item->material.color[3]);
    }
    const unsigned int baseHandle = item->material.textureId < 0 ? item->material.textureObject : 0;
    // The night texture (task 35), with the day texture drawn; else the day
    // texture when it is its own night texture.
    QRhiTexture *night = nullptr;
    bool nightMipmapped = false;
    if (base != nullptr && item->material.nightTextureId >= 0 && NightTextures::frame().wanted)
        night = libraryTexture(item->material.nightTextureId, nightMipmapped);
    // A world cell's night layers (renderer task 55), once all are in.
    if (base != nullptr && item->material.cell && item->material.nightTextureObject != 0
            && NightTextures::frame().wanted && selectionId == 0) {
        night = RhiTextures::texture(item->material.nightTextureObject);
        nightMipmapped = true;
    }
    const bool ownNight = base != nullptr && selectionId == 0 && item->material.nightFromDay;
    setFloatAt(program, members, UniformNightTextureEnabled, night != nullptr ? 1.0f : ownNight ? 2.0f : 0.0f);
    QRhiTexture *detail = nullptr;
    if (item->material.textured && selectionId == 0 && item->material.detailScale != 0.0f)
        detail = RhiTextures::texture(item->material.detailTextureObject);
    // Direct procedural terrain: the material map, the material and detail
    // arrays and the per-material parameters on 4 to 7.
    const RenderItem::Terrain &terrain = item->terrain;
    const bool materials = program->kind == RhiProgram::TERRAIN && selectionId == 0
            && RhiTextures::texture(terrain.materialMap) != nullptr
            && RhiTextures::texture(terrain.materialTextures) != nullptr
            && RhiTextures::texture(terrain.materialParams) != nullptr;
    setIntAt(program, members, UniformTerrainMaterialEnabled, materials ? 1 : 0);
    if (materials) {
        // The base texture slot only selects the shader's textured path.
        setFloatAt(program, members, UniformTextureEnabled, 1.0f);
        const QVector3D mapRemap = terrain.materialMapRemap;
        program->setVec("terrainMaterialMapRemap", mapRemap.x(), mapRemap.y(), mapRemap.z());
        program->setInt("terrainMaterialMapSide", terrain.materialMapSide);
        program->setFloat("terrainMaterialNoiseScale", terrain.materialNoiseScale);
    }
    // PBR maps on the units the OpenGL renderer uses, with the glTF wrap
    // modes; the frame copy on unit 1 while the transmission pass draws.
    static const int PbrMapUnits[RenderItem::Pbr::MAP_COUNT] = {0, 11, 12, 13, 14, 4, 5, 6, 7,
                                                               15, 16, 17, 21, 33};
    auto wrapMode = [](unsigned short mode) {
        return mode == 0x812F ? 1 : mode == 0x8370 ? 2 : 0;  // clamp, mirror, repeat
    };
    const bool pbr = program->kind == RhiProgram::PBR && item->pbr.enabled && selectionId == 0;
    QRhiTexture *pbrMaps[RenderItem::Pbr::MAP_COUNT] = {};
    QRhiSampler *pbrSamplers[RenderItem::Pbr::MAP_COUNT] = {};
    if (pbr) {
        const RenderItem::Pbr &p = item->pbr;
        int present = 0;
        for (int map = 0; map < RenderItem::Pbr::MAP_COUNT; ++map) {
            const unsigned short *modes = p.wrap[map];
            const bool wrapped = modes[0] != 0 || modes[1] != 0;
            bool mipmaps = false;
            QRhiTexture *texture = nullptr;
            if (map == RenderItem::Pbr::MAP_BASE_COLOR) {
                texture = base;
                mipmaps = mipmapped;
            } else if (p.textures[map] >= 0) {
                texture = libraryTexture(p.textures[map], mipmaps);
                if (texture != nullptr)
                    present |= 1 << (map - 1);
            }
            if (texture == nullptr)
                continue;
            pbrMaps[map] = texture;
            // A wrapped map samples its mipmaps, as the OpenGL sampler
            // objects do.
            pbrSamplers[map] = wrapped ? wrapSampler(true, wrapMode(modes[0]), wrapMode(modes[1]))
                                       : sampler(mipmaps, false);
        }
        // How the metallic-roughness map is read (Pbr::metallicRoughnessLayout):
        // MSTS's clearcoat mask in its alpha (task shapes 13), a specular-gloss
        // map (task maszyna 04); and MSTS glass.
        if ((present & 1) != 0) {
            if (p.metallicRoughnessLayout == RenderItem::Pbr::MetallicRoughness::OrmClearcoat)
                present |= 1 << 13;
            else if (p.metallicRoughnessLayout == RenderItem::Pbr::MetallicRoughness::SpecGloss)
                present |= 1 << 15;
        }
        if (p.glass)
            present |= 1 << 14;
        if (p.glass && p.darkGlass)
            present |= 1 << 16;
        setPbrInt(program, PbrTextures, present);
    }
    // What each texture unit holds for this program, as the OpenGL renderer
    // binds them: the packet texture on 0, the detail texture on 1, the
    // water layers on 4 and 5 and the wave map on 15.
    int waterLayers = 0;
    // The slots that depend only on the frame are found for a program's
    // first draw in a batch and taken from it for the others; the item's
    // own slots are found for every draw.
    SlotCache *slotCache = slotBatch ? slotCacheFor(program) : nullptr;
    const bool slotsCached = slotCache != nullptr && slotCache->filled;
    // A slot's texture and sampler.
    const auto resolveSlot = [&](const RhiProgram::Sampler &slot, QRhiTexture *&keyTexture,
                                 QRhiSampler *&keySampler) {
        QRhiTexture *texture = nullptr;
        QRhiSampler *slotSampler = sampler(true, false);
        if (slot.binding == RhiShaderSource::MotionMatricesBinding) {
            keyTexture = motionTable != nullptr ? motionTable : dummy2D;
            keySampler = sampler(false, true, true);
            return;
        }
        if (slot.binding == RhiShaderSource::TerrainPatchDataBinding) {
            texture = item->terrain.paged
                    ? Meshes::dataTextureRhi(item->terrain.paramsBuffer, rhi, frameBatch) : nullptr;
            if (texture == nullptr)
                texture = dummy2D;
            keyTexture = texture;
            keySampler = sampler(false, true, true);
            return;
        }
        if (materials && slot.binding >= 4 && slot.binding <= 7) {
            const unsigned int handles[4] = {terrain.materialMap, terrain.materialTextures,
                                             terrain.materialDetails, terrain.materialParams};
            const unsigned int handle = handles[slot.binding - 4];
            texture = RhiTextures::texture(handle);
            if (texture == nullptr)
                texture = slot.type == 1 ? dummyArray : dummy2D;
            else
                slotSampler = sampler(RhiTextures::sampledWithMipmaps(handle),
                                      RhiTextures::clampedToEdge(handle),
                                      RhiTextures::sampledNearest(handle));
            keyTexture = texture;
            keySampler = slotSampler;
            return;
        }
        // The frame's own slots (shadow maps, fog, the sky enclosure, ...).
        if (frameSlot(slot.binding, slot.type, keyTexture, keySampler))
            return;
        switch (slot.type) {
        case 1:
            texture = dummyArray;
            // A world cell's layers (renderer task 55), mipmapped, repeated.
            if (slot.binding == 0 && item->material.cell && base != nullptr) {
                texture = base;
                slotSampler = sampler(true, false);
            }
            // Its night layers (black, unused, without them).
            if (slot.binding == RhiShaderSource::NightTextureBinding && item->material.cell && night != nullptr) {
                texture = night;
                slotSampler = sampler(true, false);
            }
            if (program->kind == RhiProgram::WATER && slot.binding == 15) {
                texture = waterWaves();
                slotSampler = sampler(true, false);
            }
            break;
        default:
            texture = dummy2D;
            // The PBR programs have no night texture; their occlusion map
            // (pbrOcclusionMap) has the unit. Taken for the night texture,
            // every PBR material sampled white there: no occlusion at all.
            if (slot.binding == RhiShaderSource::NightTextureBinding && program->kind != RhiProgram::PBR) {
                if (night != nullptr) {
                    texture = night;
                    slotSampler = sampler(nightMipmapped, false);
                }
                break;
            }
            if (pbr && slot.binding == 1) {
                if (sceneCopyLevels > 0.0f && sceneCopy != nullptr) {
                    texture = sceneCopy;
                    slotSampler = sampler(true, true);
                }
                break;
            }
            if (pbr) {
                int map = -1;
                for (int m = 0; m < RenderItem::Pbr::MAP_COUNT; ++m)
                    if (PbrMapUnits[m] == slot.binding && pbrMaps[m] != nullptr)
                        map = m;
                if (map >= 0) {
                    texture = pbrMaps[map];
                    slotSampler = pbrSamplers[map];
                    break;
                }
                if (slot.binding != 0)
                    break;
            }
            if (slot.binding == 0 && base != nullptr) {
                texture = base;
                slotSampler = sampler(mipmapped, baseHandle != 0
                                      && RhiTextures::clampedToEdge(baseHandle));
            } else if (slot.binding == 1 && detail != nullptr) {
                texture = detail;
            } else if (program->kind == RhiProgram::WATER && (slot.binding == 4 || slot.binding == 5)) {
                const int layer = slot.binding - 4;
                const unsigned int handle = item->water.layers[layer];
                if (QRhiTexture *layerTexture = handle != 0 ? RhiTextures::texture(handle) : nullptr) {
                    texture = layerTexture;
                    slotSampler = sampler(RhiTextures::sampledWithMipmaps(handle), false);
                    waterLayers |= 1 << layer;
                }
            } else if (program->kind == RhiProgram::WATER
                       && slot.binding == PlanarReflection::TextureUnit && reflectionSampled != nullptr) {
                texture = reflectionSampled;
                slotSampler = sampler(true, true);
            } else if (program->kind == RhiProgram::WATER && slot.binding == WaterSceneColorUnit
                       && waterSceneLevels > 0.0f && sceneCopy != nullptr) {
                texture = sceneCopy;
                slotSampler = sampler(true, true);
            } else if (program->kind == RhiProgram::WATER && slot.binding == WaterSceneDepthUnit
                       && waterSceneLevels > 0.0f && waterDepth.copy != nullptr) {
                texture = waterDepth.copy;
                slotSampler = sampler(false, true, true);
            }
            break;
        }
        keyTexture = texture;
        keySampler = slotSampler;
    };
    const qsizetype slotCount = qsizetype(program->samplers.size());
    if (slotsCached) {
        // The frame's slots as the batch's first draw of the program found
        // them, the item's own again (a few of the 22 a draw).
        bindingKey.textures = slotCache->textures;
        bindingKey.samplers = slotCache->samplers;
        for (const int slotIndex : slotCache->itemSlots)
            resolveSlot(program->samplers[size_t(slotIndex)], bindingKey.textures[slotIndex],
                        bindingKey.samplers[slotIndex]);
    } else {
        bindingKey.textures.resize(slotCount);
        bindingKey.samplers.resize(slotCount);
        for (qsizetype slotIndex = 0; slotIndex < slotCount; ++slotIndex)
            resolveSlot(program->samplers[size_t(slotIndex)], bindingKey.textures[slotIndex],
                        bindingKey.samplers[slotIndex]);
        if (slotCache != nullptr) {
            slotCache->textures = bindingKey.textures;
            slotCache->samplers = bindingKey.samplers;
            slotCache->itemSlots.clear();
            for (qsizetype slotIndex = 0; slotIndex < slotCount; ++slotIndex)
                if (itemTextureSlot(program->samplers[size_t(slotIndex)].binding))
                    slotCache->itemSlots.push_back(int(slotIndex));
            slotCache->filled = true;
        }
    }
    if (program->kind == RhiProgram::WATER) {
        program->setInt("waterLayers", waterLayers);
        // The bed under the water: the frame copy, its size and mipmap
        // levels, and the scene band (its slice of the depth range and its
        // near and far planes).
        const bool bed = waterSceneLevels > 0.0f;
        program->setVec("waterScene", bed ? 1.0f / view.size.width() : 0.0f,
                        bed ? 1.0f / view.size.height() : 0.0f, waterSceneLevels, bed ? 1.0f : 0.0f);
        program->setVec("waterDepthRange", sceneDepthRange[0], sceneDepthRange[1],
                        sceneProjection[2], sceneProjection[3]);
    }

    // TSRE_SELECT_DEBUG (task renderer 42): a draw of the selection pass
    // without an id takes a numbered one, kept with what it draws for the
    // click's log. Only the uniform changes: all above went as for id 0, so
    // the pass draws what it draws without the switch.
    if (selectionId == 0 && currentTarget == TargetSelection && selectionDebug()) {
        quint32 debugId = 0;
        if (SelectionIdCodec::tryDebugDraw(quint32(selectionDebugDraws.size()), debugId)) {
            SelectionDebugDraw entry;
            entry.category = category;
            entry.pass = pass;
            entry.instances = count;
            std::memcpy(entry.matrix, matrices[0], sizeof(entry.matrix));
            entry.textured = item->material.textured;
            entry.textureId = item->material.textureId;
            entry.textureObject = item->material.textureObject;
            entry.surface = item->material.surface;
            entry.range = item->mesh;
            entry.place = Meshes::rhiPlace(item->mesh.handle);
            selectionDebugDraws.push_back(entry);
            program->setAt(members[UniformSelectionId], &debugId, 4);
        }
    }

    DrawCommand draw;
    draw.uniformOffset = appendUniforms(program);
    draw.instanceOffset = appendInstances(matrices, count, motions);
    draw.instances = quint32(count);
    draw.vertexBuffer = buffers.vertexBuffer;
    draw.vertexOffset = buffers.vertexOffset;
    if (item->mesh.indexed) {
        if (buffers.indexBuffer == nullptr)
            return;
        draw.indexBuffer = buffers.indexBuffer;
        draw.indexOffset = buffers.indexOffset + item->mesh.indexOffset;
        draw.indexFormat = item->mesh.indexType == RenderItem::INDEX_U32
                ? QRhiCommandBuffer::IndexUInt32 : QRhiCommandBuffer::IndexUInt16;
        draw.baseVertex = item->mesh.baseVertex;
    } else {
        draw.first = item->mesh.first;
    }
    // A mesh in a shared buffer at a whole number of vertices is drawn from
    // the buffer's start, its place in the draw (base vertex, first vertex):
    // the draws of one buffer keep one vertex input (6,300 inputs for 12,000
    // draws at Prudnik's freight station). Terrain reads the vertex index
    // (TerrainPatch.glsl) and keeps its own.
    const quint32 stride = quint32(std::max(1, int(buffers.layout))) * quint32(sizeof(float));
    if (buffers.format == MeshData::FloatLayout && program->kind != RhiProgram::TERRAIN
            && draw.vertexOffset != 0 && draw.vertexOffset % stride == 0
            && (!item->mesh.indexed || baseVertex)) {
        const quint32 vertices = draw.vertexOffset / stride;
        if (item->mesh.indexed)
            draw.baseVertex += qint32(vertices);
        else
            draw.first += vertices;
        draw.vertexOffset = 0;
    }
    draw.count = item->mesh.count;
    // Pipeline state as PacketRasterState and ScopedTerrainDecal set it.
    PipelineKey key;
    key.program = program;
    key.topology = quint8(topology(item->mesh.primitive));
    key.layout = quint8(buffers.layout);
    key.format = quint8(buffers.format);
    key.blend = blending && baseProgram != PROGRAM_SELECTION && target().attachments != nullptr
            && target().attachments->color != nullptr;
    key.maxBlend = lampTileDrawing;
    // Blended PBR (glass) writes no depth in the blended pass, sorted back to
    // front. Drawn in submission order in the opaque pass (OglObj) it writes
    // it as legacy parts there do, its holes discarded (alphaCutoff): else
    // the ambient occlusion took the depth behind it, the terrain under a
    // ballast shoulder, and darkened the shoulder by it (black at dusk; the
    // user, 2026-10-27). So it does drawn in order at the end of the
    // alpha-tested pass (track and road profiles' flat layers,
    // Material::blendInOrder). Drawn in two (other profiles' blended layers,
    // Pbr::inTwoParts), its opaque texels write it, as legacy parts' do.
    const bool glassWithoutDepth = item->pbr.enabled && item->pbr.blend && pass != PASS_OPAQUE
            && !item->material.blendInOrder && texelsOf(item) != TEXELS_OPAQUE;
    key.depthWrite = !glassWithoutDepth && texelsOf(item) != TEXELS_TRANSLUCENT;
    key.decal = item->material.decal && selectionId == 0;
    key.casterBias = currentTarget == TARGET_SHADOW_CAB || currentTarget == TARGET_SHADOW_PASSING;
    // The sky enclosure maps look down on everything: single-sided roofs and
    // tunnel tubes, made to be seen from below, count too. (The sun's shadow
    // maps keep culling: unculled they cost 5-10 ms at the CMK station; the
    // lit shaders take the sun out under such covers from the enclosure.)
    key.cullBack = !item->material.doubleSided && !enclosureTarget(currentTarget);
    // Targets flipped against the backend's convention turn the winding
    // around, and so do mirrored meshes.
    key.frontCw = (frontCw != (openGlRowTarget() && !rhi->isYUpInFramebuffer()))
            != item->material.mirrored;
    key.wireframe = item->material.wireframe;
    key.depthMode = depthMode;
    key.lineWidth = quint8(std::clamp(item->material.lineWidth > 0 ? item->material.lineWidth
                                                                  : Game::oglDefaultLineWidth, 1, 255));
    key.pass = target().attachments != nullptr ? target().attachments->pipelinePass() : nullptr;
    key.colorCount = target().attachments == nullptr || target().attachments->color == nullptr ? 0
            : target().attachments->color4 != nullptr ? 4
            : target().attachments->color3 != nullptr ? 3
            : target().attachments->color2 != nullptr ? 2 : 1;
    // The uniform buffer is known when the pass runs; the resource set and
    // pipeline are made then.
    draw.pipeline = nullptr;
    draw.bindings = nullptr;
    const QSize size = target().attachments != nullptr && target().attachments->valid()
            ? target().attachments->size : QSize(1, 1);
    const float w = viewportRect[2] > 0 ? float(viewportRect[2]) : float(size.width());
    const float h = viewportRect[3] > 0 ? float(viewportRect[3]) : float(size.height());
    draw.viewport = QRhiViewport(float(viewportRect[0]), float(viewportRect[1]), w, h,
                                 depthRange[0], depthRange[1]);
    TargetState &state = target();
    state.keys.push_back(key);
    // A run of draws with one key keeps one copy of it (2,000 keys for
    // 12,000 draws at Prudnik's freight station, 670 bytes each).
    if (state.bindings.empty() || !(state.bindings.back() == bindingKey))
        state.bindings.push_back(std::move(bindingKey));
    draw.binding = quint32(state.bindings.size() - 1);
    state.draws.push_back(draw);
    RenderStats::countDraw(static_cast<RenderStats::Category>(category), 0, item->mesh.count * count);
    if (item->material.cell)
        RenderStats::countCellDraw();
    RenderStats::countPassDraw(pass);
}

void RhiRenderer::recordInstances(const std::vector<DrawInstance> &instances, const std::vector<quint32> *order,
                                  int pass, const std::vector<quint32> *subset) {
    SlotBatch batch(*this);
    std::vector<const float *> matrices;
    std::vector<quint32> motions;
    if (order == nullptr) {
        const size_t count = subset != nullptr ? subset->size() : instances.size();
        for (size_t k = 0; k < count; ++k) {
            const DrawInstance &instance = instances[subset != nullptr ? (*subset)[k] : k];
            if (!hasMesh(instance.packet) || !drawnInView(instance))
                continue;
            orderedCopies.clear();
            takeCopies(instance, orderedCopies, [&](const float *sphere) {
                return sphereVisible(instance.packet, sphere, cullFrustum);
            });
            for (const DrawCopy &draw : orderedCopies) {
                const float *matrix = copyMatrix(draw);
                const quint32 motion = copyMotion(draw);
                recordDraw(instance.packet, &matrix, 1, instance.selectionId, pass, instance.category, &motion,
                           instance.vegetation);
            }
        }
        return;
    }
    planGroups(instances, *order);
    for (const GroupPlan &plan : groupPlans) {
        const DrawInstance &first = *plannedInstances[plan.begin].instance;
        RenderItem *item = first.packet;
        if (RenderStats::inFrame())
            RenderStats::current().groupedPackets++;
        if (plan.base >= 0) {
            matrices.clear();
            motions.clear();
            const bool motion = instanceFloats > InstanceFloats;
            for (size_t k = plan.begin; k < plan.end; ++k) {
                matrices.push_back(copyMatrix(plannedInstances[k]));
                if (motion)
                    motions.push_back(copyMotion(plannedInstances[k]));
            }
            // A packet is a route shape's or a train's (in practice): one flag.
            recordDraw(item, matrices.data(), int(matrices.size()), first.selectionId,
                       pass, first.category, motions.empty() ? nullptr : motions.data(), first.vegetation);
            continue;
        }
        for (size_t k = plan.begin; k < plan.end; ++k) {
            const DrawInstance &instance = *plannedInstances[k].instance;
            const float *matrix = copyMatrix(plannedInstances[k]);
            const quint32 motion = copyMotion(plannedInstances[k]);
            recordDraw(item, &matrix, 1, instance.selectionId, pass, instance.category, &motion,
                       instance.vegetation);
        }
    }
}

const RhiRenderer::LimitedPass &RhiRenderer::limitedPass(int pass) {
    LimitedPass &limited = limitedPasses[pass];
    if (limited.frame == frameSerial)
        return limited;
    limited.frame = frameSerial;
    limited.ordered.clear();
    limited.grouped.clear();
    const PassQueue &queue = passes[pass];
    for (quint32 i = 0; i < quint32(queue.ordered.size()); ++i)
        if (hasMesh(queue.ordered[i].packet) && withinViewLimits(queue.ordered[i]))
            limited.ordered.push_back(i);
    for (quint32 index : groupedOrder(pass))
        if (hasMesh(queue.grouped[index].packet) && withinViewLimits(queue.grouped[index]))
            limited.grouped.push_back(index);
    return limited;
}

void RhiRenderer::drawPasses(RenderPass first, RenderPass last, bool consume) {
    beginFrameIfNeeded();
    // Views drawn without bands (Shape Viewer) gather the lights here.
    prepareLights();
    if (!targetReady())
        return;
    for (int pass = first; pass <= last; ++pass) {
        PassQueue &queue = passes[pass];
        // Smoke and steam (task 41) over the blended parts and the water,
        // whose translucent texels write no depth: composited before them,
        // a puff in front of a carriage left its windows drawn over it, dark
        // in a white plume. (Smoke behind a window, seen from a cab, takes no
        // tint of the glass.) Before transmission, whose copy of the frame
        // shows it.
        if (pass >= PASS_TRANSMISSION)
            applyExhaust();
        // The falling drops over the scene, before the UI; then its motion
        // blurred (task 38), before any UI, also one drawn on its own (the
        // compass).
        if (pass == PASS_UI) {
            // TAA (task 39) before them: the drops have no history.
            applyTemporal();
            if (first < PASS_UI)
                applyRain();
            applyMotionBlur();
        }
        // Blended parts in two, as Open Rails draws them: their opaque
        // texels after the alpha-tested ones, depth written; the rest back
        // to front in the blended pass without, so a window never hides the
        // cab behind it.
        // With TAA the editor's overlays wait for the resolve (kept, drawn
        // without the jitter: thin lines would be averaged fainter).
        if (pass == PASS_OVERLAY && overlaysAfterTemporal())
            continue;
        const bool twoParts = blending && baseProgram != PROGRAM_SELECTION && blendedInTwo();
        const bool opaqueTexels = opaqueTexelsIn(pass, twoParts);
        if (queue.ordered.empty() && queue.grouped.empty() && !opaqueTexels)
            continue;
        // Occlusion of the opaque scene, before blended and later passes.
        if (pass > PASS_ALPHA_TEST) {
            applyAmbientOcclusion();
            applyClouds();
            applySkyFog();
        }
        if (pass == PASS_TRANSMISSION)
            sceneCopyLevels = copyFrameForTransmission();
        // Water sees the bed: the frame and its depth so far.
        if (pass == PASS_WATER)
            waterSceneLevels = copyFrameForWater();
        // A cube face draws from the pass's draws within the cube's limits,
        // found once a frame (limitedPass).
        // The views take the cube's limits (task 53): the same list.
        const LimitedPass *limited = secondaryView && cubeLikeTarget() && viewLimitsEnabled
                ? &limitedPass(pass) : nullptr;
        const std::vector<quint32> *orderedDraws = limited != nullptr ? &limited->ordered : nullptr;
        const std::vector<quint32> *groupedDraws = limited != nullptr ? &limited->grouped : &groupedOrder(pass);
        // The alpha-tested pass's ordered draws are blended layers drawn
        // last, without the pre-pass (Material::blendInOrder).
        const bool orderedLast = pass == PASS_ALPHA_TEST;
        if (pass == PASS_ALPHA_TEST && alphaPrepass()) {
            prepassMode = DepthOnly;
            recordInstances(queue.grouped, groupedDraws, pass);
            prepassMode = DepthEqual;
        }
        if (!orderedLast)
            recordInstances(queue.ordered, nullptr, pass, orderedDraws);
        if (pass == PASS_BLENDED && opaqueTexels) {
            blendedTexels = TEXELS_OPAQUE;
            recordInstances(twoPartBlended, &twoPartOrder, pass);
        }
        if (pass == PASS_BLENDED && twoParts)
            blendedTexels = TEXELS_TRANSLUCENT;
        recordInstances(queue.grouped, groupedDraws, pass);
        prepassMode = DepthNormal;
        if (pass == PASS_ALPHA_TEST && opaqueTexels) {
            blendedTexels = TEXELS_OPAQUE;
            recordInstances(twoPartBlended, &twoPartOrder, pass);
        }
        blendedTexels = TEXELS_ALL;
        if (orderedLast)
            recordInstances(queue.ordered, nullptr, pass, orderedDraws);
        sceneCopyLevels = 0.0f;
        waterSceneLevels = 0.0f;
        if (consume)
            consumePass(queue);
    }
}

bool RhiRenderer::alphaPrepass() const {
    // Lit views (the main view, reflections, environment faces);
    // TSRE_ALPHA_PREPASS=0 draws the alpha-tested pass in one, as before
    // (at Prudnik's forest corridor 73 against 55 ms a frame).
    static const bool enabled = qEnvironmentVariable("TSRE_ALPHA_PREPASS", "1") != "0";
    return enabled && baseProgram == PROGRAM_MAIN;
}

void RhiRenderer::renderPasses(RenderPass first, RenderPass last) {
    drawPasses(first, last, true);
}

void RhiRenderer::renderPassesRetained(RenderPass first, RenderPass last) {
    drawPasses(first, last, false);
}

void RhiRenderer::renderPassesMeasured(RenderPass first, RenderPass last) {
    drawPasses(first, last, true);
}

void RhiRenderer::renderShadowCasters(float range, int statsSlot, const float *viewProjection,
                                      ShadowCasters casters, ShadowSet set, const ShadowCover *cover) {
    beginFrameIfNeeded();
    if (!targetReady())
        return;
    // Casters in range and inside the light view, instanced by packet.
    planShadowCasters(range, viewProjection, false, 0.0f, casters, set, cover);
    // The dynamic maps (task 48): where they hold something.
    if (currentTarget >= TARGET_SHADOW_NEAR && currentTarget <= TARGET_SHADOW_FAR)
        markDynamicCells(currentTarget - TARGET_SHADOW_NEAR, viewProjection);
    waitingDraws += quint64(plannedShapesWaiting);
    recordCasters(statsSlot);
}

// The cells of a dynamic map its planned casters cover: each caster's
// bounding sphere in the map's square (its outline from the sun), 1.5 m
// wider for the lit shaders' filter and normal offset. A caster without
// bounds (an animated MSTS shape's moving parts: posed packets keep none)
// marks UnboundedReach metres round its object's origin; none at all, or no
// projection, sets them all.
void RhiRenderer::markDynamicCells(int map, const float *viewProjection) {
    static const bool cellsOn = qEnvironmentVariable("TSRE_DYNAMIC_SHADOW_CELLS") != "0";
    // TSRE_DYNAMIC_SHADOW_CELLS_LOG=1: a map's casters and cells set, once a
    // second.
    static const bool cellsLog = qEnvironmentVariableIsSet("TSRE_DYNAMIC_SHADOW_CELLS_LOG");
    constexpr float UnboundedReach = 50.0f;
    quint32 *cells = dynamicCells[map];
    constexpr int Words = DynamicCellsSide * DynamicCellsSide / 32;
    std::fill(cells, cells + Words, 0u);
    if (shadowCasters.empty())
        return;
    if (!cellsOn || viewProjection == nullptr) {
        std::fill(cells, cells + Words, ~0u);
        return;
    }
    const float *m = viewProjection;
    // Clip x and y a metre along the world's axes: the rows' lengths.
    const float scaleX = std::sqrt(m[0] * m[0] + m[4] * m[4] + m[8] * m[8]);
    const float scaleY = std::sqrt(m[1] * m[1] + m[5] * m[5] + m[9] * m[9]);
    constexpr float Margin = 1.5f;
    int unbounded = 0;
    for (const DrawCopy &caster : shadowCasters) {
        const float *sphere = copySphere(caster);
        float center[3] = {sphere[0], sphere[1], sphere[2]};
        float radius = sphere[3];
        if (radius < 0.0f) {
            const float *w = copyMatrix(caster);
            std::copy(w + 12, w + 15, center);
            radius = UnboundedReach;
            ++unbounded;
        }
        const float x = m[0] * center[0] + m[4] * center[1] + m[8] * center[2] + m[12];
        const float y = m[1] * center[0] + m[5] * center[1] + m[9] * center[2] + m[13];
        const float rx = (radius + Margin) * scaleX, ry = (radius + Margin) * scaleY;
        // Clip [-1, 1] to cells.
        auto cell = [](float clip) {
            return int(std::floor((clip * 0.5f + 0.5f) * float(DynamicCellsSide)));
        };
        const int x0 = std::max(0, cell(x - rx)), x1 = std::min(DynamicCellsSide - 1, cell(x + rx));
        const int y0 = std::max(0, cell(y - ry)), y1 = std::min(DynamicCellsSide - 1, cell(y + ry));
        for (int cy = y0; cy <= y1; ++cy)
            for (int cx = x0; cx <= x1; ++cx) {
                const int bit = cy * DynamicCellsSide + cx;
                cells[bit >> 5] |= 1u << (bit & 31);
            }
    }
    static QElapsedTimer every[3];
    if (cellsLog && (!every[map].isValid() || every[map].elapsed() >= 1000)) {
        every[map].start();
        int set = 0;
        for (int i = 0; i < Words; ++i)
            set += qPopulationCount(cells[i]);
        qInfo().noquote() << QString("Dynamic shadow cells: map %1, %2 casters (%3 without bounds), %4 of %5 cells")
                                 .arg(map).arg(shadowCasters.size()).arg(unbounded).arg(set)
                                 .arg(DynamicCellsSide * DynamicCellsSide);
    }
}

void RhiRenderer::recordCasters(int statsSlot) {
    SlotBatch batch(*this);
    std::vector<const float *> matrices;
    for (const GroupPlan &plan : groupPlans) {
        const DrawInstance &first = *shadowCasters[plan.begin].instance;
        matrices.clear();
        for (size_t k = plan.begin; k < plan.end; ++k)
            matrices.push_back(copyMatrix(shadowCasters[k]));
        recordDraw(first.packet, matrices.data(), int(matrices.size()), 0, statsSlot, first.category, nullptr,
                   first.vegetation);
    }
}

void RhiRenderer::flushTarget() {
    RhiRenderSurface *s = surface();
    TargetState &state = target();
    if (s == nullptr || s->frame().commandBuffer == nullptr)
        return;
    const bool splatsPending = glowSplats.pending && currentTarget == TARGET_VIEW;
    if (state.draws.empty() && !state.clearColor && !state.clearDepth && !splatsPending)
        return;
    if (!targetReady())
        return;
    QRhiCommandBuffer *cb = s->frame().commandBuffer;
    RhiPassTimes *timer = passTimer();
    if (timer != nullptr)
        timer->begin(cb);
    if (QRhiResourceUpdateBatch *textures = RhiTextures::takeUpdates()) {
        QElapsedTimer copy;
        copy.start();
        cb->resourceUpdate(textures);
        FrameLog::add(FrameLog::CopyMs, copy.nsecsElapsed() / 1e6);
    }
    if (frameBatch == nullptr)
        frameBatch = rhi->nextResourceUpdateBatch();
    // The terrain's shade, before any pass reads it.
    prepareTerrainShade(frameBatch);
    QRhiBuffer *uniforms = uploadArena(uniformArena, QRhiBuffer::UniformBuffer, frameBatch);
    QRhiBuffer *instances = uploadArena(instanceArena, QRhiBuffer::VertexBuffer, frameBatch);
    // Resolve resource sets and pipelines now that the buffers are known: a
    // set for each run of draws with one key; a draw with the pipeline key of
    // the one before takes its pipeline.
    // Without either arena (out of memory) nothing draws: the passes clear.
    resolvedSets.resize(state.bindings.size());
    for (size_t k = 0; k < state.bindings.size(); ++k) {
        state.bindings[k].uniforms = uniforms;
        resolvedSets[k] = uniforms != nullptr && instances != nullptr ? bindings(state.bindings[k]) : nullptr;
    }
    for (size_t i = 0; i < state.draws.size(); ++i) {
        DrawCommand &draw = state.draws[i];
        draw.bindings = resolvedSets[draw.binding];
        if (draw.bindings == nullptr)
            draw.pipeline = nullptr;
        else if (i > 0 && state.draws[i - 1].bindings != nullptr && state.keys[i] == state.keys[i - 1])
            draw.pipeline = state.draws[i - 1].pipeline;
        else
            draw.pipeline = pipeline(state.keys[i]);
        draw.instanceBuffer = instances;
    }
    const bool splats = splatsPending && state.attachments->color3 != nullptr
            && uploadGlowSplats(frameBatch, state.attachments->pipelinePass(),
                                state.attachments->color4 != nullptr ? 4 : 3);
    // Clears happen at the start of the pass; otherwise the contents stay.
    int clears = (state.clearColor ? 1 : 0) | (state.clearDepth ? 2 : 0);
    // A physical sky takes the colour clear's place, before the geometry.
    const bool skyFirst = (clears & 1) && skyFor(currentTarget) && state.attachments->color != nullptr;
    if ((clears & 1) && state.attachments->color3 != nullptr) {
        // The glow (bloom) starts black, not in the background colour: the
        // clear gets a pass of its own, then the glow is cleared again.
        if (glowClear == nullptr) {
            glowClear = rhi->newTextureRenderTarget({QRhiColorAttachment(state.attachments->color3)});
            glowClearPass = glowClear->newCompatibleRenderPassDescriptor();
            glowClear->setRenderPassDescriptor(glowClearPass);
            glowClear->create();
        }
        cb->beginPass(state.attachments->targets[clears], state.color, {1.0f, 0}, frameBatch);
        frameBatch = nullptr;
        cb->endPass();
        cb->beginPass(glowClear, Qt::black, {1.0f, 0});
        cb->endPass();
        // The velocity at no motion (task 38).
        if (state.attachments->color4 != nullptr) {
            if (velocityClear == nullptr) {
                velocityClear = rhi->newTextureRenderTarget({QRhiColorAttachment(state.attachments->color4)});
                velocityClearPass = velocityClear->newCompatibleRenderPassDescriptor();
                velocityClear->setRenderPassDescriptor(velocityClearPass);
                velocityClear->create();
            }
            // x far beyond any motion: drawn by no moving instance, the
            // static world's (from depth in the blur pass).
            cb->beginPass(velocityClear, QColor::fromRgbF(64.0f, 0.0f, 0.0f, 0.0f), {1.0f, 0});
            cb->endPass();
        }
        clears = 0;
    }
    // The clouds' maps (cover, shadow) before the main view's geometry,
    // which samples the shadow.
    if (state.clearColor && currentTarget == TARGET_VIEW && !secondaryView && !selectionFlush) {
        // Last frame's matrices of moving instances, which the scene's
        // draws read (task 38).
        if (frameBatch == nullptr)
            frameBatch = rhi->nextResourceUpdateBatch();
        uploadMotionTable(frameBatch);
        prepareClouds(cb, frameBatch);
        // The fog volume after the cloud shadow map, which it reads.
        prepareFog(cb, frameBatch);
    }
    if (skyFirst) {
        drawSky(cb, *state.attachments, frameBatch);
        clears &= ~1;
    }
    cb->beginPass(state.attachments->targets[clears], state.color, {1.0f, 0}, frameBatch);
    frameBatch = nullptr;
    // State a draw shares with the one before is not set again: on OpenGL
    // every setShaderResources applies all uniforms and textures, and every
    // setVertexInput all attributes. The instance and index offsets go to
    // the draw (firstInstance, firstIndex) where they can, so the draws of
    // one mesh keep one vertex input.
    QRhiGraphicsPipeline *boundPipeline = nullptr;
    QRhiShaderResourceBindings *boundBindings = nullptr;
    quint32 boundUniformOffset = 0;
    QRhiViewport boundViewport;
    bool viewportBound = false;
    struct VertexState {
        QRhiBuffer *vertex = nullptr;
        quint32 vertexOffset = 0;
        quint32 instanceOffset = 0;
        QRhiBuffer *index = nullptr;
        quint32 indexOffset = 0;
        QRhiCommandBuffer::IndexFormat format = QRhiCommandBuffer::IndexUInt16;
        bool operator==(const VertexState &o) const {
            return vertex == o.vertex && vertexOffset == o.vertexOffset
                    && instanceOffset == o.instanceOffset && index == o.index
                    && indexOffset == o.indexOffset && format == o.format;
        }
    } boundVertex;
    bool vertexBound = false;
    for (const DrawCommand &draw : state.draws) {
        if (draw.pipeline == nullptr || draw.bindings == nullptr)
            continue;
        if (draw.pipeline != boundPipeline) {
            cb->setGraphicsPipeline(draw.pipeline);
            boundPipeline = draw.pipeline;
            // A new pipeline takes its resources and inputs again.
            boundBindings = nullptr;
            viewportBound = vertexBound = false;
        }
        if (!viewportBound || draw.viewport != boundViewport) {
            cb->setViewport(draw.viewport);
            boundViewport = draw.viewport;
            viewportBound = true;
        }
        if (draw.bindings != boundBindings || draw.uniformOffset != boundUniformOffset) {
            const QRhiCommandBuffer::DynamicOffset offset(RhiShaderSource::UniformBlockBinding,
                                                          draw.uniformOffset);
            cb->setShaderResources(draw.bindings, 1, &offset);
            debugCount("call setShaderResources");
            boundBindings = draw.bindings;
            boundUniformOffset = draw.uniformOffset;
        }
        VertexState vertex;
        vertex.vertex = draw.vertexBuffer;
        vertex.vertexOffset = draw.vertexOffset;
        quint32 firstInstance = 0;
        if (baseInstance)
            firstInstance = draw.instanceOffset / instanceStride();
        else
            vertex.instanceOffset = draw.instanceOffset;
        quint32 firstIndex = 0;
        if (draw.indexBuffer != nullptr) {
            vertex.index = draw.indexBuffer;
            vertex.format = draw.indexFormat;
            const quint32 indexSize = draw.indexFormat == QRhiCommandBuffer::IndexUInt32 ? 4 : 2;
            if (draw.indexOffset % indexSize == 0)
                firstIndex = draw.indexOffset / indexSize;
            else
                vertex.indexOffset = draw.indexOffset;
        }
        if (!vertexBound || !(vertex == boundVertex)) {
            const QRhiCommandBuffer::VertexInput inputs[2] = {
                {draw.vertexBuffer, draw.vertexOffset}, {draw.instanceBuffer, vertex.instanceOffset}};
            if (draw.indexBuffer != nullptr)
                cb->setVertexInput(0, 2, inputs, vertex.index, vertex.indexOffset, vertex.format);
            else
                cb->setVertexInput(0, 2, inputs);
            debugCount("call setVertexInput");
            boundVertex = vertex;
            vertexBound = true;
        }
        debugCount("call draw");
        if (draw.indexBuffer != nullptr)
            cb->drawIndexed(draw.count, draw.instances, firstIndex, draw.baseVertex, firstInstance);
        else
            cb->draw(draw.count, draw.instances, draw.first, firstInstance);
    }
    // After the scene, against its depth.
    if (splats)
        drawGlowSplats(cb);
    cb->endPass();
    if (timer != nullptr)
        timer->end(cb, currentTarget, targetName(currentTarget));
    state.draws.clear();
    state.keys.clear();
    state.bindings.clear();
    state.clearColor = state.clearDepth = false;
}

RhiPassTimes *RhiRenderer::passTimer() {
    if (!RhiPassTimes::enabled() || rhi == nullptr)
        return nullptr;
    if (!passTimes)
        passTimes = std::make_unique<RhiPassTimes>(rhi);
    return passTimes.get();
}

const char *RhiRenderer::targetName(int which) const {
    switch (which) {
    case TARGET_VIEW: return "view";
    case TARGET_SHADOW_NEAR: return "sun shadow near";
    case TARGET_SHADOW_MID: return "sun shadow middle";
    case TARGET_SHADOW_FAR: return "sun shadow far";
    case TARGET_SHADOW_CAB: return "sun shadow cab";
    case TARGET_SHADOW_PASSING: return "sun shadow passing";
    case TargetEnclosure: return "enclosure";
    case TargetSelection: return "selection";
    case TargetEnvironment: return "environment";
    case TargetReflection: return "reflection";
    case TargetEnclosureFar: return "enclosure far";
    case TargetEnclosureBottom: return "enclosure bottom";
    case TargetEnclosureFarBottom: return "enclosure far bottom";
    case TargetLampShadow: return "lamp maps";
    case TargetLampTile: return "lamp tiles";
    case TargetViewSurface: return "view surfaces";
    default: return which >= TargetShadowCache && which < TargetShadowCache + 6 ? "shadow cache" : "other";
    }
}

void RhiRenderer::present() {
    RhiRenderSurface *s = surface();
    if (s == nullptr || s->frame().commandBuffer == nullptr || !view.valid())
        return;
    const RhiRenderSurface::Frame &frame = s->frame();
    const double gpuSeconds = frame.commandBuffer->lastCompletedGpuTime();
    if (gpuSeconds > 0.0)
        gpuMs = float(gpuSeconds * 1000.0);
    // Bloom from the view's glow, before the frame's pass begins.
    QRhiTexture *bloomTexture = plainImage ? nullptr : renderBloom(frame.commandBuffer);
    // The view's brightness for auto exposure (task 29), then the light
    // shafts over it: like bloom, light the eye sees, not the scene the
    // exposure meters (measured with them, the exposure took back what
    // they added and gave back what they darkened; user, 2026-10-14).
    if (exposureActive())
        measureLuminance(frame.commandBuffer);
    if (!plainImage)
        applyLightShafts();
    QRhiTexture *bloomSource = bloomTexture != nullptr ? bloomTexture : dummyBlack;
    if (presentUniforms == nullptr) {
        presentUniforms = rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, 16);
        presentUniforms->create();
        presentLinear = rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
                                        QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
        presentLinear->create();
    }
    if (presentBindings != nullptr && presentBloomTexture != bloomSource) {
        delete presentBindings;
        presentBindings = nullptr;
    }
    if (presentPipeline == nullptr || presentPassKey != frame.passDescriptor
            || !presentPassKey->isCompatible(frame.passDescriptor)) {
        delete presentPipeline;
        presentPipeline = nullptr;
    }
    if (presentSampler == nullptr) {
        presentSampler = rhi->newSampler(QRhiSampler::Nearest, QRhiSampler::Nearest,
                                         QRhiSampler::None, QRhiSampler::ClampToEdge,
                                         QRhiSampler::ClampToEdge);
        presentSampler->create();
    }
    if (presentBindings == nullptr) {
        const auto fragment = QRhiShaderResourceBinding::FragmentStage;
        presentBindings = rhi->newShaderResourceBindings();
        presentBindings->setBindings({
            QRhiShaderResourceBinding::sampledTexture(0, fragment, view.color, presentSampler),
            QRhiShaderResourceBinding::sampledTexture(1, fragment, bloomSource, presentLinear),
            QRhiShaderResourceBinding::uniformBuffer(2, fragment, presentUniforms)});
        presentBindings->create();
        presentBloomTexture = bloomSource;
        delete presentPipeline;
        presentPipeline = nullptr;
    }
    if (presentPipeline == nullptr) {
        static QShader vertex, fragment;
        if (!vertex.isValid()) {
            vertex = bakeInline(fullScreenVertex(rhi).constData(), QShader::VertexStage, rhi);
            fragment = bakeInline(RhiPresentFragment, QShader::FragmentStage, rhi);
        }
        presentPipeline = rhi->newGraphicsPipeline();
        presentPipeline->setShaderStages({{QRhiShaderStage::Vertex, vertex},
                                          {QRhiShaderStage::Fragment, fragment}});
        presentPipeline->setShaderResourceBindings(presentBindings);
        presentPipeline->setRenderPassDescriptor(frame.passDescriptor);
        presentPipeline->create();
        presentPassKey = frame.passDescriptor;
    }
    // The overlay, painted top row first, over the view.
    QRhiResourceUpdateBatch *overlayUpload = nullptr;
    QRect overlayDrawn;
    const QImage *overlay = s->overlay();
    if (overlay != nullptr && !overlay->isNull()) {
        if (overlayTexture == nullptr || overlayTexture->pixelSize() != overlay->size()) {
            delete overlayBindings;
            overlayBindings = nullptr;
            delete overlayTexture;
            overlayTexture = rhi->newTexture(QRhiTexture::RGBA8, overlay->size());
            if (!overlayTexture->create()) {
                delete overlayTexture;
                overlayTexture = nullptr;
            }
        }
        if (overlayTexture != nullptr && overlayBindings == nullptr) {
            overlayBindings = rhi->newShaderResourceBindings();
            overlayBindings->setBindings({QRhiShaderResourceBinding::sampledTexture(
                                              0, QRhiShaderResourceBinding::FragmentStage,
                                              overlayTexture, presentSampler)});
            overlayBindings->create();
            delete overlayPipeline;
            overlayPipeline = nullptr;
        }
        if (overlayPipeline != nullptr && overlayPassKey != frame.passDescriptor) {
            delete overlayPipeline;
            overlayPipeline = nullptr;
        }
        if (overlayTexture != nullptr && overlayPipeline == nullptr) {
            static const char *fragment = R"(#version 440
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 fragColor;
layout(binding = 0) uniform sampler2D overlay;
void main() {
    fragColor = texture(overlay, uv);
}
)";
            static QShader vertex, overlayFragment;
            if (!overlayFragment.isValid()) {
                vertex = bakeInline(fullScreenVertex(rhi).constData(), QShader::VertexStage, rhi);
                overlayFragment = bakeInline(fragment, QShader::FragmentStage, rhi);
            }
            overlayPipeline = rhi->newGraphicsPipeline();
            overlayPipeline->setShaderStages({{QRhiShaderStage::Vertex, vertex},
                                              {QRhiShaderStage::Fragment, overlayFragment}});
            QRhiGraphicsPipeline::TargetBlend blend;
            blend.enable = true;
            blend.srcColor = QRhiGraphicsPipeline::One;
            blend.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
            blend.srcAlpha = QRhiGraphicsPipeline::One;
            blend.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
            overlayPipeline->setTargetBlends({blend});
            overlayPipeline->setFlags(QRhiGraphicsPipeline::UsesScissor);
            overlayPipeline->setShaderResourceBindings(overlayBindings);
            overlayPipeline->setRenderPassDescriptor(frame.passDescriptor);
            overlayPipeline->create();
            overlayPassKey = frame.passDescriptor;
        }
        // The texture keeps the overlay between frames: only the part painted
        // or cleared since the last upload goes up again.
        const QRect changed = s->overlayChanged() & overlay->rect();
        if (overlayTexture != nullptr && !changed.isEmpty()) {
            // Uploads keep row order; where the framebuffer's y points up the
            // view's first row is its bottom. A copy of the part, not a source
            // rectangle: QRhi's Vulkan backend sizes the staging buffer for
            // the whole image either way.
            QImage part = overlay->copy(changed);
            QPoint to = changed.topLeft();
            if (rhi->isYUpInFramebuffer()) {
                part = part.flipped(Qt::Vertical);
                to.setY(overlay->height() - changed.y() - changed.height());
            }
            QRhiTextureSubresourceUploadDescription rows(part);
            rows.setDestinationTopLeft(to);
            overlayUpload = rhi->nextResourceUpdateBatch();
            overlayUpload->uploadTexture(overlayTexture,
                                         QRhiTextureUploadDescription(QRhiTextureUploadEntry(0, 0, rows)));
        }
        overlayDrawn = s->overlayPainted() & overlay->rect();
    }
    // Tone curve, exposure, bloom strength (bloom levels add up, so their
    // sum is averaged) and warmth; none for a plain image.
    const float image[4] = {plainImage ? 0.0f : float(toneMapping()),
                            plainImage ? 1.0f : std::exp2(Game::exposure) * autoExposure(),
                            bloomTexture != nullptr
                                    ? Game::bloomStrength / float(std::max<size_t>(1, bloom.levels.size()))
                                    : 0.0f,
                            plainImage ? 0.0f : std::clamp(warmth, -1.0f, 1.0f)};
    QRhiResourceUpdateBatch *updates = overlayUpload != nullptr ? overlayUpload
                                                                : rhi->nextResourceUpdateBatch();
    updates->updateDynamicBuffer(presentUniforms, 0, sizeof(image), image);
    // The 2D user interface's new geometry, textures and uniforms.
    if (pendingUi != nullptr) {
        if (!uiDrawer)
            uiDrawer = std::make_unique<RhiUiDrawer>(rhi);
        // The swapchain's target and the grab's have a depth-stencil buffer
        // (RhiRenderSurface), cleared as the pass begins: clip masks drawn.
        uiDrawer->prepare(*pendingUi, updates, frame.passDescriptor, frame.pixelSize,
                          [this](int textureId, bool &mipmapped) { return libraryTexture(textureId, mipmapped); },
                          false, true);
        pendingUi = nullptr;
    }
    QRhiCommandBuffer *cb = frame.commandBuffer;
    cb->beginPass(frame.target, Qt::black, {1.0f, 0}, updates);
    cb->setGraphicsPipeline(presentPipeline);
    cb->setViewport(QRhiViewport(0, 0, float(frame.pixelSize.width()), float(frame.pixelSize.height())));
    cb->setShaderResources(presentBindings);
    cb->draw(3);
    if (uiDrawer)
        uiDrawer->record(cb);
    if (!overlayDrawn.isEmpty() && overlayTexture != nullptr && overlayPipeline != nullptr) {
        cb->setGraphicsPipeline(overlayPipeline);
        cb->setShaderResources(overlayBindings);
        // Scissor origin is the bottom left.
        cb->setScissor(QRhiScissor(overlayDrawn.x(),
                                   frame.pixelSize.height() - overlayDrawn.y() - overlayDrawn.height(),
                                   overlayDrawn.width(), overlayDrawn.height()));
        cb->draw(3);
    }
    cb->endPass();
}

void RhiRenderer::drawUi(UiDrawList &list) {
    pendingUi = &list;
}

unsigned int RhiRenderer::drawUiTexture(UiDrawList &list, unsigned int texture) {
    if (rhi == nullptr || list.width < 1 || list.height < 1)
        return 0;
    const QSize size(list.width, list.height);
    auto found = uiTextures.find(texture);
    // Another size: made again.
    if (found != uiTextures.end() && found->second.size != size) {
        releaseUiTexture(texture);
        found = uiTextures.end();
        texture = 0;
    }
    if (found == uiTextures.end()) {
        if (texture != 0)
            return 0;
        texture = RhiTextures::createTarget(list.width, list.height);
        QRhiTexture *made = RhiTextures::texture(texture);
        if (made == nullptr)
            return 0;
        UiTexture ui;
        ui.size = size;
        ui.target.reset(rhi->newTextureRenderTarget({QRhiColorAttachment(made)}));
        ui.pass.reset(ui.target->newCompatibleRenderPassDescriptor());
        ui.target->setRenderPassDescriptor(ui.pass.get());
        if (!ui.target->create()) {
            ui.target.reset();
            ui.pass.reset();
            RhiTextures::release(texture);
            return 0;
        }
        ui.drawer = std::make_unique<RhiUiDrawer>(rhi);
        found = uiTextures.emplace(texture, std::move(ui)).first;
    }
    found->second.pending = &list;
    return texture;
}

void RhiRenderer::releaseUiTexture(unsigned int texture) {
    // A view's (task 53): its target with it.
    if (viewTargets.count(texture) != 0) {
        releaseViewTarget(texture);
        return;
    }
    auto found = uiTextures.find(texture);
    if (found == uiTextures.end())
        return;
    // A pass of this frame may hold them: gone after it.
    if (found->second.target)
        found->second.target.release()->deleteLater();
    if (found->second.pass)
        found->second.pass.release()->deleteLater();
    if (found->second.depthStencil)
        found->second.depthStencil.release()->deleteLater();
    RhiTextures::release(texture);
    uiTextures.erase(found);
}

// The UI textures with a list waiting (drawUiTexture): each in a pass of
// its own, cleared to nothing, then its mipmaps; before the frame's
// passes, which may sample them.
void RhiRenderer::drawUiTextures() {
    RhiRenderSurface *s = surface();
    if (s == nullptr || s->frame().commandBuffer == nullptr)
        return;
    QRhiCommandBuffer *cb = nullptr;
    for (auto &entry : uiTextures) {
        UiTexture &ui = entry.second;
        if (ui.pending == nullptr)
            continue;
        UiDrawList &list = *ui.pending;
        ui.pending = nullptr;
        QRhiTexture *texture = RhiTextures::texture(entry.first);
        if (texture == nullptr)
            continue;
        if (cb == nullptr) {
            cb = s->frame().commandBuffer;
            // The documents' images uploaded first.
            if (QRhiResourceUpdateBatch *textures = RhiTextures::takeUpdates()) {
                QElapsedTimer copy;
                copy.start();
                cb->resourceUpdate(textures);
                FrameLog::add(FrameLog::CopyMs, copy.nsecsElapsed() / 1e6);
            }
        }
        // Clip masks (task scripting 12): a stencil the first time the list
        // holds them, the target and its pass made again with it (the
        // drawer's pipelines follow the pass).
        if (list.clipMasks && !ui.depthStencil) {
            // The buffer made before the pass that describes it: Vulkan
            // picks its format as it is made (made after, the pass had no
            // stencil and the masks did nothing; task scripting 13 found it).
            std::unique_ptr<QRhiRenderBuffer> depthStencil(
                    rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, ui.size));
            const bool made = depthStencil->create();
            QRhiTextureRenderTargetDescription description(QRhiColorAttachment(texture), depthStencil.get());
            std::unique_ptr<QRhiTextureRenderTarget> target(rhi->newTextureRenderTarget(description));
            std::unique_ptr<QRhiRenderPassDescriptor> pass(target->newCompatibleRenderPassDescriptor());
            target->setRenderPassDescriptor(pass.get());
            if (made && target->create()) {
                ui.target.release()->deleteLater();
                ui.pass.release()->deleteLater();
                ui.target = std::move(target);
                ui.pass = std::move(pass);
                ui.depthStencil = std::move(depthStencil);
            }
        }
        QRhiResourceUpdateBatch *batch = rhi->nextResourceUpdateBatch();
        ui.drawer->prepare(list, batch, ui.pass.get(), ui.size,
                           [this](int textureId, bool &mipmapped) { return libraryTexture(textureId, mipmapped); },
                           true, ui.depthStencil != nullptr);
        cb->beginPass(ui.target.get(), QColor::fromRgbF(0.0f, 0.0f, 0.0f, 0.0f), {1.0f, 0}, batch);
        ui.drawer->record(cb);
        cb->endPass();
        QRhiResourceUpdateBatch *mipmaps = rhi->nextResourceUpdateBatch();
        mipmaps->generateMips(texture);
        cb->resourceUpdate(mipmaps);
    }
}

void RhiRenderer::renderFrame() {
    if (traceDraws && !debugCounts.isEmpty()) {
        for (auto it = debugCounts.cbegin(); it != debugCounts.cend(); ++it)
            qInfo().noquote() << "rhi-trace" << it.key() << it.value();
        debugCounts.clear();
        qInfo().noquote() << "rhi-trace pipelines" << pipelines.size() << "resource sets"
                          << resourceSets.size();
        // The driver memory QRhi allocated (Vulkan: its allocator's blocks).
        const QRhiStats stats = rhi->statistics();
        qInfo().noquote() << "rhi-trace memory at" << QDateTime::currentMSecsSinceEpoch()
                          << "blocks" << stats.blockCount << "allocations"
                          << stats.allocCount << "used MB" << stats.usedBytes / 1048576
                          << "unused MB" << stats.unusedBytes / 1048576 << "total MB"
                          << stats.totalUsageBytes / 1048576 << "meshes"
                          << Meshes::rhiTraceSummary() << "textures"
                          << RhiTextures::memorySummary();
    }
    drawPasses(PASS_SKY, PASS_UI, true);
    applyAmbientOcclusion();
    applyClouds();
    applySkyFog();
    applyExhaust();
    applyTemporal();
    applyRain();
    applyMotionBlur();
    flushTarget();
    // The view goes to the frame when the surface ends it, after the
    // client painted its overlay.
    if (RhiRenderSurface *s = surface())
        s->setFrameEnd([this] { present(); });
    clearQueues();
    if (RenderStats::inFrame()) {
        RenderStats::FrameStats &frame = RenderStats::current();
        frame.texturesCreated = quint64(creation.textures);
        frame.textureCreateMs = creation.textureNs / 1e6;
        frame.meshCreateMs = creation.meshNs / 1e6;
        frame.bindingCreateMs = creation.bindingNs / 1e6;
        frame.pipelineCreateMs = creation.pipelineNs / 1e6;
        frame.uploadsDeferred = quint64(uploadsDeferred);
        frame.exposureActive = exposureActive();
        frame.exposureMeasured = luminance.measured;
        frame.exposureMeasuredLog2 = luminance.measuredLog2;
        frame.exposureReferenceLog2 = exposureControl.referenceLog2;
        frame.exposureCorrection = luminance.correction;
        frame.exposureBias = exposureControl.biasStops;
    }
    if (FrameLog::active()) {
        FrameLog::add(FrameLog::TexturesMade, creation.textures);
        FrameLog::add(FrameLog::TextureMs, creation.textureNs / 1e6);
        FrameLog::add(FrameLog::MeshMs, creation.meshNs / 1e6);
        FrameLog::add(FrameLog::UploadsDeferred, uploadsDeferred);
    }
    Renderer::renderFrame();
}

void RhiRenderer::logCreation() {
    const Creation &c = creation;
    const qint64 total = c.pipelineNs + c.bindingNs + c.textureNs + c.meshNs;
    if (total > 100000000)
        qInfo().noquote() << QString("QRhi frame made resources for %1 ms: %2 pipelines %3 ms, %4 resource sets %5 ms, "
                                     "%6 textures %7 ms, meshes %8 ms")
                             .arg(total / 1e6, 0, 'f', 1).arg(c.pipelines).arg(c.pipelineNs / 1e6, 0, 'f', 1)
                             .arg(c.bindings).arg(c.bindingNs / 1e6, 0, 'f', 1).arg(c.textures)
                             .arg(c.textureNs / 1e6, 0, 'f', 1).arg(c.meshNs / 1e6, 0, 'f', 1);
    creation = Creation();
    uploadsDeferred = 0;
}

void RhiRenderer::resetFrame() {
    // A frame without a UI draws none.
    pendingUi = nullptr;
    beginFrameIfNeeded();
    logCreation();
    QueueRenderer::resetFrame();
    lightsPrepared = false;
    glowSplats.gathered = glowSplats.pending = false;
    ambientOcclusionApplied = false;
    sceneProjectionValid = false;
    skyResources.viewRendered = false;
    skyResources.usesThisFrame = 0;
    cloudsApplied = false;
    cloudsPrepared = false;
    reflectionCloudsApplied = false;
    shaftsApplied = false;
    fogResources.ready = false;
    fogResources.skyApplied = false;
    rainApplied = false;
    exhaustApplied = false;
    motionBlurApplied = false;
    temporalApplied = false;
    overlayProjectionValid = false;
    viewMotionTaken = false;
    std::fill(std::begin(skyInverseValid), std::end(skyInverseValid), false);
    viewInverseValid = false;
}

void RhiRenderer::writeLightUniforms(RhiProgram *program) {
    program->setVec("localLightGrid", lightGrid.origin[0], lightGrid.origin[1], lightGrid.origin[2],
                    lightGrid.horizontalCell);
    const bool textures = lightData != nullptr && lightCells != nullptr && lightIndices != nullptr;
    program->setVec("localLightLayers", lightGrid.verticalCell,
                    textures ? float(lightGrid.lightCount()) : 0.0f, float(LightGrid::CellsY));
}

void RhiRenderer::prepareLights() {
    if (lightsPrepared)
        return;
    lightsPrepared = true;
    // The signals' grid for the fog (signal and train lamps' glow
    // emitters), from the same queue as the lamps: gathered in the fog's
    // own preparation it came from a queue the views drawn before had
    // already taken, empty but in frames without them (the user,
    // 2026-10-17: train lamps strobing in fog, their light in it mostly
    // gone, dragged with the camera).
    // (Whether the view's sky takes fog is not known yet: the fog's own.)
    if ((fogFogged() || fog.rain > 0.05f) && !fogResources.unsupported)
        if (QRhiResourceUpdateBatch *uploads = RhiTextures::updates())
            prepareSignalGrid(uploads);
    // Programs take the grid of this frame whatever happens below.
    struct Write {
        RhiRenderer *renderer;
        ~Write() {
            for (auto &program : renderer->programs)
                if (program->valid())
                    renderer->writeLightUniforms(program.get());
        }
    } write{this};
    QElapsedTimer timer;
    timer.start();
    gatherFrameLights(frameLights);
    lightsTile[0] = viewTile[0];
    lightsTile[1] = viewTile[1];
    assignLampShadows(frameLights);
    // Static scenes keep their grid: the lights and the camera's grid
    // window decide it.
    quint64 hash = 1469598103934665603ull;
    auto mix = [&hash](const void *data, size_t bytes) {
        const unsigned char *p = static_cast<const unsigned char *>(data);
        for (size_t i = 0; i < bytes; ++i)
            hash = (hash ^ p[i]) * 1099511628211ull;
    };
    for (const LightGrid::Light &light : frameLights) {
        // Field by field: the struct's padding is not initialised.
        mix(light.position, sizeof(light.position));
        mix(light.direction, sizeof(light.direction));
        mix(light.color, sizeof(light.color));
        const float shape[4] = {light.range, light.radius, light.cosInner, light.cosOuter};
        mix(shape, sizeof(shape));
        mix(&light.spot, sizeof(light.spot));
        mix(&light.ambient, sizeof(light.ambient));
        mix(&light.shadowLayer, sizeof(light.shadowLayer));
        mix(&light.shadowSet, sizeof(light.shadowSet));
    }
    const float window[3] = {std::floor(viewPosition[0] / LightGrid::Step),
                             std::floor(viewPosition[1] / LightGrid::MaxHeight),
                             std::floor(viewPosition[2] / LightGrid::Step)};
    mix(window, sizeof(window));
    if (hash == lightsHash && lightData != nullptr && !frameLights.empty())
        return;
    lightsHash = hash;
    const qint64 gathered = timer.nsecsElapsed();
    lightGrid.build(frameLights, viewPosition);
    if (traceDraws) {
        traceLampCasters(frameLights, viewPosition);
        const LightGrid::Stats cells = lightGrid.stats(viewPosition);
        qInfo() << "rhi-trace lights" << frameLights.size() << "binned" << lightGrid.lightCount()
                << "ms" << timer.nsecsElapsed() / 1e6 << "gather ms" << gathered / 1e6
                << "cell" << lightGrid.horizontalCell << lightGrid.verticalCell << "cells with lamps" << cells.cells
                << "lamps a cell: most" << cells.longest << "mean" << cells.mean << "at the eye" << cells.at
                << "upload KB" << lightGrid.uploadBytes() / 1024
                << "indices" << lightGrid.indexTexels.size() << "eye" << viewPosition[0]
                << viewPosition[1] << viewPosition[2]
                << "first" << (frameLights.empty() ? QString() : QString("%1 %2 %3 r%4")
                       .arg(frameLights[0].position[0]).arg(frameLights[0].position[1])
                       .arg(frameLights[0].position[2]).arg(frameLights[0].range));
    }
    if (lightGrid.empty())
        return;
    QRhiResourceUpdateBatch *batch = RhiTextures::updates();
    if (batch == nullptr)
        return;
    if (!uploadLightGrid(lightGrid, lightData, lightCells, lightIndices, batch))
        lightGrid = LightGrid();
}

bool RhiRenderer::uploadLightGrid(const LightGrid &grid, QRhiTexture *&data, QRhiTexture *&cells,
                                  QRhiTexture *&indices, QRhiResourceUpdateBatch *batch) {
    // Textures grow to the frame's needs and are written from the top.
    auto ensure = [this](QRhiTexture *&texture, QRhiTexture::Format format, int width, int rows) {
        if (texture != nullptr && texture->pixelSize().height() >= rows)
            return texture != nullptr;
        int capacity = 16;
        while (capacity < rows)
            capacity *= 2;
        delete texture;
        texture = rhi->newTexture(format, QSize(width, capacity));
        if (!texture->create()) {
            delete texture;
            texture = nullptr;
        }
        return texture != nullptr;
    };
    auto upload = [batch](QRhiTexture *texture, const std::vector<float> &texels, int width,
                          int components) {
        const int rows = int(texels.size() / size_t(width * components));
        QRhiTextureSubresourceUploadDescription description(
                    texels.data(), quint32(texels.size() * sizeof(float)));
        description.setSourceSize(QSize(width, rows));
        batch->uploadTexture(texture, QRhiTextureUploadDescription(QRhiTextureUploadEntry(0, 0, description)));
    };
    const int lights = grid.lightCount();
    const int indexRows = int(grid.indexTexels.size() / LightGrid::IndexWidth);
    if (!ensure(data, QRhiTexture::RGBA32F, LightGrid::LightTexels, lights)
            || !ensure(cells, QRhiTexture::R32F, LightGrid::CellsWidth, LightGrid::CellRows)
            || !ensure(indices, QRhiTexture::R32F, LightGrid::IndexWidth, indexRows))
        return false;
    upload(data, grid.lightTexels, LightGrid::LightTexels, 4);
    upload(cells, grid.cellTexels, LightGrid::CellsWidth, 1);
    upload(indices, grid.indexTexels, LightGrid::IndexWidth, 1);
    return true;
}

void RhiRenderer::releaseLights() {
    delete lightData;
    delete lightCells;
    delete lightIndices;
    lightData = lightCells = lightIndices = nullptr;
    lightGrid = LightGrid();
    lightsHash = 0;
    delete signalData;
    delete signalCells;
    delete signalIndices;
    signalData = signalCells = signalIndices = nullptr;
    signalGrid = LightGrid();
    signalHash = 0;
    releaseLampShadows();
}

void RhiRenderer::gatherFrameLights(std::vector<LightGrid::Light> &lights, bool carsOnly) {
    lights.clear();
    if (!Game::localLightsEnabled)
        return;
    // With the sky enclosure the lamps keep their strength here and the
    // shaders dim them where the sky is open (task 27).
    const float day = enclosure.enabled && enclosureDrawn && enclosureMap.valid() && !exposureActive()
            ? 1.0f : gluu->localLightAdaptation;
    // With auto exposure the lamps reach as far as they show: their
    // ranges follow the exposure, in half stops so that adapting does
    // not rebuild the grid each frame (task 29).
    const float shown = exposureActive() ? std::exp2(std::round(std::log2(autoExposure()) * 2.0f) * 0.5f) : 1.0f;
    gatherLights(lights, Game::localLightsExposure * day, Game::localLightsEmissiveGain * day, false, 0.0f, shown,
                 carsOnly);
}

QHash<const void *, int> RhiRenderer::carBoxIndex() const {
    QHash<const void *, int> index;
    const std::vector<CarBox> &boxes = carBoxes();
    for (int i = 0; i < int(boxes.size()); i += 1 + boxes[size_t(i)].inner)
        if (!index.contains(boxes[size_t(i)].car))
            index.insert(boxes[size_t(i)].car, i);
    return index;
}

int RhiRenderer::carLamp(const LightGrid::Light &light, const QHash<const void *, int> &boxes) const {
    static const bool off = qEnvironmentVariableIsSet("TSRE_CAR_LAMP_SHADOWS")
            && qEnvironmentVariableIntValue("TSRE_CAR_LAMP_SHADOWS") == 0;
    // Own, or a point with Scene (as Own, task 57).
    const bool own = light.shadows == RenderItem::Light::SHADOWS_OWN
            || (!light.spot && light.shadows == RenderItem::Light::SHADOWS_SCENE);
    if (off || !own || light.ambient || light.signal || light.emissive || light.owner == nullptr
            || light.source == 0)
        return -1;
    // A car with boxes (not a static consist's, whose lamps keep the world's
    // cached maps, the car in them).
    const auto found = boxes.constFind(light.owner);
    return found == boxes.cend() ? -1 : found.value();
}

std::vector<int> RhiRenderer::carLamps(const std::vector<LightGrid::Light> &lights) const {
    std::vector<int> out(lights.size(), -1);
    if (carBoxes().empty())
        return out;
    const QHash<const void *, int> boxes = carBoxIndex();
    for (size_t i = 0; i < lights.size(); ++i)
        out[i] = carLamp(lights[i], boxes);
    return out;
}

quint64 RhiRenderer::carLampKey(const LightGrid::Light &light) {
    const quint64 values[2] = {quint64(reinterpret_cast<quintptr>(light.owner)), light.source};
    quint64 hash = 14695981039346656037ull;
    const unsigned char *p = reinterpret_cast<const unsigned char *>(values);
    for (size_t i = 0; i < sizeof(values); ++i)
        hash = (hash ^ p[i]) * 1099511628211ull;
    return hash == 0 ? 1 : hash;
}

void RhiRenderer::carBoxInverse(const float *toWorld, float *inverse) {
    // The box's axes are perpendicular (a car's placement: a turn, no
    // shear): each a row of the inverse over its length squared.
    std::fill(inverse, inverse + 16, 0.0f);
    for (int a = 0; a < 3; ++a) {
        const float *axis = toWorld + a * 4;
        const float squared = axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2];
        const float scale = squared > 0.0f ? 1.0f / squared : 0.0f;
        float offset = 0.0f;
        for (int k = 0; k < 3; ++k) {
            inverse[k * 4 + a] = axis[k] * scale;
            offset += axis[k] * toWorld[12 + k];
        }
        inverse[12 + a] = -offset * scale;
    }
    inverse[15] = 1.0f;
}

void RhiRenderer::cubeFrame(const CarBox &box, const float *lamp, float nearPlane, float farPlane,
                            float *frame) const {
    // Rows: the car's axes (its box's, unit long); the lamp at the origin.
    std::fill(frame, frame + 16, 0.0f);
    for (int a = 0; a < 3; ++a) {
        const float *axis = box.toWorld + a * 4;
        const float length = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
        float offset = 0.0f;
        for (int k = 0; k < 3; ++k) {
            const float unit = length > 0.0f ? axis[k] / length : (k == a ? 1.0f : 0.0f);
            frame[k * 4 + a] = unit;
            offset += unit * lamp[k];
        }
        frame[12 + a] = -offset;
    }
    frame[3] = nearPlane;
    frame[7] = farPlane;
    frame[15] = 1.0f;
}

void RhiRenderer::cubeFaceMatrix(const float *frame, int face, float *matrix) {
    // Along +x, -x, +y, -y, +z, -z of the cube's frame; up +y, or +z
    // looking along y (LocalLights.glsl's localLightCubeClip, the same).
    static constexpr float Ahead[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};
    static constexpr float Up[6][3] = {{0, 1, 0}, {0, 1, 0}, {0, 0, 1}, {0, 0, 1}, {0, 1, 0}, {0, 1, 0}};
    float eye[3] = {0.0f, 0.0f, 0.0f};
    float centre[3] = {Ahead[face][0], Ahead[face][1], Ahead[face][2]};
    float up[3] = {Up[face][0], Up[face][1], Up[face][2]};
    float view[16], projection[16], cube[16], viewed[16];
    Mat4::lookAt(view, eye, centre, up);
    Mat4::perspective(projection, float(M_PI) / 2.0f, 1.0f, frame[3], frame[7]);
    std::copy(frame, frame + 16, cube);
    cube[3] = cube[7] = cube[11] = 0.0f;
    cube[15] = 1.0f;
    Mat4::multiply(viewed, view, cube);
    Mat4::multiply(matrix, projection, viewed);
}

RhiRenderer::MovingGroups RhiRenderer::groupMovingLamps(const std::vector<LightGrid::Light> &lights,
                                                         const std::vector<int> &carLamps) {
    static const bool perLight = qEnvironmentVariableIsSet("TSRE_LAMP_MOVING_PER_LIGHT");
    const float together = std::cos(30.0f * float(M_PI) / 180.0f);
    MovingGroups groups;
    groups.group.assign(lights.size(), -1);
    // Sums of the members' places and ways, and how many.
    std::vector<int> members;
    QHash<const void *, int> perCar;
    for (size_t i = 0; i < lights.size(); ++i) {
        const LightGrid::Light &light = lights[i];
        if (!light.spot || light.signal || light.emissive || !light.moving || light.owner == nullptr
                || light.shadows == RenderItem::Light::SHADOWS_NONE || (i < carLamps.size() && carLamps[i] >= 0))
            continue;
        int found = -1;
        for (int g = 0; g < int(groups.lamps.size()) && found < 0 && !perLight; ++g) {
            const LightGrid::Light &lamp = groups.lamps[size_t(g)];
            if (lamp.owner != light.owner)
                continue;
            const float *d = lamp.direction;
            const float length = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            const float dot = (d[0] * light.direction[0] + d[1] * light.direction[1] + d[2] * light.direction[2])
                    / std::max(length, 1e-6f);
            if (dot > together)
                found = g;
        }
        if (found < 0) {
            found = int(groups.lamps.size());
            LightGrid::Light lamp = light;
            std::fill(lamp.position, lamp.position + 3, 0.0f);
            std::fill(lamp.direction, lamp.direction + 3, 0.0f);
            lamp.range = 0.0f;
            lamp.cosOuter = 1.0f;
            groups.lamps.push_back(lamp);
            groups.keys.push_back(movingLampKey(light.owner, perCar[light.owner]++));
            members.push_back(0);
        }
        LightGrid::Light &lamp = groups.lamps[size_t(found)];
        for (int c = 0; c < 3; ++c) {
            lamp.position[c] += light.position[c];
            lamp.direction[c] += light.direction[c];
        }
        lamp.range = std::max(lamp.range, light.range);
        lamp.cosInner = std::min(lamp.cosInner, light.cosInner);
        ++members[size_t(found)];
        groups.group[i] = found;
    }
    for (size_t g = 0; g < groups.lamps.size(); ++g) {
        LightGrid::Light &lamp = groups.lamps[g];
        float length = 0.0f;
        for (int c = 0; c < 3; ++c) {
            lamp.position[c] /= float(members[g]);
            length += lamp.direction[c] * lamp.direction[c];
        }
        length = std::sqrt(length);
        for (float &c : lamp.direction)
            c = length > 1e-6f ? c / length : 0.0f;
        lamp.cosOuter = 1.0f;
    }
    // The group's cone as wide as its members' together: each member's
    // cone, its way off the middle added.
    for (size_t i = 0; i < lights.size(); ++i) {
        if (groups.group[i] < 0)
            continue;
        const LightGrid::Light &light = lights[i];
        LightGrid::Light &lamp = groups.lamps[size_t(groups.group[i])];
        const float dot = std::clamp(lamp.direction[0] * light.direction[0] + lamp.direction[1] * light.direction[1]
                                             + lamp.direction[2] * light.direction[2], -1.0f, 1.0f);
        const float angle = std::acos(dot) + std::acos(std::clamp(light.cosOuter, -1.0f, 1.0f));
        lamp.cosOuter = std::min(lamp.cosOuter, std::cos(std::min(angle, float(M_PI))));
    }
    return groups;
}

quint64 RhiRenderer::movingLampKey(const void *car, int order) {
    const quint64 values[2] = {quint64(reinterpret_cast<quintptr>(car)), quint64(order) | (quint64(1) << 63)};
    quint64 hash = 1469598103934665603ull;
    const unsigned char *p = reinterpret_cast<const unsigned char *>(values);
    for (size_t i = 0; i < sizeof(values); ++i)
        hash = (hash ^ p[i]) * 1099511628211ull;
    return hash == 0 ? 1 : hash;
}

// A lamp's key: its place in the world (the tile's metres added) to a
// centimetre and its way, so its map survives the camera's tile changing.
quint64 RhiRenderer::lampShadowKey(const LightGrid::Light &light, const int *tile) const {
    const qint64 values[6] = {qint64(std::llround((double(tile[0]) * 2048.0 + light.position[0]) * 100.0)),
                              qint64(std::llround(double(light.position[1]) * 100.0)),
                              qint64(std::llround((double(tile[1]) * 2048.0 + light.position[2]) * 100.0)),
                              qint64(std::lround(light.direction[0] * 1000.0f)),
                              qint64(std::lround(light.direction[1] * 1000.0f)),
                              qint64(std::lround(light.direction[2] * 1000.0f))};
    quint64 hash = 1469598103934665603ull;
    const unsigned char *p = reinterpret_cast<const unsigned char *>(values);
    for (size_t i = 0; i < sizeof(values); ++i)
        hash = (hash ^ p[i]) * 1099511628211ull;
    return hash == 0 ? 1 : hash;
}

// The lamp's view: from it along its way, as wide as its cone (to 150
// degrees, below), to its reach.
void RhiRenderer::lampShadowMatrix(const LightGrid::Light &light, float *matrix, float nearPlane) const {
    // As wide as the cone to 150 degrees: a street lamp's 75 degree cone
    // whole, its light out to its reach (a lamp 8 m up or higher); 120
    // degrees left a ring 13 to 28 m from a 9 m lamp lit through
    // everything. TSRE_LAMP_SHADOW_FOV: the widest view in degrees.
    static const float widest = float(qEnvironmentVariableIsSet("TSRE_LAMP_SHADOW_FOV")
                                      ? std::clamp(qEnvironmentVariableIntValue("TSRE_LAMP_SHADOW_FOV"), 60, 170) : 150);
    const float outer = std::acos(std::clamp(light.cosOuter, -1.0f, 1.0f));
    const float fov = std::clamp(2.0f * outer, 0.2f, widest * float(M_PI) / 180.0f);
    float eye[3] = {light.position[0], light.position[1], light.position[2]};
    float centre[3] = {eye[0] + light.direction[0], eye[1] + light.direction[1], eye[2] + light.direction[2]};
    float up[3] = {0.0f, 1.0f, 0.0f};
    if (std::abs(light.direction[1]) > 0.9f) {
        up[1] = 0.0f;
        up[2] = 1.0f;
    }
    float view[16], projection[16];
    Mat4::lookAt(view, eye, centre, up);
    Mat4::perspective(projection, fov, 1.0f, nearPlane,
                      std::clamp(light.range, nearPlane * 2.0f, LampShadowFar));
    Mat4::multiply(matrix, projection, view);
}

bool RhiRenderer::createLampShadowSet(int set, int layers, int tiles, int size, QRhiTexture::Format format,
                                      int cubes, int cubeTiles) {
    releaseLampShadowSet(set);
    LampShadowSet &maps = lampShadowSets[set];
    if (rhi == nullptr || layers < 1 || size < 1)
        return false;
    const QSize pixels(size, size);
    // The maps' layers, the cubes' (task 46 C), the tiles, then the cube
    // tiles (task 57).
    const int mapped = layers + CubeFaces * cubes;
    maps.array = rhi->newTextureArray(format, mapped + tiles + CubeFaces * cubeTiles, pixels, 1,
                                      QRhiTexture::RenderTarget | QRhiTexture::UsedAsTransferSource);
    maps.depth = rhi->newTexture(QRhiTexture::D32F, pixels, 1, QRhiTexture::RenderTarget);
    if (!maps.array->create() || !maps.depth->create()) {
        releaseLampShadowSet(set);
        return false;
    }
    maps.targets.resize(size_t(mapped));
    for (int layer = 0; layer < mapped; ++layer) {
        Attachments &target = maps.targets[size_t(layer)];
        target.color = maps.array;
        target.depth = maps.depth;
        target.colorLayer = layer;
        target.ownsColor = target.ownsDepth = false;
        // Looked up by projection, as the sun's maps.
        target.openGlRows = true;
        target.size = pixels;
        if (!buildTargets(target)) {
            releaseLampShadowSet(set);
            return false;
        }
        if (layer > 0)
            target.sharedPass = maps.targets[0].passes[0];
    }
    maps.cubeBase = layers;
    // The tiles: colour alone (the cars over the map: no depth test).
    maps.tileBase = mapped;
    maps.tileTargets.resize(size_t(tiles));
    for (int tile = 0; tile < tiles; ++tile) {
        Attachments &target = maps.tileTargets[size_t(tile)];
        target.color = maps.array;
        target.depth = nullptr;
        target.colorLayer = mapped + tile;
        target.ownsColor = target.ownsDepth = false;
        target.openGlRows = true;
        target.size = pixels;
        if (!buildTargets(target)) {
            releaseLampShadowSet(set);
            return false;
        }
        if (tile > 0)
            target.sharedPass = maps.tileTargets[0].passes[0];
    }
    // The cube tiles' faces: colour alone, as the tiles.
    maps.cubeTileBase = mapped + tiles;
    maps.cubeTileTargets.resize(size_t(CubeFaces * cubeTiles));
    for (int face = 0; face < CubeFaces * cubeTiles; ++face) {
        Attachments &target = maps.cubeTileTargets[size_t(face)];
        target.color = maps.array;
        target.depth = nullptr;
        target.colorLayer = maps.cubeTileBase + face;
        target.ownsColor = target.ownsDepth = false;
        target.openGlRows = true;
        target.size = pixels;
        if (!buildTargets(target)) {
            releaseLampShadowSet(set);
            return false;
        }
        if (face > 0)
            target.sharedPass = maps.cubeTileTargets[0].passes[0];
    }
    if (tiles > 0 || cubeTiles > 0) {
        maps.staging = rhi->newTextureArray(format, 1, pixels, 1, QRhiTexture::UsedAsTransferSource);
        if (!maps.staging->create()) {
            releaseLampShadowSet(set);
            return false;
        }
    }
    maps.tileOwners.assign(size_t(tiles), 0);
    maps.cubeTileOwners.assign(size_t(cubeTiles), 0);
    maps.size = size;
    maps.format = format;
    maps.owners.assign(size_t(layers), 0);
    maps.cubeOwners.assign(size_t(cubes), 0);
    // The set's maps went with its old array (a cube tile is the cubes'
    // set's).
    for (LampShadow &entry : lampShadows) {
        entry.layer[set] = -1;
        entry.drawn[set] = false;
        if (entry.tileSet == set)
            entry.tileSet = entry.tile = -1;
        if (entry.cubeSet == set) {
            entry.cubeSet = entry.cubeSlot = -1;
            entry.cubeDrawn = entry.cubeStale = false;
            entry.cubeFaces = 0;
        }
        if (cubes > 0)
            entry.cubeTile = -1;
    }
    return true;
}

void RhiRenderer::releaseLampShadowSet(int set) {
    LampShadowSet &maps = lampShadowSets[set];
    if (maps.array != nullptr)
        forgetResourceSets({maps.array});
    for (Attachments &target : maps.targets)
        releaseAttachments(target);
    maps.targets.clear();
    for (Attachments &target : maps.tileTargets)
        releaseAttachments(target);
    maps.tileTargets.clear();
    maps.tileOwners.clear();
    maps.tileBase = 0;
    const bool cubeTiles = !maps.cubeTileTargets.empty();
    for (Attachments &target : maps.cubeTileTargets)
        releaseAttachments(target);
    maps.cubeTileTargets.clear();
    maps.cubeTileOwners.clear();
    maps.cubeTileBase = 0;
    delete maps.staging;
    maps.staging = nullptr;
    delete maps.array;
    delete maps.depth;
    maps.array = maps.depth = nullptr;
    maps.size = 0;
    maps.format = QRhiTexture::UnknownFormat;
    maps.owners.clear();
    for (LampShadow &entry : lampShadows) {
        if (entry.tileSet == set)
            entry.tileSet = entry.tile = -1;
        if (cubeTiles)
            entry.cubeTile = -1;
    }
}

void RhiRenderer::releaseLampShadows() {
    for (int set = 0; set < LampShadowSets; ++set)
        releaseLampShadowSet(set);
    lampShadows.clear();
}

RenderItem *RhiRenderer::lampBox() {
    if (lampBoxItem != nullptr)
        return lampBoxItem;
    // A unit cube, [-1, 1] cubed, as triangles wound outward; drawn as if
    // mirrored, its back faces only: the far side of a box from the lamp
    // stored, so what lies within it (its car's roof and walls) stays lit
    // and what lies beyond it falls in its shadow.
    static const float corner[8][3] = {{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1},
                                       {-1, -1, 1},  {1, -1, 1},  {1, 1, 1},  {-1, 1, 1}};
    static const int face[6][4] = {{0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4}, {3, 7, 6, 2}, {0, 4, 7, 3}, {1, 2, 6, 5}};
    std::vector<float> vertices;
    for (const auto &f : face)
        for (const int k : {f[0], f[1], f[2], f[0], f[2], f[3]})
            vertices.insert(vertices.end(), corner[k], corner[k] + 3);
    MeshData data;
    data.layout = RenderItem::V;
    data.vertices = std::move(vertices);
    const MeshHandle mesh = Meshes::create(std::move(data));
    if (!mesh.valid())
        return nullptr;
    auto *box = new RenderItem();
    box->mesh.handle = mesh;
    box->mesh.first = 0;
    box->mesh.count = 36;
    box->mesh.primitive = RenderItem::PRIMITIVE_TRIANGLES;
    box->material.surface = RenderItem::SURFACE_OPAQUE;
    box->material.doubleSided = false;
    box->material.mirrored = true;
    box->material.lit = false;
    box->setVertexAttributes(RenderItem::V);
    box->disableTextures(1.0f, 1.0f, 1.0f, 1.0f);
    lampBoxItem = box;
    return box;
}

void RhiRenderer::prepareLampTiles(const std::vector<quint64> &keys, const std::vector<LightGrid::Light> &lamps) {
    // The lamps with tiles (as many as their sets have: TSRE_LAMP_TILES).
    // A car in detail (CarBox::detail: the driven cab, the cab ridden) is
    // drawn with its own shape, the others as boxes. TSRE_LAMP_TILE_TEST=1:
    // every lamp tiled, no cars drawn (the tiles must look as the maps);
    // TSRE_LAMP_TILE_REAL=n: the nearest n tiled lamps draw every car in
    // detail (for comparisons).
    auto setting = [](const char *name, int fallback) {
        return qEnvironmentVariableIsSet(name) ? qEnvironmentVariableIntValue(name) : fallback;
    };
    static const bool test = setting("TSRE_LAMP_TILE_TEST", 0) != 0;
    static const int realLamps = std::max(0, setting("TSRE_LAMP_TILE_REAL", 0));
    int capacity[LampShadowSets];
    for (int set = 0; set < LampShadowSets; ++set)
        capacity[set] = lampShadowSets[set].array != nullptr ? int(lampShadowSets[set].tileTargets.size()) : 0;
    const std::vector<CarBox> &boxes = carBoxes();
    // No cars and no people (task 54): no tiles (those held go back when
    // they come; until then their lamps read their maps, the tiles no longer
    // drawn).
    if (boxes.empty() && movingCasters.empty() && !test)
        return;
    // The cars by 64 m squares (their boxes around them all), the people's
    // casters alike.
    constexpr float Square = 64.0f;
    auto squareKey = [](int x, int z) { return (quint64(quint32(x)) << 32) | quint32(z); };
    QHash<quint64, std::vector<int>> squares, peopleSquares;
    auto addSquares = [&](QHash<quint64, std::vector<int>> &grid, const float *s, int i) {
        for (int x = int(std::floor((s[0] - s[3]) / Square)); x <= int(std::floor((s[0] + s[3]) / Square)); ++x)
            for (int z = int(std::floor((s[2] - s[3]) / Square)); z <= int(std::floor((s[2] + s[3]) / Square)); ++z)
                grid[squareKey(x, z)].push_back(i);
    };
    for (int i = 0; i < int(boxes.size()); i += 1 + boxes[size_t(i)].inner)
        addSquares(squares, boxes[size_t(i)].sphere, i);
    for (int i = 0; i < int(movingCasters.size()); ++i)
        addSquares(peopleSquares, movingCasters[size_t(i)]->sphere, i);
    // The lamps reaching a car their map does not hold or people, the
    // nearest first.
    struct Tiled {
        size_t lamp;
        LampShadow *entry;
        int set;
        std::vector<int> cars;
        std::vector<const DrawInstance *> people;
        int rank = 0;
    };
    std::vector<Tiled> tiled;
    int used[LampShadowSets] = {0, 0};
    std::vector<int> seen(boxes.size(), -1);
    std::vector<int> seenPeople(movingCasters.size(), -1);
    for (size_t k = 0; k < keys.size(); ++k) {
        auto found = lampShadows.find(keys[k]);
        if (found == lampShadows.end())
            continue;
        LampShadow &entry = *found;
        const int set = entry.drawn[0] && entry.layer[0] >= 0 ? 0 : entry.drawn[1] && entry.layer[1] >= 0 ? 1 : -1;
        if (set < 0 || used[set] >= capacity[set] || entry.moving || entry.car)
            continue;
        const float *p = lamps[k].position;
        const float range = lamps[k].range;
        float view[16];
        lampShadowMatrix(lamps[k], view);
        const Frustum frustum = frustumOf(view);
        Tiled lamp{k, &entry, set, {}};
        for (int x = int(std::floor((p[0] - range) / Square)); x <= int(std::floor((p[0] + range) / Square)); ++x) {
            for (int z = int(std::floor((p[2] - range) / Square)); z <= int(std::floor((p[2] + range) / Square)); ++z) {
                const auto square = squares.constFind(squareKey(x, z));
                if (square == squares.cend())
                    continue;
                for (const int i : *square) {
                    if (seen[size_t(i)] == int(k))
                        continue;
                    seen[size_t(i)] = int(k);
                    const CarBox &car = boxes[size_t(i)];
                    float d = 0.0f;
                    for (int c = 0; c < 3; ++c)
                        d += (car.sphere[c] - p[c]) * (car.sphere[c] - p[c]);
                    const float reach = range + car.sphere[3];
                    if (d > reach * reach || (frustum.enabled && !intersects(frustum, car.sphere, car.sphere[3])))
                        continue;
                    // Standing and in the map (drawn since it stopped): the
                    // map shadows it. Gone from standing, its boxes again at
                    // once (the map holds it where it stood until drawn).
                    const std::vector<const void *> &held = entry.cars[set];
                    if (car.standing && std::find(held.begin(), held.end(), car.car) != held.end())
                        continue;
                    lamp.cars.push_back(i);
                }
            }
        }
        // The people in its reach and view (each caster of a person: its
        // parts have their own spheres).
        for (int x = int(std::floor((p[0] - range) / Square)); x <= int(std::floor((p[0] + range) / Square)); ++x) {
            for (int z = int(std::floor((p[2] - range) / Square)); z <= int(std::floor((p[2] + range) / Square)); ++z) {
                const auto square = peopleSquares.constFind(squareKey(x, z));
                if (square == peopleSquares.cend())
                    continue;
                for (const int i : *square) {
                    if (seenPeople[size_t(i)] == int(k))
                        continue;
                    seenPeople[size_t(i)] = int(k);
                    const DrawInstance *person = movingCasters[size_t(i)];
                    float d = 0.0f;
                    for (int c = 0; c < 3; ++c)
                        d += (person->sphere[c] - p[c]) * (person->sphere[c] - p[c]);
                    const float reach = range + person->sphere[3];
                    if (d > reach * reach
                            || (frustum.enabled && !intersects(frustum, person->sphere, person->sphere[3])))
                        continue;
                    lamp.people.push_back(person);
                }
            }
        }
        if (lamp.cars.empty() && lamp.people.empty() && !test)
            continue;
        tiled.push_back(std::move(lamp));
        ++used[set];
    }
    // Tiles: a lamp keeps its own while tiled in the same set; the others'
    // go back.
    QSet<const LampShadow *> keep;
    for (const Tiled &lamp : tiled)
        if (lamp.entry->tileSet == lamp.set && lamp.entry->tile >= 0)
            keep.insert(lamp.entry);
    for (int set = 0; set < LampShadowSets; ++set) {
        for (quint64 &owner : lampShadowSets[set].tileOwners) {
            if (owner == 0)
                continue;
            auto entry = lampShadows.find(owner);
            if (entry == lampShadows.end() || !keep.contains(&*entry)) {
                if (entry != lampShadows.end())
                    entry->tileSet = entry->tile = -1;
                owner = 0;
            }
        }
    }
    // Drawn this frame: the nearest 16, a lamp just tiled, and every other
    // frame the rest by turns (a car farther off moves less on its map).
    std::vector<const Tiled *> due[LampShadowSets];
    for (size_t n = 0; n < tiled.size(); ++n) {
        Tiled &lamp = tiled[n];
        lamp.rank = int(n);
        std::vector<quint64> &owners = lampShadowSets[lamp.set].tileOwners;
        bool fresh = false;
        if (lamp.entry->tile < 0) {
            const auto free = std::find(owners.begin(), owners.end(), quint64(0));
            if (free == owners.end())
                continue;
            *free = keys[lamp.lamp];
            lamp.entry->tileSet = lamp.set;
            lamp.entry->tile = int(free - owners.begin());
            fresh = true;
        }
        // Beyond the nearest 16, every other frame: by its tile's turn (half
        // of them a frame), but at once when not drawn last frame.
        if (!fresh && n >= 16 && ((lamp.entry->tile + lampShadowFrame) & 1) != 0
            && lamp.entry->tileFrame + 1 >= lampShadowFrame)
            continue;
        due[lamp.set].push_back(&lamp);
    }
    const Program program = baseProgram;
    RhiProgram *programVariant = currentVariant;
    float *shadowMatrix = gluu->pShadowMatrix;
    float matrix[16];
    RenderItem *box = lampBox();
    int boxCount = 0, realCount = 0, peopleCount = 0;
    bool anyDetail = realLamps > 0;
    for (const CarBox &car : boxes)
        anyDetail = anyDetail || car.detail;
    if (anyDetail)
        gatherCarCasters(carCasters);
    QElapsedTimer clock;
    clock.start();
    for (int set = 0; set < LampShadowSets; ++set) {
        if (due[set].empty())
            continue;
        LampShadowSet &maps = lampShadowSets[set];
        // Their maps into their tiles, before the passes (the batch goes
        // first): each map into the staging layer, then that into its tile
        // (QRhi copies between two textures; a barrier between each). The
        // batch of each set taken anew: the set before's pass took its own
        // (a batch kept from before went back to QRhi's pool, its copies
        // made later, over the boxes).
        QRhiResourceUpdateBatch *batch = RhiTextures::updates();
        if (batch == nullptr)
            return;
        for (const Tiled *lamp : due[set]) {
            QRhiTextureCopyDescription in;
            in.setSourceLayer(lamp->entry->layer[set]);
            in.setPixelSize(QSize(maps.size, maps.size));
            batch->copyTexture(maps.staging, maps.array, in);
            QRhiTextureCopyDescription out;
            out.setDestinationLayer(maps.tileBase + lamp->entry->tile);
            out.setPixelSize(QSize(maps.size, maps.size));
            batch->copyTexture(maps.array, maps.staging, out);
            lamp->entry->tileFrame = lampShadowFrame;
        }
        if (box == nullptr || test)
            continue;
        // The cars over them: a pass a tile, from its lamp.
        const bool blend = setBlending(false);
        const bool cw = frontCw;
        frontCw = false;
        baseProgram = PROGRAM_SHADOW;
        lampShadowDrawing = true;
        lampTileDrawing = true;
        currentVariant = variant(lampShadowProgram);
        std::vector<const float *> matrices;
        for (const Tiled *lamp : due[set]) {
            beginFrameIfNeeded();
            flushTarget();
            currentTarget = TargetLampTile;
            TargetState &state = targets[TargetLampTile];
            state.attachments = &maps.tileTargets[size_t(lamp->entry->tile)];
            state.clearColor = state.clearDepth = false;
            setViewport(0, 0, maps.size, maps.size);
            lampShadowMatrix(lamps[lamp->lamp], matrix);
            gluu->pShadowMatrix = matrix;
            applyFrameUniforms();
            // Its cars in detail with their own shapes, the others as boxes.
            std::vector<const void *> owners;
            matrices.clear();
            for (const int i : lamp->cars) {
                if (boxes[size_t(i)].detail || lamp->rank < realLamps) {
                    owners.push_back(boxes[size_t(i)].car);
                    continue;
                }
                for (int j = i + 1; j <= i + boxes[size_t(i)].inner && j < int(boxes.size()); ++j)
                    matrices.push_back(boxes[size_t(j)].toWorld);
            }
            if (!owners.empty()) {
                planCarCasters(carCasters, owners, lamps[lamp->lamp].position, lamps[lamp->lamp].range, matrix);
                recordCasters(RenderStats::FrameStats::PassSlots - 1);
                realCount += int(shadowCasters.size());
            }
            if (!matrices.empty())
                recordDraw(box, matrices.data(), int(matrices.size()), 0, RenderStats::FrameStats::PassSlots - 1, 0);
            boxCount += int(matrices.size());
            // Its people with their own shapes (task 54).
            if (!lamp->people.empty()) {
                planGivenCasters(lamp->people);
                recordCasters(RenderStats::FrameStats::PassSlots - 1);
                peopleCount += int(lamp->people.size());
            }
        }
        flushTarget();
        lampTileDrawing = false;
        lampShadowDrawing = false;
        frontCw = cw;
        gluu->pShadowMatrix = shadowMatrix;
        applyFrameUniforms();
        baseProgram = program;
        currentVariant = programVariant;
        setBlending(blend);
    }
    // TSRE_LAMP_SHADOW_LOG: the tiles' counts, once a second.
    static const bool lampLog = qEnvironmentVariableIsSet("TSRE_LAMP_SHADOW_LOG");
    static QElapsedTimer logged;
    if ((traceDraws || lampLog) && !tiled.empty() && (!logged.isValid() || logged.elapsed() > 1000)) {
        logged.start();
        qInfo() << "rhi-trace lamp tiles:" << used[0] << "fine," << used[1] << "coarse;" << due[0].size() + due[1].size()
                << "drawn," << boxCount << "boxes," << realCount << "car parts," << peopleCount << "people's parts, in"
                << clock.nsecsElapsed() / 1e6 << "ms;" << boxes.size() << "car boxes," << movingCasters.size()
                << "people's parts in all";
    }
}

// The world point lamps' cube tiles (task 57): a lamp whose cube reaches a
// moving car or a person its cube does not hold takes a tile, the nearest
// lamps first (as many as the set has), and the light reads the tile drawn
// this frame instead of its cube. The cube's faces copied in, the movers
// drawn over the faces whose view holds them (cars as boxes, a car in
// detail with its shapes, people with theirs), each frame. A tile is kept
// while its lamp reaches movers: a face copied again only when it held
// movers last frame or holds them now, all six when the tile is new or its
// cube was drawn since (a station lamp: the face down and the one toward
// the track, not six). TSRE_LAMP_CUBE_TILES=0: none (movers unshadowed).
void RhiRenderer::prepareCubeTiles(const std::vector<std::pair<LightGrid::Light, quint64>> &cubes, int set) {
    LampShadowSet &maps = lampShadowSets[set];
    const int capacity = maps.array != nullptr ? int(maps.cubeTileOwners.size()) : 0;
    if (capacity == 0)
        return;
    const std::vector<CarBox> &boxes = carBoxes();
    struct Tiled {
        LampShadow *entry = nullptr;
        quint64 key = 0;
        const LightGrid::Light *lamp = nullptr;
        float faces[CubeFaces][16];
        std::vector<int> cars[CubeFaces];
        std::vector<const DrawInstance *> people[CubeFaces];
        int mask = 0;
    };
    std::vector<Tiled> tiled;
    if (!boxes.empty() || !movingCasters.empty()) {
        for (const auto &[light, key] : cubes) {
            if (int(tiled.size()) >= capacity)
                break;
            const auto found = lampShadows.find(key);
            if (found == lampShadows.end())
                continue;
            LampShadow &entry = *found;
            if (!entry.cube || entry.car || !entry.cubeDrawn || entry.cubeSet != set || entry.cubeSlot < 0
                    || entry.cubeSlot >= int(maps.cubeOwners.size()) || maps.cubeOwners[size_t(entry.cubeSlot)] != key)
                continue;
            Tiled lamp;
            lamp.entry = &entry;
            lamp.key = key;
            lamp.lamp = &light;
            float frame[16];
            cubeFrame(worldAxes(), light.position, ownLampNear(light), entry.range, frame);
            Frustum frustums[CubeFaces];
            for (int face = 0; face < CubeFaces; ++face) {
                cubeFaceMatrix(frame, face, lamp.faces[face]);
                frustums[face] = frustumOf(lamp.faces[face]);
            }
            const float *p = light.position;
            // The faces seeing a sphere in reach (0 beyond it).
            auto facesOf = [&](const float *sphere) {
                float d = 0.0f;
                for (int c = 0; c < 3; ++c)
                    d += (sphere[c] - p[c]) * (sphere[c] - p[c]);
                const float reach = entry.range + sphere[3];
                if (d > reach * reach)
                    return 0;
                int mask = 0;
                for (int face = 0; face < CubeFaces; ++face)
                    if (!frustums[face].enabled || intersects(frustums[face], sphere, sphere[3]))
                        mask |= 1 << face;
                return mask;
            };
            for (int i = 0; i < int(boxes.size()); i += 1 + boxes[size_t(i)].inner) {
                const CarBox &car = boxes[size_t(i)];
                // Standing and in its cube (drawn since it stopped): the cube
                // shadows it.
                if (car.standing && std::find(entry.cubeCars.begin(), entry.cubeCars.end(), car.car)
                                            != entry.cubeCars.end())
                    continue;
                const int mask = facesOf(car.sphere);
                for (int face = 0; face < CubeFaces; ++face)
                    if (mask & (1 << face))
                        lamp.cars[face].push_back(i);
                lamp.mask |= mask;
            }
            for (const DrawInstance *person : movingCasters) {
                const int mask = facesOf(person->sphere);
                for (int face = 0; face < CubeFaces; ++face)
                    if (mask & (1 << face))
                        lamp.people[face].push_back(person);
                lamp.mask |= mask;
            }
            if (lamp.mask != 0)
                tiled.push_back(std::move(lamp));
        }
    }
    // A lamp keeps its tile while tiled; the others' go back.
    QSet<const LampShadow *> keep;
    for (const Tiled &lamp : tiled)
        if (lamp.entry->cubeTile >= 0 && lamp.entry->cubeTile < capacity
                && maps.cubeTileOwners[size_t(lamp.entry->cubeTile)] == lamp.key)
            keep.insert(lamp.entry);
    for (int t = 0; t < capacity; ++t) {
        quint64 &owner = maps.cubeTileOwners[size_t(t)];
        if (owner == 0)
            continue;
        const auto entry = lampShadows.find(owner);
        if (entry == lampShadows.end() || !keep.contains(&*entry)) {
            if (entry != lampShadows.end() && entry->cubeTile == t)
                entry->cubeTile = -1;
            owner = 0;
        }
    }
    if (tiled.empty())
        return;
    // The faces to copy: those holding movers last frame or now; all six
    // for a new tile or a cube drawn since.
    std::vector<int> copies(tiled.size(), 0);
    int facesCopied = 0;
    for (size_t n = 0; n < tiled.size(); ++n) {
        LampShadow &entry = *tiled[n].entry;
        bool fresh = false;
        if (!keep.contains(&entry)) {
            const auto free = std::find(maps.cubeTileOwners.begin(), maps.cubeTileOwners.end(), quint64(0));
            if (free == maps.cubeTileOwners.end())
                continue;
            *free = tiled[n].key;
            entry.cubeTile = int(free - maps.cubeTileOwners.begin());
            fresh = true;
        }
        copies[n] = fresh || entry.cubeTileVersion != entry.cubeVersion ? (1 << CubeFaces) - 1
                                                                         : tiled[n].mask | entry.cubeTileFaces;
    }
    QElapsedTimer clock;
    clock.start();
    QRhiResourceUpdateBatch *batch = RhiTextures::updates();
    if (batch == nullptr)
        return;
    for (size_t n = 0; n < tiled.size(); ++n) {
        const LampShadow &entry = *tiled[n].entry;
        if (entry.cubeTile < 0)
            continue;
        for (int face = 0; face < CubeFaces; ++face) {
            if (!(copies[n] & (1 << face)))
                continue;
            QRhiTextureCopyDescription in;
            in.setSourceLayer(maps.cubeBase + CubeFaces * entry.cubeSlot + face);
            in.setPixelSize(QSize(maps.size, maps.size));
            batch->copyTexture(maps.staging, maps.array, in);
            QRhiTextureCopyDescription out;
            out.setDestinationLayer(maps.cubeTileBase + CubeFaces * entry.cubeTile + face);
            out.setPixelSize(QSize(maps.size, maps.size));
            batch->copyTexture(maps.array, maps.staging, out);
            ++facesCopied;
        }
    }
    // The movers over them: a pass a face seeing them, from its lamp (as the
    // tiles: the colour's maximum, no depth; a box's far side).
    RenderItem *box = lampBox();
    bool anyDetail = false;
    for (const Tiled &lamp : tiled)
        for (int face = 0; face < CubeFaces && !anyDetail; ++face)
            for (const int i : lamp.cars[face])
                anyDetail = anyDetail || boxes[size_t(i)].detail;
    if (anyDetail)
        gatherCarCasters(carCasters);
    const Program program = baseProgram;
    RhiProgram *programVariant = currentVariant;
    float *shadowMatrix = gluu->pShadowMatrix;
    const bool blend = setBlending(false);
    const bool cw = frontCw;
    frontCw = false;
    baseProgram = PROGRAM_SHADOW;
    lampShadowDrawing = true;
    lampTileDrawing = true;
    currentVariant = variant(lampShadowProgram);
    int facesDrawn = 0, boxCount = 0, realCount = 0, peopleCount = 0;
    std::vector<const float *> matrices;
    std::vector<const void *> owners;
    for (Tiled &lamp : tiled) {
        LampShadow &entry = *lamp.entry;
        if (entry.cubeTile < 0)
            continue;
        for (int face = 0; face < CubeFaces; ++face) {
            if (!(lamp.mask & (1 << face)))
                continue;
            beginFrameIfNeeded();
            flushTarget();
            currentTarget = TargetLampTile;
            TargetState &state = targets[TargetLampTile];
            state.attachments = &maps.cubeTileTargets[size_t(CubeFaces * entry.cubeTile + face)];
            state.clearColor = state.clearDepth = false;
            setViewport(0, 0, maps.size, maps.size);
            gluu->pShadowMatrix = lamp.faces[face];
            applyFrameUniforms();
            owners.clear();
            matrices.clear();
            for (const int i : lamp.cars[face]) {
                if (boxes[size_t(i)].detail) {
                    owners.push_back(boxes[size_t(i)].car);
                    continue;
                }
                for (int j = i + 1; j <= i + boxes[size_t(i)].inner && j < int(boxes.size()); ++j)
                    matrices.push_back(boxes[size_t(j)].toWorld);
            }
            if (!owners.empty()) {
                planCarCasters(carCasters, owners, lamp.lamp->position, entry.range, lamp.faces[face]);
                recordCasters(RenderStats::FrameStats::PassSlots - 1);
                realCount += int(shadowCasters.size());
            }
            if (box != nullptr && !matrices.empty())
                recordDraw(box, matrices.data(), int(matrices.size()), 0, RenderStats::FrameStats::PassSlots - 1, 0);
            boxCount += int(matrices.size());
            if (!lamp.people[face].empty()) {
                planGivenCasters(lamp.people[face]);
                recordCasters(RenderStats::FrameStats::PassSlots - 1);
                peopleCount += int(lamp.people[face].size());
            }
            ++facesDrawn;
        }
        entry.cubeTileFaces = lamp.mask;
        entry.cubeTileFrame = lampShadowFrame;
        entry.cubeTileVersion = entry.cubeVersion;
    }
    flushTarget();
    lampTileDrawing = false;
    lampShadowDrawing = false;
    frontCw = cw;
    gluu->pShadowMatrix = shadowMatrix;
    applyFrameUniforms();
    baseProgram = program;
    currentVariant = programVariant;
    setBlending(blend);
    // TSRE_LAMP_SHADOW_LOG: the cube tiles' counts, once a second.
    static const bool lampLog = qEnvironmentVariableIsSet("TSRE_LAMP_SHADOW_LOG");
    static QElapsedTimer logged;
    if ((traceDraws || lampLog) && (!logged.isValid() || logged.elapsed() > 1000)) {
        logged.start();
        qInfo() << "rhi-trace lamp cube tiles:" << tiled.size() << "of" << capacity << "tiled," << facesCopied
                << "faces copied," << facesDrawn << "drawn," << boxCount << "boxes," << realCount << "car parts,"
                << peopleCount << "people's parts, in" << clock.nsecsElapsed() / 1e6 << "ms";
    }
}

// A lamp's map: cleared to the far plane (1 - depth 0), its static casters
// drawn from it (a car's own lamp's: that car's parts).
void RhiRenderer::drawLampShadow(int set, int layer, const LightGrid::Light &light, bool cars, const void *own,
                                 const float *given) {
    LampShadowSet &maps = lampShadowSets[set];
    beginFrameIfNeeded();
    flushTarget();
    currentTarget = TargetLampShadow;
    TargetState &state = targets[TargetLampShadow];
    state.attachments = &maps.targets[size_t(layer)];
    state.color = QColor::fromRgbF(0.0f, 0.0f, 0.0f, 0.0f);
    state.clearColor = state.clearDepth = true;
    setViewport(0, 0, maps.size, maps.size);
    const Program program = baseProgram;
    RhiProgram *programVariant = currentVariant;
    const bool blend = setBlending(false);
    float *shadowMatrix = gluu->pShadowMatrix;
    float matrix[16];
    if (given != nullptr)
        std::copy(given, given + 16, matrix);
    else
        lampShadowMatrix(light, matrix, own != nullptr ? ownLampNear(light) : LampShadowNear);
    baseProgram = PROGRAM_SHADOW;
    lampShadowDrawing = true;
    currentVariant = variant(lampShadowProgram);
    gluu->pShadowMatrix = matrix;
    applyFrameUniforms();
    // A moving lamp's map, drawn each frame, takes the people in its reach
    // too (task 54); a cached one cannot (the tiles draw them over it).
    if (own != nullptr)
        planOwnCasters(own, light.position, light.range, matrix);
    else
        planLampCasters(light.position, light.range, matrix, cars && !movingCasters.empty() ? &movingCasters : nullptr);
    recordCasters(RenderStats::FrameStats::PassSlots - 1);
    // A moving lamp's: the moving cars in its reach and view as boxes,
    // against the depth (their far faces, as in the tiles), but its own car
    // (its boxes around the lamp); standing ones are in with their shapes.
    RenderItem *box = cars ? lampBox() : nullptr;
    if (box != nullptr) {
        const Frustum frustum = frustumOf(matrix);
        const std::vector<CarBox> &boxes = carBoxes();
        std::vector<const float *> matrices;
        for (int i = 0; i < int(boxes.size()); i += 1 + boxes[size_t(i)].inner) {
            const CarBox &car = boxes[size_t(i)];
            if (car.car == light.owner || car.standing)
                continue;
            float d = 0.0f;
            for (int c = 0; c < 3; ++c)
                d += (car.sphere[c] - light.position[c]) * (car.sphere[c] - light.position[c]);
            const float reach = light.range + car.sphere[3];
            if (d > reach * reach || (frustum.enabled && !intersects(frustum, car.sphere, car.sphere[3])))
                continue;
            for (int j = i + 1; j <= i + car.inner && j < int(boxes.size()); ++j)
                matrices.push_back(boxes[size_t(j)].toWorld);
        }
        if (!matrices.empty())
            recordDraw(box, matrices.data(), int(matrices.size()), 0, RenderStats::FrameStats::PassSlots - 1, 0);
    }
    flushTarget();
    lampShadowDrawing = false;
    gluu->pShadowMatrix = shadowMatrix;
    applyFrameUniforms();
    baseProgram = program;
    currentVariant = programVariant;
    setBlending(blend);
}

// The lamps near the camera keep a map: steady spot lights (not glowing
// surfaces or signals; a moving train's lamps below), the nearest first, as many as the
// quality takes (core.rendering.lampShadows): low, 128 lamps in maps of 256
// texels (one set: each drawn once); medium, the nearest 16 of them in fine
// maps of 512 and the others in coarse maps of 256; high, 1024 and 512.
// TSRE_LAMP_SHADOWS (lamps), TSRE_LAMP_SHADOWS_NEAR (fine ones),
// TSRE_LAMP_SHADOW_SIZE and TSRE_LAMP_SHADOW_COARSE_SIZE (texels) override
// it, for tests; TSRE_LAMP_SHADOW_BITS 16 (R16F) or 32 (R32F). Chosen from the lights the scene took last frame
// (no gather of their own; a frame late is no matter); a moving train's
// lamps from this frame's (their maps drawn each frame). A lamp without a
// layer in its set takes a free one, else the one of the lamp that wanted
// it longest ago. A map is drawn when its lamp has none yet or the static
// casters changed (the shadow signature), TSRE_LAMP_SHADOWS_PER_FRAME (2)
// a frame, the nearest first. By day with the lamps dimmed (Lamps by day:
// Dimmed, no sky enclosure) their shadows cannot be seen: none chosen nor
// drawn, the maps kept for the evening.
void RhiRenderer::prepareLampShadows(int quality, int moving) {
    auto setting = [](const char *name, int fallback) {
        return qEnvironmentVariableIsSet(name) ? qEnvironmentVariableIntValue(name) : fallback;
    };
    struct Preset {
        int budget, fine, fineSize, coarseSize;
    };
    static constexpr Preset Presets[4] = {{0, 0, 512, 256}, {128, 0, 512, 256}, {128, 16, 512, 256}, {128, 16, 1024, 512}};
    // Moving lamps (trains' head lamps, task 46 A) with maps drawn each frame:
    // the nearest groups (a loco end's lamps share one) as
    // core.rendering.movingLampShadows has them (off, low 2: a train passing
    // on the next track, medium 3, high 6); TSRE_LAMP_SHADOWS_MOVING
    // overrides.
    static constexpr int MovingPresets[4] = {0, 2, 3, 6};
    quality = std::clamp(quality, 0, 3);
    const Preset &preset = Presets[quality];
    static const int envBudget = setting("TSRE_LAMP_SHADOWS", -1);
    static const int envFine = setting("TSRE_LAMP_SHADOWS_NEAR", -1);
    static const int envFineSize = setting("TSRE_LAMP_SHADOW_SIZE", 0);
    static const int envCoarseSize = setting("TSRE_LAMP_SHADOW_COARSE_SIZE", 0);
    const int budget = envBudget >= 0 ? envBudget : preset.budget;
    const int fineBudget = envFine >= 0 ? envFine : preset.fine;
    const int fineSize = std::max(64, envFineSize > 0 ? envFineSize : preset.fineSize);
    const int coarseSize = std::max(64, envCoarseSize > 0 ? envCoarseSize : preset.coarseSize);
    static const int bits = setting("TSRE_LAMP_SHADOW_BITS", 16);
    static const int perFrame = setting("TSRE_LAMP_SHADOWS_PER_FRAME", 2);
    static const int envMoving = setting("TSRE_LAMP_SHADOWS_MOVING", -1);
    // Another quality: the maps go (off frees their memory), made again.
    if (quality != lampShadowQuality) {
        releaseLampShadows();
        lampShadowQuality = quality;
    }
    if (budget <= 0 || !Game::localLightsEnabled || frameLights.empty() || rhi == nullptr)
        return;
    const bool enclosureLights = enclosure.enabled && enclosureDrawn && enclosureMap.valid();
    if (!exposureActive() && !enclosureLights && gluu->localLightAdaptation < 0.1f)
        return;
    beginFrameIfNeeded();
    const int counts[LampShadowSets] = {std::min(budget, fineBudget), std::max(0, budget - fineBudget)};
    // The moving lamps' layers: the fine set's, else the coarse one's, past
    // the others' (theirs stay).
    const int movingBudget = std::max(0, envMoving >= 0 ? envMoving : MovingPresets[std::clamp(moving, 0, 3)]);
    const int movingSet = counts[0] > 0 ? 0 : 1;
    // The cars' own lamps (task 46 C): the nearest CarLampsMost in the same
    // set, their maps kept (TSRE_LAMP_SHADOWS_CAR overrides).
    constexpr int CarLampsMost = 8;
    static const int carBudget = std::max(0, setting("TSRE_LAMP_SHADOWS_CAR", CarLampsMost));
    // Their point lamps' cubes (task 46 C): the nearest CarCubesMost, six
    // layers each in the coarse set (the fine one without it), one cube
    // drawn a frame (TSRE_LAMP_SHADOWS_CUBES overrides).
    constexpr int CarCubesMost = 4;
    static const int cubeBudget = std::max(0, setting("TSRE_LAMP_SHADOWS_CUBES", CarCubesMost));
    // Point lamps on world objects with Shadows ( Scene ) (or Own: on a
    // world object as Scene; task 57): a cube each in the world's frame,
    // the nearest by the quality (Low 8, Medium and High 24, a stopgap
    // until coarser cubes for more lamps: the user, 2026-12-12, "12 is
    // definitely not enough"; TSRE_LAMP_SHADOWS_WORLD_CUBES overrides), in
    // the cubes' set after the cars' own, their faces drawn
    // TSRE_LAMP_CUBE_FACES_PER_FRAME (2) a frame at most.
    static constexpr int WorldCubePresets[4] = {0, 8, 24, 24};
    static const int envWorldCubes = setting("TSRE_LAMP_SHADOWS_WORLD_CUBES", -1);
    const int worldCubeBudget = std::max(0, envWorldCubes >= 0 ? envWorldCubes : WorldCubePresets[quality]);
    static const int cubeFacesPerFrame = std::max(1, setting("TSRE_LAMP_CUBE_FACES_PER_FRAME", 2));
    // Their tiles over moving trains and people (task 57): the nearest
    // lamps reaching them, Low 4, Medium and High 8 (TSRE_LAMP_CUBE_TILES
    // overrides), six layers each.
    static constexpr int CubeTilePresets[4] = {0, 4, 8, 8};
    static const int envCubeTiles = setting("TSRE_LAMP_CUBE_TILES", -1);
    const int cubeTileBudget = worldCubeBudget <= 0 ? 0
            : std::clamp(envCubeTiles >= 0 ? envCubeTiles : CubeTilePresets[quality], 0, worldCubeBudget);
    const int sizes[LampShadowSets] = {fineSize, coarseSize};
    const QRhiTexture::Format format = bits == 32 ? QRhiTexture::R32F : QRhiTexture::R16F;
    // Spare layers for lamps changing sets: one coming keeps its old map
    // until its new one is drawn, so a set full of wanted lamps would have
    // no layer for it.
    constexpr int SpareLayers = 2;
    // Tiles for the lamps over moving trains (task 46 A; TSRE_LAMP_TILES,
    // 64 at most): the nearest 16 in the fine set, the others coarse.
    static const int tileTotal = std::clamp(setting("TSRE_LAMP_TILES", LampTilesMost), 0, LampTilesMost);
    const int fineTiles = std::min({counts[0], 16, tileTotal});
    const int tiles[LampShadowSets] = {fineTiles, std::min(counts[1], tileTotal - fineTiles)};
    const int cubeSet = counts[1] > 0 ? 1 : 0;
    for (int set = 0; set < LampShadowSets; ++set) {
        const LampShadowSet &maps = lampShadowSets[set];
        const int layers = counts[set] + SpareLayers + (set == movingSet ? movingBudget + carBudget : 0);
        const int cubes = set == cubeSet ? cubeBudget + worldCubeBudget : 0;
        const int cubeTiles = set == cubeSet ? cubeTileBudget : 0;
        if (counts[set] > 0 && (maps.array == nullptr || maps.size != sizes[set]
                                || int(maps.targets.size()) != layers + CubeFaces * cubes
                                || int(maps.cubeOwners.size()) != cubes
                                || int(maps.tileTargets.size()) != tiles[set] || maps.format != format
                                || int(maps.cubeTileOwners.size()) != cubeTiles)
                && !createLampShadowSet(set, layers, tiles[set], sizes[set], format, cubes, cubeTiles))
            return;
    }
    ++lampShadowFrame;
    lampShadowsSerial = frameSerial;
    // People (task 54): drawn by the lamps reaching them each frame;
    // TSRE_LAMP_PEOPLE=0: none, as before.
    static const bool lampPeople = qEnvironmentVariable("TSRE_LAMP_PEOPLE") != "0";
    if (lampPeople)
        gatherMovingCasters(movingCasters);
    else
        movingCasters.clear();
    // The lamps, moved from last frame's tile into this one's.
    const float shift[2] = {float(lightsTile[0] - viewTile[0]) * 2048.0f, float(lightsTile[1] - viewTile[1]) * 2048.0f};
    std::vector<LightGrid::Light> lamps;
    // The point lamps on world objects (and static consists) asking for a
    // shadow (task 57): cubes in the world's frame (below). Fills
    // (ambient) cast none.
    std::vector<LightGrid::Light> points;
    const QHash<const void *, int> carIndex = carBoxIndex();
    for (const LightGrid::Light &light : frameLights) {
        if (light.signal || light.emissive || light.moving || light.range <= 1.0f
                || light.shadows == RenderItem::Light::SHADOWS_NONE || (!light.spot && light.ambient))
            continue;
        if (!light.spot && worldCubeBudget <= 0)
            continue;
        LightGrid::Light lamp = light;
        lamp.position[0] += shift[0];
        lamp.position[2] += shift[1];
        // A standing car's own lamp: its map or cube in the car's frame
        // (below).
        if (carLamp(lamp, carIndex) >= 0)
            continue;
        // A point on a car with boxes is its car's own (above) or, with car
        // lamp shadows off, none: never a world cube (its car's walls in it
        // while standing, then through them once moving). A static
        // consist's (no boxes) keeps a world cube.
        if (!lamp.spot && lamp.owner != nullptr && carIndex.contains(lamp.owner))
            continue;
        // Its map's reach: its casters, what makes it stale, what it waits
        // for.
        lamp.range = std::min(lamp.range, LampShadowFar);
        (lamp.spot ? lamps : points).push_back(lamp);
    }
    auto distance2 = [&](const LightGrid::Light &light) {
        float d = 0.0f;
        for (int k = 0; k < 3; ++k)
            d += (light.position[k] - viewPosition[k]) * (light.position[k] - viewPosition[k]);
        return d;
    };
    // A lamp with a map ranks nearer than it is (a fine map 0.8 of its
    // distance squared, about 11 % nearer; a coarse one 0.9): one about as
    // far as another keeps its place instead of trading it back and forth as
    // the camera moves, each trade a map drawn again and the lamp losing it
    // unshadowed meanwhile (the budget's edge) or drawn twice (the fine
    // set's).
    struct Candidate {
        size_t lamp;
        quint64 key;
        float rank;
    };
    std::vector<Candidate> candidates;
    candidates.reserve(lamps.size());
    for (size_t k = 0; k < lamps.size(); ++k) {
        const quint64 key = lampShadowKey(lamps[k], viewTile);
        float rank = distance2(lamps[k]);
        const auto entry = lampShadows.constFind(key);
        if (entry != lampShadows.cend())
            rank *= entry->drawn[0] && entry->layer[0] >= 0 ? 0.8f : entry->drawn[1] && entry->layer[1] >= 0 ? 0.9f : 1.0f;
        candidates.push_back({k, key, rank});
    }
    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate &a, const Candidate &b) { return a.rank < b.rank; });
    if (int(candidates.size()) > budget)
        candidates.resize(size_t(budget));
    std::vector<LightGrid::Light> chosen;
    std::vector<quint64> keys;
    std::vector<int> wantedSet;
    for (size_t k = 0; k < candidates.size(); ++k) {
        chosen.push_back(lamps[candidates[k].lamp]);
        keys.push_back(candidates[k].key);
        wantedSet.push_back(int(k) < counts[0] ? 0 : 1);
    }
    // The moving lamps (task 46 A): this frame's, from the queue (last
    // frame's would put a map behind its lamp, a metre at 100 km/h), in
    // groups (a loco end's lamps share a map; assignLampShadows groups them
    // alike), the nearest movingBudget groups reaching 10 m or more (not
    // tail lamps), after the others (drawn each frame).
    const size_t firstMoving = keys.size();
    bool carMoving = false;
    for (const CarBox &car : carBoxes())
        carMoving = carMoving || !car.standing;
    // This frame's lights on cars: the moving lamps' and the cars' own, with
    // each one's car box if it is its car's own lamp.
    std::vector<LightGrid::Light> onCars;
    std::vector<int> onCarsBox;
    if (!carBoxes().empty() && ((movingBudget > 0 && carMoving) || carBudget > 0 || cubeBudget > 0)) {
        gatherFrameLights(onCars, true);
        onCarsBox = carLamps(onCars);
    }
    if (movingBudget > 0 && carMoving) {
        const MovingGroups groups = groupMovingLamps(onCars, onCarsBox);
        std::vector<std::pair<float, size_t>> near;
        for (size_t g = 0; g < groups.lamps.size(); ++g)
            if (groups.lamps[g].range >= 10.0f)
                near.push_back({distance2(groups.lamps[g]), g});
        if (int(near.size()) > movingBudget) {
            std::partial_sort(near.begin(), near.begin() + movingBudget, near.end());
            near.resize(size_t(movingBudget));
        }
        for (const auto &[distance, g] : near) {
            Q_UNUSED(distance);
            LightGrid::Light lamp = groups.lamps[g];
            lamp.range = std::min(lamp.range, LampShadowFar);
            chosen.push_back(lamp);
            keys.push_back(groups.keys[g]);
            wantedSet.push_back(movingSet);
        }
    }
    // The cars' own lamps (task 46 C): this frame's (a map is drawn where
    // its car is this frame), the nearest carBudget, after the moving ones.
    const size_t firstCar = keys.size();
    std::vector<int> carBoxOf;
    if (carBudget > 0) {
        // A lamp with its map drawn ranks nearer (as the others above).
        std::vector<std::pair<float, size_t>> near;
        for (size_t i = 0; i < onCars.size(); ++i)
            if (onCarsBox[i] >= 0 && onCars[i].spot && onCars[i].range > 1.0f) {
                const auto entry = lampShadows.constFind(carLampKey(onCars[i]));
                const bool kept = entry != lampShadows.cend() && entry->drawn[movingSet] && entry->layer[movingSet] >= 0;
                near.push_back({distance2(onCars[i]) * (kept ? 0.8f : 1.0f), i});
            }
        std::sort(near.begin(), near.end());
        QSet<quint64> taken;
        for (const auto &[distance, i] : near) {
            Q_UNUSED(distance);
            const quint64 key = carLampKey(onCars[i]);
            if (int(taken.size()) >= carBudget || taken.contains(key))
                continue;
            taken.insert(key);
            LightGrid::Light lamp = onCars[i];
            lamp.range = std::min(lamp.range, LampShadowFar);
            chosen.push_back(lamp);
            keys.push_back(key);
            wantedSet.push_back(movingSet);
            carBoxOf.push_back(onCarsBox[i]);
        }
    }
    lamps.swap(chosen);
    for (size_t k = 0; k < keys.size(); ++k) {
        LampShadow &entry = lampShadows[keys[k]];
        entry.moving = k >= firstMoving && k < firstCar;
        entry.car = k >= firstCar;
        // Drawn each frame: its lamp and what is around it move.
        if (entry.moving)
            entry.stale[0] = entry.stale[1] = true;
        // Drawn again when its car draws something else in its frame;
        // TSRE_CAR_LAMP_REDRAW=1: each frame (to measure a map's cost).
        static const bool carRedraw = qEnvironmentVariableIsSet("TSRE_CAR_LAMP_REDRAW");
        if (entry.car && (carRedraw || entry.content != carBoxes()[size_t(carBoxOf[k - firstCar])].content))
            entry.stale[0] = entry.stale[1] = true;
        entry.usedFrame = lampShadowFrame;
        entry.wanted[wantedSet[k]] = lampShadowFrame;
        entry.world[0] = double(viewTile[0]) * 2048.0 + lamps[k].position[0];
        entry.world[1] = lamps[k].position[1];
        entry.world[2] = double(viewTile[1]) * 2048.0 + lamps[k].position[2];
        entry.range = lamps[k].range;
    }
    // The world's point lamps (task 57): the nearest worldCubeBudget, one
    // with its cube drawn ranking nearer (as the maps above), each known by
    // its place as a spot's map is.
    std::vector<std::pair<LightGrid::Light, quint64>> worldCubes;
    if (worldCubeBudget > 0 && !points.empty()) {
        std::vector<std::pair<float, size_t>> near;
        near.reserve(points.size());
        for (size_t i = 0; i < points.size(); ++i) {
            const auto entry = lampShadows.constFind(lampShadowKey(points[i], viewTile));
            const bool kept = entry != lampShadows.cend() && entry->cube && !entry->car && entry->cubeDrawn;
            near.push_back({distance2(points[i]) * (kept ? 0.8f : 1.0f), i});
        }
        std::sort(near.begin(), near.end());
        QSet<quint64> taken;
        for (const auto &[distance, i] : near) {
            Q_UNUSED(distance);
            if (int(taken.size()) >= worldCubeBudget)
                break;
            const quint64 key = lampShadowKey(points[i], viewTile);
            if (taken.contains(key))
                continue;
            taken.insert(key);
            LampShadow &entry = lampShadows[key];
            entry.cube = true;
            entry.car = entry.moving = false;
            entry.usedFrame = entry.cubeWanted = lampShadowFrame;
            entry.world[0] = double(viewTile[0]) * 2048.0 + points[i].position[0];
            entry.world[1] = points[i].position[1];
            entry.world[2] = double(viewTile[1]) * 2048.0 + points[i].position[2];
            entry.range = points[i].range;
            worldCubes.push_back({points[i], key});
        }
    }
    // A change within a lamp's reach makes its maps stale: the objects the
    // cached maps hold against last time (when the shadow signature
    // changed), each one added, moved or gone marking the lamps it reaches.
    const quint64 signature = lampShadowSignature();
    int changes = 0;
    if (signature != lampObjectsSignature) {
        QHash<quint64, std::array<double, 4>> now;
        now.reserve(int(shadowObjects.size()));
        for (const ShadowObject &object : shadowObjects)
            now.insert(object.hash, {double(viewTile[0]) * 2048.0 + object.sphere[0], object.sphere[1],
                                     double(viewTile[1]) * 2048.0 + object.sphere[2], object.sphere[3]});
        std::vector<std::array<double, 4>> changed;
        for (auto it = now.cbegin(); it != now.cend(); ++it)
            if (!lampObjects.contains(it.key()))
                changed.push_back(it.value());
        for (auto it = lampObjects.cbegin(); it != lampObjects.cend(); ++it)
            if (!now.contains(it.key()))
                changed.push_back(it.value());
        changes = int(changed.size());
        // Only what can reach a lamp goes on to the lamp-by-lamp test: a box
        // around the lamps, widened by the longest reach (a row of tiles
        // loading, thousands of objects kilometres away, falls out here).
        double low[3] = {std::numeric_limits<double>::max(), std::numeric_limits<double>::max(),
                         std::numeric_limits<double>::max()};
        double high[3] = {-low[0], -low[1], -low[2]};
        double reachMost = 0.0;
        for (const LampShadow &entry : lampShadows) {
            for (int k = 0; k < 3; ++k) {
                low[k] = std::min(low[k], entry.world[k]);
                high[k] = std::max(high[k], entry.world[k]);
            }
            reachMost = std::max(reachMost, double(entry.range));
        }
        changed.erase(std::remove_if(changed.begin(), changed.end(), [&](const std::array<double, 4> &sphere) {
            const double reach = reachMost + sphere[3];
            for (int k = 0; k < 3; ++k)
                if (sphere[k] < low[k] - reach || sphere[k] > high[k] + reach)
                    return true;
            return false;
        }), changed.end());
        // TSRE_LAMP_SHADOW_GLOBAL=1: every map stale on any change (the first
        // version's rule, for comparisons).
        static const bool global = qEnvironmentVariableIsSet("TSRE_LAMP_SHADOW_GLOBAL");
        for (LampShadow &entry : lampShadows) {
            // A car's own lamp's map holds its car alone.
            if (entry.car)
                continue;
            // A world point lamp's cube (task 57) likewise.
            if (global) {
                entry.stale[0] = entry.stale[1] = true;
                entry.cubeStale = entry.cubeStale || entry.cube;
                continue;
            }
            for (const std::array<double, 4> &sphere : changed) {
                const double dx = sphere[0] - entry.world[0], dy = sphere[1] - entry.world[1],
                             dz = sphere[2] - entry.world[2];
                const double reach = double(entry.range) + sphere[3];
                if (dx * dx + dy * dy + dz * dz <= reach * reach) {
                    entry.stale[0] = entry.stale[1] = true;
                    entry.cubeStale = entry.cubeStale || entry.cube;
                    break;
                }
            }
        }
        lampObjects.swap(now);
        lampObjectsSignature = signature;
    }
    // Maps taken that their lamp was showing: from a lamp in view changing
    // sets (its new map not drawn yet), or from one just past the budget.
    int handedOver = 0, dropped = 0;
    // Layers for the lamps without one in their set.
    for (size_t k = 0; k < keys.size(); ++k) {
        const int set = wantedSet[k];
        LampShadowSet &maps = lampShadowSets[set];
        auto entry = lampShadows.find(keys[k]);
        if (entry->layer[set] >= 0)
            continue;
        int layer = -1;
        for (int l = 0; l < int(maps.owners.size()) && layer < 0; ++l)
            if (maps.owners[size_t(l)] == 0)
                layer = l;
        if (layer < 0) {
            // The layer longest unwanted, but not the map a lamp still shows
            // while its map of the other set waits to be drawn (it would go
            // unshadowed meanwhile: a flash of light as a lamp comes near or
            // goes). TSRE_LAMP_SHADOW_NO_KEEP=1: the old rule, for comparisons.
            static const bool noKeep = qEnvironmentVariableIsSet("TSRE_LAMP_SHADOW_NO_KEEP");
            const int other = 1 - set;
            quint64 oldest = ~0ull;
            for (int l = 0; l < int(maps.owners.size()); ++l) {
                const auto owner = lampShadows.constFind(maps.owners[size_t(l)]);
                const bool kept = !noKeep && owner != lampShadows.cend() && owner->wanted[other] == lampShadowFrame
                        && !owner->drawn[other];
                if (owner != lampShadows.cend() && !kept && owner->wanted[set] < lampShadowFrame
                        && owner->wanted[set] < oldest) {
                    oldest = owner->wanted[set];
                    layer = l;
                }
            }
            if (layer >= 0) {
                auto owner = lampShadows.find(maps.owners[size_t(layer)]);
                const int other = 1 - set;
                if (owner->drawn[set] && !(owner->drawn[other] && owner->layer[other] >= 0)) {
                    if (owner->wanted[other] == lampShadowFrame)
                        ++handedOver;
                    else
                        ++dropped;
                }
                owner->layer[set] = -1;
                owner->drawn[set] = false;
            }
        }
        if (layer < 0)
            continue;
        entry->layer[set] = layer;
        entry->drawn[set] = false;
        maps.owners[size_t(layer)] = keys[k];
    }
    // TSRE_LAMP_REDRAW_NEAREST (to measure, task 57): 1, the nearest spot's
    // map drawn again each frame; 2, the nearest world point's cube (with
    // TSRE_LAMP_CUBE_FACES_PER_FRAME=6 all six faces a frame).
    static const int redrawNearest = setting("TSRE_LAMP_REDRAW_NEAREST", 0);
    if (redrawNearest == 1 && !keys.empty()) {
        auto nearest = lampShadows.find(keys[0]);
        nearest->stale[0] = nearest->stale[1] = true;
    }
    // The maps due: not drawn, stale, or drawn while casters near them were
    // loading that have come since.
    int wanted = 0, ready = 0, drawn = 0, casters = 0, stale = 0, carsDrawn = 0;
    QElapsedTimer clock;
    clock.start();
    for (size_t k = 0; k < keys.size(); ++k) {
        const int set = wantedSet[k];
        auto entry = lampShadows.find(keys[k]);
        if (entry->layer[set] < 0)
            continue;
        ++wanted;
        const bool arrived = entry->incomplete[set]
                && lampShapesWaiting(lamps[k].position, lamps[k].range) == 0;
        if (entry->drawn[set] && entry->stale[set])
            ++stale;
        // A car's own lamp's at once (its car alone: cheap; without it the
        // lamp lights through the car's walls).
        if ((!entry->drawn[set] || entry->stale[set] || arrived) && (drawn < perFrame || entry->moving || entry->car)) {
            drawLampShadow(set, entry->layer[set], lamps[k], entry->moving, entry->car ? lamps[k].owner : nullptr);
            if (entry->car) {
                ++carsDrawn;
                // Its matrix in the car's frame: times the car's box now.
                const CarBox &box = carBoxes()[size_t(carBoxOf[k - firstCar])];
                float matrix[16];
                lampShadowMatrix(lamps[k], matrix, ownLampNear(lamps[k]));
                Mat4::multiply(entry->carLocal, matrix, const_cast<float *>(box.toWorld));
                entry->content = box.content;
            }
            casters += int(shadowCasters.size());
            entry->cars[set].clear();
            for (const DrawCopy &caster : shadowCasters)
                if (caster.instance->lampOwner != nullptr
                        && std::find(entry->cars[set].begin(), entry->cars[set].end(), caster.instance->lampOwner)
                                   == entry->cars[set].end())
                    entry->cars[set].push_back(caster.instance->lampOwner);
            entry->drawn[set] = true;
            entry->stale[set] = false;
            entry->incomplete[set] = plannedShapesWaiting > 0;
            ++drawn;
        }
        if (entry->drawn[set])
            ++ready;
    }
    // The cars' own point lamps (task 46 C): a cube in the car's frame each,
    // the nearest cubeBudget (one with its cube ranks nearer), a slot of the
    // set free or the one longest unwanted, one cube drawn a frame (six
    // maps of the car's parts): one never drawn first, then the stale one
    // (its car drawing something else: a lever moving, a door at rest)
    // drawn longest ago, each lamp in turn; a stale cube shows until then.
    int cubesDrawn = 0, cubesWanted = 0;
    LampShadowSet &cubeMaps = lampShadowSets[cubeSet];
    if (cubeBudget > 0 && !cubeMaps.cubeOwners.empty()) {
        static const bool carRedraw = qEnvironmentVariableIsSet("TSRE_CAR_LAMP_REDRAW");
        std::vector<std::pair<float, size_t>> near;
        for (size_t i = 0; i < onCars.size(); ++i)
            if (onCarsBox[i] >= 0 && !onCars[i].spot && onCars[i].range > LampShadowNear * 2.0f) {
                const auto entry = lampShadows.constFind(carLampKey(onCars[i]));
                const bool kept = entry != lampShadows.cend() && entry->cubeDrawn;
                near.push_back({distance2(onCars[i]) * (kept ? 0.8f : 1.0f), i});
            }
        std::sort(near.begin(), near.end());
        QSet<quint64> taken;
        std::vector<std::pair<size_t, quint64>> due;
        for (const auto &[distance, i] : near) {
            Q_UNUSED(distance);
            const quint64 key = carLampKey(onCars[i]);
            if (int(taken.size()) >= cubeBudget || taken.contains(key))
                continue;
            taken.insert(key);
            ++cubesWanted;
            LampShadow &entry = lampShadows[key];
            entry.car = entry.cube = true;
            entry.usedFrame = entry.cubeWanted = lampShadowFrame;
            const CarBox &box = carBoxes()[size_t(onCarsBox[i])];
            if (carRedraw || entry.content != box.content)
                entry.cubeStale = true;
            const int slotCount = int(cubeMaps.cubeOwners.size());
            if (entry.cubeSet != cubeSet || entry.cubeSlot < 0 || entry.cubeSlot >= slotCount
                    || cubeMaps.cubeOwners[size_t(entry.cubeSlot)] != key) {
                int slot = -1;
                quint64 oldest = ~0ull;
                for (int s = 0; s < slotCount && slot < 0; ++s) {
                    const auto owner = lampShadows.find(cubeMaps.cubeOwners[size_t(s)]);
                    if (cubeMaps.cubeOwners[size_t(s)] == 0 || owner == lampShadows.end() || owner->cubeSlot != s)
                        slot = s;
                }
                for (int s = 0; s < slotCount && slot < 0; ++s) {
                    const auto owner = lampShadows.find(cubeMaps.cubeOwners[size_t(s)]);
                    if (owner->cubeWanted < lampShadowFrame && owner->cubeWanted < oldest) {
                        oldest = owner->cubeWanted;
                        slot = s;
                    }
                }
                if (slot < 0)
                    continue;
                const auto previous = lampShadows.find(cubeMaps.cubeOwners[size_t(slot)]);
                if (previous != lampShadows.end() && previous->cubeSlot == slot) {
                    previous->cubeSlot = previous->cubeSet = -1;
                    previous->cubeDrawn = previous->cubeStale = false;
                    previous->cubeFaces = 0;
                }
                cubeMaps.cubeOwners[size_t(slot)] = key;
                entry.cubeSet = cubeSet;
                entry.cubeSlot = slot;
                entry.cubeDrawn = false;
            }
            if (!entry.cubeDrawn || entry.cubeStale)
                due.push_back({i, key});
        }
        const auto first = std::min_element(due.begin(), due.end(), [&](const auto &a, const auto &b) {
            const LampShadow &ea = *lampShadows.constFind(a.second), &eb = *lampShadows.constFind(b.second);
            if (ea.cubeDrawn != eb.cubeDrawn)
                return !ea.cubeDrawn;
            return ea.cubeDrawnFrame < eb.cubeDrawnFrame;
        });
        if (first != due.end()) {
            const size_t i = first->first;
            LampShadow &entry = lampShadows[first->second];
            const CarBox &box = carBoxes()[size_t(onCarsBox[i])];
            LightGrid::Light lamp = onCars[i];
            lamp.range = std::min(lamp.range, LampShadowFar);
            float frame[16];
            cubeFrame(box, lamp.position, ownLampNear(lamp), lamp.range, frame);
            for (int face = 0; face < CubeFaces; ++face) {
                float matrix[16];
                cubeFaceMatrix(frame, face, matrix);
                drawLampShadow(cubeSet, cubeMaps.cubeBase + CubeFaces * entry.cubeSlot + face, lamp, false,
                               lamp.owner, matrix);
            }
            entry.cubeDrawn = true;
            entry.cubeStale = false;
            entry.cubeDrawnFrame = lampShadowFrame;
            entry.content = box.content;
            entry.range = lamp.range;
            ++cubesDrawn;
        }
    }
    // The world's point lamps' cubes (task 57): a slot of the cubes' set
    // each (a free one, else the one longest unwanted; the cars' own took
    // theirs above), drawn from the static casters in reach as a spot's map
    // is, in the world's frame, cubeFacesPerFrame faces a frame: a cube
    // under way first, then one never drawn, then the stale one drawn
    // longest ago. A stale cube shows until drawn again (faces drawn anew
    // as they come), a new one only with its six faces in.
    int worldFacesDrawn = 0;
    if (!worldCubes.empty() && !cubeMaps.cubeOwners.empty()) {
        const int slotCount = int(cubeMaps.cubeOwners.size());
        std::vector<size_t> due;
        for (size_t c = 0; c < worldCubes.size(); ++c) {
            const quint64 key = worldCubes[c].second;
            LampShadow &entry = lampShadows[key];
            if (entry.cubeSet != cubeSet || entry.cubeSlot < 0 || entry.cubeSlot >= slotCount
                    || cubeMaps.cubeOwners[size_t(entry.cubeSlot)] != key) {
                int slot = -1;
                quint64 oldest = ~0ull;
                for (int s = 0; s < slotCount && slot < 0; ++s) {
                    const auto owner = lampShadows.find(cubeMaps.cubeOwners[size_t(s)]);
                    if (cubeMaps.cubeOwners[size_t(s)] == 0 || owner == lampShadows.end() || owner->cubeSlot != s)
                        slot = s;
                }
                for (int s = 0; s < slotCount && slot < 0; ++s) {
                    const auto owner = lampShadows.find(cubeMaps.cubeOwners[size_t(s)]);
                    if (owner->cubeWanted < lampShadowFrame && owner->cubeWanted < oldest) {
                        oldest = owner->cubeWanted;
                        slot = s;
                    }
                }
                if (slot < 0)
                    continue;
                const auto previous = lampShadows.find(cubeMaps.cubeOwners[size_t(slot)]);
                if (previous != lampShadows.end() && previous->cubeSlot == slot) {
                    previous->cubeSlot = previous->cubeSet = -1;
                    previous->cubeDrawn = previous->cubeStale = false;
                    previous->cubeFaces = 0;
                }
                cubeMaps.cubeOwners[size_t(slot)] = key;
                entry.cubeSet = cubeSet;
                entry.cubeSlot = slot;
                entry.cubeDrawn = entry.cubeStale = entry.cubeIncomplete = false;
                entry.cubeFaces = 0;
            }
            // Casters that were loading when it was drawn have come.
            const LightGrid::Light &lamp = worldCubes[c].first;
            if (entry.cubeDrawn && entry.cubeIncomplete && lampShapesWaiting(lamp.position, lamp.range) == 0)
                entry.cubeStale = true;
            if (redrawNearest == 2 && c == 0 && entry.cubeDrawn && entry.cubeFaces == 0)
                entry.cubeStale = true;
            if (!entry.cubeDrawn || entry.cubeStale || entry.cubeFaces != 0)
                due.push_back(c);
        }
        std::sort(due.begin(), due.end(), [&](size_t a, size_t b) {
            const LampShadow &ea = *lampShadows.constFind(worldCubes[a].second);
            const LampShadow &eb = *lampShadows.constFind(worldCubes[b].second);
            if ((ea.cubeFaces != 0) != (eb.cubeFaces != 0))
                return ea.cubeFaces != 0;
            if (ea.cubeDrawn != eb.cubeDrawn)
                return !ea.cubeDrawn;
            return ea.cubeDrawnFrame < eb.cubeDrawnFrame;
        });
        for (size_t c : due) {
            if (worldFacesDrawn >= cubeFacesPerFrame)
                break;
            const LightGrid::Light &lamp = worldCubes[c].first;
            LampShadow &entry = lampShadows[worldCubes[c].second];
            // A drawing begun: a change from now on draws it again.
            if (entry.cubeFaces == 0) {
                entry.cubeStale = false;
                entry.cubeIncomplete = false;
                entry.cubeCars.clear();
            }
            float frame[16];
            cubeFrame(worldAxes(), lamp.position, ownLampNear(lamp), lamp.range, frame);
            for (int face = 0; face < CubeFaces && worldFacesDrawn < cubeFacesPerFrame; ++face) {
                if (entry.cubeFaces & (1 << face))
                    continue;
                float matrix[16];
                cubeFaceMatrix(frame, face, matrix);
                drawLampShadow(cubeSet, cubeMaps.cubeBase + CubeFaces * entry.cubeSlot + face, lamp, false, nullptr,
                               matrix);
                casters += int(shadowCasters.size());
                // The standing cars it drew (its tile draws no boxes for them).
                for (const DrawCopy &caster : shadowCasters)
                    if (caster.instance->lampOwner != nullptr
                            && std::find(entry.cubeCars.begin(), entry.cubeCars.end(), caster.instance->lampOwner)
                                       == entry.cubeCars.end())
                        entry.cubeCars.push_back(caster.instance->lampOwner);
                entry.cubeIncomplete = entry.cubeIncomplete || plannedShapesWaiting > 0;
                entry.cubeFaces |= 1 << face;
                ++entry.cubeVersion;
                ++worldFacesDrawn;
            }
            if (entry.cubeFaces == (1 << CubeFaces) - 1) {
                entry.cubeFaces = 0;
                entry.cubeDrawn = true;
                entry.cubeDrawnFrame = lampShadowFrame;
                ++cubesDrawn;
            }
        }
    }
    prepareLampTiles(keys, lamps);
    prepareCubeTiles(worldCubes, cubeSet);
    // Lamps that had a map to show last frame and have none now.
    int lost = 0;
    for (size_t k = 0; k < keys.size(); ++k) {
        LampShadow &entry = lampShadows[keys[k]];
        const bool shown = (entry.drawn[0] && entry.layer[0] >= 0) || (entry.drawn[1] && entry.layer[1] >= 0);
        if (entry.shown && !shown)
            ++lost;
        entry.shown = shown;
    }
    // Lamps without a layer, long unseen, forgotten.
    for (auto it = lampShadows.begin(); it != lampShadows.end();) {
        if (it->layer[0] < 0 && it->layer[1] < 0 && it->usedFrame + 600 < lampShadowFrame)
            it = lampShadows.erase(it);
        else
            ++it;
    }
    // TSRE_LAMP_SHADOW_LOG: this line alone, without the draws' trace.
    static const bool lampLog = qEnvironmentVariableIsSet("TSRE_LAMP_SHADOW_LOG");
    if ((traceDraws || lampLog)
            && (drawn > 0 || cubesDrawn > 0 || worldFacesDrawn > 0 || lost > 0 || handedOver > 0 || dropped > 0)) {
        qint64 bytes = 0;
        for (const LampShadowSet &maps : lampShadowSets)
            bytes += qint64(maps.targets.size() + maps.tileTargets.size() + maps.cubeTileTargets.size()
                            + (maps.staging != nullptr ? 1 : 0))
                    * maps.size * maps.size
                    * (maps.format == QRhiTexture::R32F ? 4 : 2)
                    + (maps.depth != nullptr ? qint64(maps.size) * maps.size * 4 : 0);
        qInfo() << "rhi-trace lamp shadows: wanted" << wanted << "ready" << ready << "drawn" << drawn << "("
                << carsDrawn << "cars'," << cubesDrawn << "cubes of" << cubesWanted + int(worldCubes.size())
                << "," << worldFacesDrawn << "world cube faces) in"
                << clock.nsecsElapsed() / 1e6 << "ms," << casters << "casters; maps" << bytes / 1048576 << "MB;"
                << changes << "casters changed," << stale << "maps stale," << lost << "lost," << handedOver
                << "handed over," << dropped << "dropped";
    }
}

void RhiRenderer::assignLampShadows(std::vector<LightGrid::Light> &lights) const {
    if (lampShadows.isEmpty())
        return;
    // A moving lamp by its group (as prepareLampShadows groups them: the
    // same queue, the same order), its map drawn from the group's lamp.
    const std::vector<int> cars = carLamps(lights);
    const MovingGroups groups = groupMovingLamps(lights, cars);
    for (size_t i = 0; i < lights.size(); ++i) {
        LightGrid::Light &light = lights[i];
        // A car's own lamp (task 46 C): its map moved with its car, from
        // the car's frame to where the car is now.
        if (cars[i] >= 0) {
            const quint64 key = carLampKey(light);
            const auto entry = lampShadows.constFind(key);
            if (entry == lampShadows.cend() || !entry->car)
                continue;
            // A point lamp's cube: its frame where the car is now, its near
            // and far as drawn.
            if (!light.spot) {
                if (!entry->cube || !entry->cubeDrawn || entry->cubeSet < 0)
                    continue;
                const LampShadowSet &maps = lampShadowSets[entry->cubeSet];
                if (maps.array == nullptr || entry->cubeSlot < 0 || entry->cubeSlot >= int(maps.cubeOwners.size())
                        || maps.cubeOwners[size_t(entry->cubeSlot)] != key)
                    continue;
                cubeFrame(carBoxes()[size_t(cars[i])], light.position, ownLampNear(light), entry->range,
                          light.shadowMatrix);
                light.shadowLayer = maps.cubeBase + CubeFaces * entry->cubeSlot;
                light.shadowSet = entry->cubeSet;
                continue;
            }
            const int set = entry->drawn[0] && entry->layer[0] >= 0 ? 0 : entry->drawn[1] && entry->layer[1] >= 0 ? 1 : -1;
            if (set < 0)
                continue;
            float inverse[16];
            carBoxInverse(carBoxes()[size_t(cars[i])].toWorld, inverse);
            Mat4::multiply(light.shadowMatrix, const_cast<float *>(entry->carLocal), inverse);
            light.shadowLayer = entry->layer[set];
            light.shadowSet = set;
            continue;
        }
        // A world point lamp's cube (task 57): its frame where the lamp is,
        // the world's axes, its near and far as drawn; none while moving
        // (a train's: unshadowed) or a fill.
        if (!light.spot) {
            if (light.signal || light.emissive || light.moving || light.ambient
                    || light.shadows == RenderItem::Light::SHADOWS_NONE)
                continue;
            const quint64 key = lampShadowKey(light, viewTile);
            const auto entry = lampShadows.constFind(key);
            if (entry == lampShadows.cend() || !entry->cube || entry->car || !entry->cubeDrawn || entry->cubeSet < 0)
                continue;
            const LampShadowSet &maps = lampShadowSets[entry->cubeSet];
            if (maps.array == nullptr || entry->cubeSlot < 0 || entry->cubeSlot >= int(maps.cubeOwners.size())
                    || maps.cubeOwners[size_t(entry->cubeSlot)] != key)
                continue;
            cubeFrame(worldAxes(), light.position, ownLampNear(light), entry->range, light.shadowMatrix);
            // Its tile drawn this frame (the movers over its cube), else
            // its cube.
            const bool tiled = lampShadowsSerial == frameSerial && entry->cubeTile >= 0
                    && entry->cubeTile < int(maps.cubeTileOwners.size())
                    && maps.cubeTileOwners[size_t(entry->cubeTile)] == key && entry->cubeTileFrame == lampShadowFrame;
            light.shadowLayer = tiled ? maps.cubeTileBase + CubeFaces * entry->cubeTile
                                      : maps.cubeBase + CubeFaces * entry->cubeSlot;
            light.shadowSet = entry->cubeSet;
            continue;
        }
        if (light.signal || light.emissive || (light.moving && groups.group[i] < 0)
                || light.shadows == RenderItem::Light::SHADOWS_NONE)
            continue;
        const int group = light.moving ? groups.group[i] : -1;
        const quint64 key = group >= 0 ? groups.keys[size_t(group)] : lampShadowKey(light, viewTile);
        const auto entry = lampShadows.constFind(key);
        if (entry == lampShadows.cend())
            continue;
        // The fine map where drawn, else the coarse one; its tile over the
        // moving trains (a layer of the set) while it has one drawn lately.
        const int set = entry->drawn[0] && entry->layer[0] >= 0 ? 0 : entry->drawn[1] && entry->layer[1] >= 0 ? 1 : -1;
        if (set < 0)
            continue;
        // A moving lamp's map and a tile are this frame's (or the frame
        // before's, a tile drawn every other): kept from earlier they hold
        // the trains where they were.
        const bool thisFrame = lampShadowsSerial == frameSerial;
        if (entry->moving && !(thisFrame && entry->usedFrame == lampShadowFrame))
            continue;
        const bool tiled = thisFrame && entry->tileSet == set && entry->tile >= 0
                && entry->tileFrame + 2 >= lampShadowFrame;
        light.shadowLayer = tiled ? lampShadowSets[set].tileBase + entry->tile : entry->layer[set];
        light.shadowSet = set;
        lampShadowMatrix(group >= 0 ? groups.lamps[size_t(group)] : light, light.shadowMatrix);
    }
}
