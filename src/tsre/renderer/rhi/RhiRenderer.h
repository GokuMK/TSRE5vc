/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef RHIRENDERER_H
#define RHIRENDERER_H

#include <QElapsedTimer>
#include <QHash>
#include <QVarLengthArray>
#include <QVector>
#include <array>
#include <memory>
#include <unordered_map>
#include <qfloat16.h>
#include <vector>
#include <QMatrix4x4>
#include <rhi/qrhi.h>
#include <memory>

class RhiPassTimes;
#include <tsre/renderer/QueueRenderer.h>
#include <tsre/renderer/Mesh.h>
#include <QSet>
#include <tsre/renderer/rhi/RhiUiDrawer.h>

class GLUU;
class RhiContext;
class RhiRenderSurface;
struct RhiProgram;

// The QRhi renderer: draws the queue with the converted shaders330
// programs. Draws are recorded per target and executed in one render pass
// when the target ends (QRhi cannot change uniforms inside a pass); each
// draw copies its program's uniform block into a per-frame buffer and binds
// it with a dynamic offset, as the OpenGL renderer sets uniforms.
class Texture;

class RhiRenderer : public QueueRenderer {
public:
    explicit RhiRenderer(RhiContext *context);
    ~RhiRenderer() override;

    void renderPasses(RenderPass first, RenderPass last) override;
    void renderPassesRetained(RenderPass first, RenderPass last) override;
    void renderPassesMeasured(RenderPass first, RenderPass last) override;
    long long measuredSamples() override { return -1; }
    void beginViewBand(const LayeredView &view, ViewBand band) override;
    void setSceneProjection(const float *projection, float zNear, float zFar) override;
    void endView(const LayeredView &view) override;
    bool programsReady() const override;
    void useProgram(Program program) override;
    void releaseProgram() override {}
    void applyFrameUniforms() override;
    void setFogLod(float lod) override;
    void createShadowMaps(int nearSize, int middleSize, int farSize, int dynamicDivisor = 1) override;
    int frameShadowMapSize(int map) const override;
    void bindTarget(Target target) override;
    void resetState() override {}
    bool setBlending(bool enabled) override;
    void clear(bool color, bool depth, const float *clearColor = nullptr) override;
    void setViewport(int x, int y, int width, int height) override;
    void viewport(int *rectangle) const override;
    float readDepth(int x, int y) override;
    float readDepthLatest(int x, int y) override;
    float gpuFrameMs() const override { return gpuMs; }
    void readColor(int x, int y, int width, int height, unsigned char *rgba) override;
    bool beginSelection(int width, int height) override;
    quint32 readSelection(int x, int y) override;
    void endSelection() override;
    QString selectionDebugInfo(quint32 id) const override;
    EnvironmentMap::Storage *createEnvironmentStorage() override;
    PlanarReflection::Storage *createReflectionStorage() override;
    void renderShadowCasters(float range, int statsSlot,
                             const float *viewProjection = nullptr,
                             ShadowCasters casters = CASTERS_ALL,
                             ShadowSet set = SET_ALL,
                             const ShadowCover *cover = nullptr) override;
    void renderFrame() override;
    // Drawn when the frame is shown (present()), over the composed view.
    void drawUi(UiDrawList &list) override;
    // Drawn when the next frame begins (beginFrameIfNeeded), before its
    // passes.
    unsigned int drawUiTexture(UiDrawList &list, unsigned int texture) override;
    void releaseUiTexture(unsigned int texture) override;
    // Cameras' and mirrors' views (renderer task 53): each drawn into a
    // texture of its own, a target kept while the request names it.
    bool drawsViews() const override { return rhi != nullptr; }
    void drawViews(std::vector<ViewRequest> &requests, const ViewLimits &limits) override;
    void resetFrame() override;
    bool drawsPhysicalSky() const override;
    bool drawsExhaust() const override { return true; }
    void setExhaustQuality(int quality) override { exhaustQuality = quality; }
    void setViewDirections(const float *projection, const float *view) override;
    void setSky(const Sky &sky) override;
    void setClouds(const Clouds &clouds) override;
    bool beginShadowCache(int map) override;
    quint64 drawsWaiting() const override { return waitingDraws; }
    bool vegetationShadows() const override { return true; }
    bool dynamicShadowMaps() const override { return true; }
    bool farShadowInAir() const override;
    bool cabShadows() const override { return true; }
    int cabShadowSize() const override;
    void setCarShadowMap(bool car) override;
    int cabShadowWidth() const override;
    int cabShadowHeight() const override;
    bool cabShadowCache() const override { return true; }
    void renderTrainShadowCasters(const std::vector<const void *> &cars, float range, int statsSlot,
                                  const float *viewProjection) override;
    int renderPassingShadowCasters(const std::vector<const void *> &cars, float range, int statsSlot,
                                   const float *viewProjection) override;
    bool beginSkyEnclosure(int size, int map = 0) override;
    void finishSkyEnclosure(bool far, float radius, float metresPerDepth,
                            const float *ground = nullptr, int groundSize = 0) override;
    void renderEnclosureCasters(float range, int statsSlot, const float *viewProjection,
                                float minRadius = 0.0f) override;
    void setSkyEnclosure(const SkyEnclosure &enclosure) override;
    void setExposureControl(const ExposureControl &control) override;
    bool autoExposureAvailable() const override;
    void setPlainImage(bool plain) override { plainImage = plain; }
    void setWarmth(float value) override { warmth = value; }
    void setInCab(bool value) override { inCab = value; }

    // The environment map and water reflection storage (RhiReflections.cpp)
    // drive these.
    bool createEnvironment(int faceSize, int levels);
    void beginEnvironmentFace(int face, const float *clearColor);
    void endEnvironmentFaces(const QVector<int> &prefilterFaces);
    void uploadEnvironment(const QByteArray *faces);
    void bindEnvironment(bool prefiltered);
    void drawEnvironmentPreview(int x, int y, int cellSize);
    void unbindEnvironment() { environment.sampled = nullptr; }
    bool environmentReady(int faceSize) const;
    void releaseEnvironment();
    bool createReflection(int width, int height);
    bool reflectionReady(int width, int height) const;
    void beginReflection(const float *clearColor);
    void endReflection();
    void bindReflection(bool bound);
    void releaseReflection();

protected:
    bool instanceRowsFit(int, int) override { return true; }

private:
    // Fixed-function state of a draw: one pipeline per distinct key.
    struct PipelineKey {
        const RhiProgram *program = nullptr;
        QRhiRenderPassDescriptor *pass = nullptr;
        quint8 topology = 0;
        quint8 layout = 0;
        quint8 format = 0;
        bool blend = true;
        bool depthWrite = true;
        bool decal = false;
        bool cullBack = true;
        bool frontCw = false;
        bool wireframe = false;
        quint8 lineWidth = 1;
        // Colour attachments of the pass (the view has two with ambient
        // occlusion on).
        quint8 colorCount = 1;
        // DepthNormal, or the alpha-tested pre-pass's: DepthOnly (no colour
        // written), DepthEqual (the colour of what the pre-pass left).
        quint8 depthMode = 0;
        // The lamps' tiles (task 46 A): the colour's maximum kept (the
        // nearer of 1 - depth), no depth.
        bool maxBlend = false;
        // Drawing the cab's shadow map: its casters take a slope-scaled depth
        // bias (TSRE_CAB_SHADOW_SLOPE, 1 by default).
        bool casterBias = false;
        bool operator==(const PipelineKey &other) const;
    };
    enum DepthMode : quint8 { DepthNormal = 0, DepthOnly = 1, DepthEqual = 2 };
    // The alpha-tested pass in two (task 40, the forest corridor): their
    // depth with the pre-pass program, then their colour where it is
    // equal; the lit shader once a pixel. prepassMode: the pass's step.
    bool alphaPrepass() const;
    quint8 prepassMode = DepthNormal;
    int depthPrepassProgram = -1;
    // Skinned meshes' programs (task humans 02): the PBR program, selection,
    // the sun's shadow maps and a lamp's, each with TSRE_SKINNED; -1 until
    // made. Skinned packets write no velocity.
    int skinnedPbrProgram = -1;
    int skinnedSelectionProgram = -1;
    int skinnedShadowProgram = -1;
    int skinnedLampShadowProgram = -1;
    // Opaque casters' shadow programs, the sun's and a lamp's (task renderer
    // 49): without the alpha test's discard, so the GPU tests and writes
    // depth before the fragment shader (early depth) and skips what lies
    // behind; -1 until made.
    int opaqueShadowProgram = -1;
    int opaqueLampShadowProgram = -1;
    // The environment cube's lit programs (task renderer 50): TSRE_SHADOW_
    // CHEAP, one filtered tap of each shadow map; -1 until made.
    int cubeMainProgram = -1;
    // World cells (renderer task 55): the cube's lit program reading a
    // texture array's layer.
    int cellProgram = -1;
    int cubeTerrainProgram = -1;
    int cubePbrProgram = -1;
    int cubeWaterProgram = -1;
    int cubeSkinnedPbrProgram = -1;
    struct PipelineKeyHash { size_t operator()(const PipelineKey &key) const; };
    // Textures and samplers of a draw: one resource set per distinct key.
    struct BindingKey {
        const RhiProgram *program = nullptr;
        QRhiBuffer *uniforms = nullptr;
        // Inline: a key is made for every draw, and heap vectors cost two
        // allocations each (about a sixth of the frame's CPU time). The lit
        // programs have more than 24 texture slots, and the dynamic shadow
        // maps' three more (task 48).
        QVarLengthArray<QRhiTexture *, 48> textures;
        QVarLengthArray<QRhiSampler *, 48> samplers;
        bool operator==(const BindingKey &other) const;
    };
    struct BindingKeyHash { size_t operator()(const BindingKey &key) const; };
    struct DrawCommand {
        QRhiGraphicsPipeline *pipeline = nullptr;
        QRhiShaderResourceBindings *bindings = nullptr;
        quint32 uniformOffset = 0;
        QRhiBuffer *vertexBuffer = nullptr;
        // Where the mesh starts in vertexBuffer (meshes share buffers).
        quint32 vertexOffset = 0;
        QRhiBuffer *instanceBuffer = nullptr;
        quint32 instanceOffset = 0;
        QRhiBuffer *indexBuffer = nullptr;
        quint32 indexOffset = 0;
        QRhiCommandBuffer::IndexFormat indexFormat = QRhiCommandBuffer::IndexUInt16;
        quint32 count = 0;
        quint32 instances = 1;
        quint32 first = 0;
        qint32 baseVertex = 0;
        QRhiViewport viewport;
        // Its resource-set key: TargetState::bindings[binding].
        quint32 binding = 0;
    };
    // Textures a target draws into, with a render target for each
    // combination of clears at the start of a pass (index: colour 1, depth
    // 2); pipelines are made against the one that keeps both.
    struct Attachments {
        QRhiTexture *color = nullptr;
        // Further colour outputs of the view, owned with color: the ambient
        // light share for ambient occlusion, and the emissive glow for bloom.
        QRhiTexture *color2 = nullptr;
        QRhiTexture *color3 = nullptr;
        // The view's velocity (task 38): each pixel's motion on screen since
        // last frame, RGBA16F (QRhi has no RG16F); with it the two above exist too, so the
        // outputs keep their numbers.
        QRhiTexture *color4 = nullptr;
        QRhiTexture *depth = nullptr;
        // The colour subresource drawn into (cube face or array layer, and
        // mip level), and whether the attachments own their textures.
        int colorLayer = 0;
        int colorLevel = 0;
        bool ownsColor = true;
        bool ownsDepth = true;
        // Rows in OpenGL's order (first row at the bottom of the view), for
        // textures sampled by direction or projection rather than by screen
        // position: shadow maps and cube faces.
        bool openGlRows = false;
        // The sky's pass: the colour attachment alone.
        QRhiTextureRenderTarget *skyTarget = nullptr;
        QRhiRenderPassDescriptor *skyPass = nullptr;
        QRhiTextureRenderTarget *targets[4] = {};
        QRhiRenderPassDescriptor *passes[4] = {};
        QSize size;
        bool valid() const { return targets[0] != nullptr; }
        // Pipelines made for another target's pass (alike): the lamps'
        // shadow layers share one set (task 46). Not owned.
        QRhiRenderPassDescriptor *sharedPass = nullptr;
        QRhiRenderPassDescriptor *pipelinePass() const { return sharedPass != nullptr ? sharedPass : passes[0]; }
    };
    // A target the renderer draws into: the view (offscreen colour and
    // depth, copied to the surface's frame at the end), a shadow map or the
    // selection ids. Draws wait here until the target is flushed.
    struct TargetState {
        Attachments *attachments = nullptr;
        bool clearColor = false;
        bool clearDepth = false;
        QColor color = Qt::black;
        std::vector<DrawCommand> draws;
        // Pipeline keys of the draws and their resource-set keys (one for
        // each run of draws with the same key, DrawCommand::binding),
        // resolved when the pass runs (the per-frame buffers are known then).
        std::vector<PipelineKey> keys;
        std::vector<BindingKey> bindings;
    };
    // Targets by Renderer::Target, then the near sky enclosure map,
    // selection, an environment map face, the water reflection, the far sky
    // enclosure map and both seen from below, then the shadow maps' caches.
    static constexpr int TargetEnclosure = TARGET_SHADOW_PASSING + 1;
    static constexpr int TargetSelection = TargetEnclosure + 1;
    static constexpr int TargetEnvironment = TargetSelection + 1;
    static constexpr int TargetReflection = TargetEnvironment + 1;
    static constexpr int TargetEnclosureFar = TargetReflection + 1;
    static constexpr int TargetEnclosureBottom = TargetEnclosureFar + 1;
    static constexpr int TargetEnclosureFarBottom = TargetEnclosureBottom + 1;
    static constexpr int TargetShadowCache = TargetEnclosureFarBottom + 1;
    // A lamp's shadow map (task 46), its layer's attachments set when drawn.
    static constexpr int TargetLampShadow = TargetShadowCache + 6;
    static constexpr int TargetLampTile = TargetLampShadow + 1;
    // A camera's or mirror's view (renderer task 53), its attachments set
    // when drawn.
    static constexpr int TargetViewSurface = TargetLampTile + 1;
    static constexpr int TargetCount = TargetViewSurface + 1;
    // Per-frame storage appended to by draws and uploaded per pass.
    struct Arena {
        QRhiBuffer *buffer = nullptr;
        std::vector<char> data;
        quint32 uploaded = 0;
        // The last block appended, which an equal block reuses.
        quint32 lastOffset = 0;
        quint32 lastSize = 0;
        // Counts the frames (the data cleared): blocks of this one are taken
        // again (RhiProgram::appendedFrame).
        quint64 frame = 1;
    };

    void beginFrameIfNeeded();
    void setUploadsUnlimited(bool unlimited) override { uploadsUnlimited = unlimited; }
    void setViewTile(int x, int z) override {
        viewTile[0] = x;
        viewTile[1] = z;
    }
    void prepareLampShadows(int quality, int moving) override;
    void setIdleUploads(bool on, bool possible) override {
        idleUploadsOn = on;
        idleUploadsPossible = possible;
    }
    int idleUploads(qint64 cpuNs, qint64 gpuNs) override;
    // Textures released since the last frame leave with the resource sets
    // made with them (RhiTextures::takeRetired).
    void forgetRetiredTextures();
    // The resource sets made with any of these textures, forgotten before
    // the textures go (their addresses may come back as other textures').
    void forgetResourceSets(const QSet<QRhiTexture *> &gone);
    // Colour and depth, or depth only (a shadow map) when colorFormat is
    // UnknownFormat.
    bool createAttachments(Attachments &attachments, QRhiTexture::Format colorFormat,
                           const QSize &size, QRhiTexture::Flags colorFlags,
                           QRhiTexture::Format secondFormat = QRhiTexture::UnknownFormat,
                           QRhiTexture::Format thirdFormat = QRhiTexture::UnknownFormat,
                           QRhiTexture::Format fourthFormat = QRhiTexture::UnknownFormat);
    // The render targets of attachments whose textures are set.
    bool buildTargets(Attachments &attachments);
    // Whether the current target keeps OpenGL's row order.
    bool openGlRowTarget() const;
    // The matrix taking OpenGL clip space to this backend's for a target
    // in OpenGL's row order: such textures are sampled as under OpenGL.
    QMatrix4x4 openGlRowCorrection() const;
    // The clip space correction of the current target.
    QMatrix4x4 targetCorrection() const;
    // Switches to an offscreen target, cleared to clearColor, with a
    // viewport covering it.
    void beginOffscreen(int target, Attachments *attachments, const float *clearColor);
    // Mipmaps and convolution the environment map still needs, run when a
    // frame is recording.
    void runEnvironmentWork();
    void releaseAttachments(Attachments &attachments);
    bool ensureViewTarget(const QSize &size);
    // Whether the current target can be drawn into this frame.
    bool targetReady();
    TargetState &target();
    void flushTarget();
    void present();
    void drawPasses(RenderPass first, RenderPass last, bool consume);
    // A list's instances each drawn on its own in submission order (order
    // null), or in this draw order with runs of one packet instanced
    // (planGroups).
    // subset: in place of a null order, these instances only (indices).
    void recordInstances(const std::vector<DrawInstance> &instances, const std::vector<quint32> *order, int pass,
                         const std::vector<quint32> *subset = nullptr);
    // The environment cube's faces (task 17, 2026-11-11). A pass's draws
    // within the cube's limits, found once a frame for all the faces drawn
    // (each face still tests its frustum): indices into the pass's ordered
    // list, and its grouped list in draw order. Each face walked the whole
    // queue before: about 3,400 draws at CMK, most beyond the limits.
    struct LimitedPass {
        quint64 frame = ~quint64(0);
        std::vector<quint32> ordered;
        std::vector<quint32> grouped;
    };
    LimitedPass limitedPasses[PASS_COUNT];
    const LimitedPass &limitedPass(int pass);
    // The projections and the fog's level of detail: what changes from band
    // to band of the cube's faces. The cube's first band in a frame writes
    // every frame uniform (environmentUniformsFrame), its later ones these.
    void writeViewUniforms(RhiProgram *program);
    void applyViewUniforms();
    void applyBandUniforms();
    quint64 environmentUniformsFrame = ~quint64(0);
    // The texture slots that depend only on the frame (all but the item's
    // own, recordDraw), found for a program's first draw in a batch of draws
    // (recordInstances, recordCasters) and taken from it for the others:
    // nothing they depend on changes while a batch is recorded.
    struct SlotCache {
        const RhiProgram *program = nullptr;
        bool filled = false;
        QVarLengthArray<QRhiTexture *, 48> textures;
        QVarLengthArray<QRhiSampler *, 48> samplers;
        // The program's slots found for every draw (itemTextureSlot).
        QVarLengthArray<int, 16> itemSlots;
    };
    std::vector<SlotCache> slotCaches;
    size_t lastSlotCache = 0;
    bool slotBatch = false;
    SlotCache *slotCacheFor(const RhiProgram *program);
    struct SlotBatch {
        RhiRenderer &renderer;
        const bool outer;
        explicit SlotBatch(RhiRenderer &r) : renderer(r), outer(r.slotBatch) {
            for (SlotCache &cache : renderer.slotCaches)
                cache.filled = false;
            renderer.slotBatch = true;
        }
        ~SlotBatch() { renderer.slotBatch = outer; }
    };
    // vegetation: false draws the item as no vegetation whatever its
    // material (QueueRenderer::DrawInstance::vegetation: a train's parts).
    void recordDraw(RenderItem *item, const float *const *matrices, int count,
                    quint32 selectionId, int pass, int category, const quint32 *motions = nullptr,
                    bool vegetation = true);
    RhiProgram *programFor(const RenderItem *item, int pass, bool moving = false);
    // Moving instances' programs (task 38), after the kinds in programs
    // (RhiProgram::KIND_COUNT).
    enum MovingProgram { MovingMain = 7, MovingUnlit, MovingPbr };
    RhiProgram *variant(int index);
    void writeFrameUniforms(RhiProgram *program);
    // A shadow caster's alpha cut (writeItemUniforms).
    void shadowAlphaCut(const RenderItem *item, bool vegetation, float &cut, float &drop) const;
    void writeItemUniforms(RhiProgram *program, RenderItem *item, quint32 selectionId, bool vegetation);
    QRhiGraphicsPipeline *pipeline(const PipelineKey &key);
    QRhiShaderResourceBindings *bindings(const BindingKey &key);
    QRhiSampler *sampler(bool mipmaps, bool clamp, bool nearest = false);
    // Address modes: 0 repeat, 1 clamp to edge, 2 mirrored repeat.
    QRhiSampler *wrapSampler(bool mipmaps, int addressU, int addressV, bool nearest = false);
    // A library texture as a QRhi texture, uploading it when loaded; null
    // until then or when disabled.
    QRhiTexture *libraryTexture(int textureId, bool &mipmapped);
    // Copies the view for transmissive surfaces before the transmission
    // pass; returns the copy's mipmap levels, 0 without a copy.
    float copyFrameForTransmission();
    QRhiTexture *sceneCopy = nullptr;
    float sceneCopyLevels = 0.0f;
    // The frame and its depth for the water pass (the colour in sceneCopy);
    // returns the colour mipmap levels, 0 when water does not see the bed
    // (secondary views, core.rendering.water.depth off).
    float copyFrameForWater();
    bool copyDepthForWater();
    void releaseWaterDepth();
    float waterSceneLevels = 0.0f;
    struct WaterDepth {
        QRhiTexture *copy = nullptr;
        QRhiTextureRenderTarget *target = nullptr;
        QRhiRenderPassDescriptor *pass = nullptr;
        QRhiSampler *sampler = nullptr;
        QRhiShaderResourceBindings *bindings = nullptr;
        QRhiTexture *boundDepth = nullptr;
        QRhiGraphicsPipeline *pipeline = nullptr;
    } waterDepth;
    // HDR and bloom (task 24, RhiImage.cpp). The view draws into floats
    // when a tone curve is chosen; present() applies exposure, adds bloom
    // and maps the result to the frame. Bloom is made only from the glow
    // the lit shaders write (emitted light), never from bright pixels.
    QRhiTexture::Format viewFormat() const;
    int toneMapping() const;
    bool bloomEnabled() const;
    // Runs the bloom chain from the view's glow; the texture present()
    // adds, or null without bloom.
    QRhiTexture *renderBloom(QRhiCommandBuffer *cb);
    void releaseBloom();
    // Auto exposure (task 29; RhiImage.cpp). The view's log-average
    // luminance is measured (64 x 64, then 1 x 1) and read back a frame or
    // two later; the exposure follows it around the exposure of an ordinary
    // view (1 / sceneLight).
    ExposureControl exposureControl;
    bool plainImage = false;
    float warmth = 0.0f;
    bool inCab = false;
    // The air between the camera and surfaces with a physical sky
    // (Haze.glsl): the horizon's colour by the angle from the sun's
    // direction across the ground (display, greyed under an overcast as the
    // fog colour is), drawn again when the sun or the camera's height moves.
    struct Haze {
        float clear[8][3] = {};
        float ring[8][3] = {};
        // The sky's light from above (linear, cosine-weighted over the sky,
        // as the environment cube's roughest level straight up), clear and
        // greyed under an overcast: the shade's colour wherever the camera
        // stands (the cube's from under a platform roof was the roof's).
        float aboveClear[3] = {};
        float above[3] = {};
        float sun[2] = {1.0f, 0.0f};
        float drawnSun[3] = {};
        float drawnHeight = -1e9f;
        bool valid = false;
    } haze;
    // The lit shaders' hazeParams: camera altitude (km), the weather's haze
    // (1/km), on.
    void hazeParameters(float *out) const;
    bool exposureActive() const;
    // The scale of gamma-space light colours (sceneLight^(1/2.2)), 1 off.
    float sceneScaleDisplay() const;
    // The exposure (linear) the final pass applies besides the setting.
    float autoExposure() const;
    // The signals' glow scale: signals are to be seen, so with auto
    // exposure they keep the look the lamps' scale gives them, with the
    // exposure offset and a boost (task 29).
    float signalScale() const;
    void measureLuminance(QRhiCommandBuffer *cb);
    void releaseLuminance();
    struct Luminance {
        QRhiTexture *grid = nullptr;     // 64 x 64 log2 luminance
        QRhiTexture *mean = nullptr;     // 1 x 1
        QRhiTextureRenderTarget *gridTarget = nullptr;
        QRhiTextureRenderTarget *meanTarget = nullptr;
        QRhiRenderPassDescriptor *gridPass = nullptr;
        QRhiRenderPassDescriptor *meanPass = nullptr;
        QRhiShaderResourceBindings *gridBindings = nullptr;
        QRhiShaderResourceBindings *meanBindings = nullptr;
        QRhiGraphicsPipeline *gridPipeline = nullptr;
        QRhiGraphicsPipeline *meanPipeline = nullptr;
        QRhiSampler *linear = nullptr;
        QRhiSampler *nearest = nullptr;
        const QRhiTexture *boundView = nullptr;
        const QRhiTexture *boundDepth = nullptr;
        QRhiReadbackResult readback;
        bool pending = false;
        // The last measurement (log2 luminance, scene light).
        float measuredLog2 = 0.0f;
        bool measured = false;
        // The adapted correction (stops) around an ordinary view's exposure.
        float correction = 0.0f;
        // Measured frames to take the target at once after a snap (the
        // read-back lags).
        int snapFrames = 0;
        // Bumped by a snap: read-backs issued before it are dropped.
        int generation = 0;
        int pendingGeneration = 0;
    } luminance;
    struct Bloom {
        QSize viewSize;
        std::vector<QRhiTexture *> levels;
        // Per level: a target cleared by the downsample, and one the
        // upsample adds to.
        std::vector<QRhiTextureRenderTarget *> downTargets;
        std::vector<QRhiTextureRenderTarget *> upTargets;
        std::vector<QRhiRenderPassDescriptor *> passes;
        std::vector<QRhiShaderResourceBindings *> downBindings;
        std::vector<QRhiShaderResourceBindings *> upBindings;
        QRhiGraphicsPipeline *down = nullptr;
        QRhiGraphicsPipeline *up = nullptr;
        QRhiSampler *linear = nullptr;
    } bloom;
    // Glow of emitters drawn at their projected position (task 24): each
    // emissive emitter adds its glow to the main view's, spread over the four
    // pixels around it. A lens about a pixel across is drawn in one frame
    // and missed in the next; its own glow blinked, and bloom made the blink
    // a halo. Gathered with the lights, drawn in the view's pass with its
    // depth.
    struct GlowSplats {
        std::vector<LightGrid::Light> emitters;
        bool gathered = false;
        bool pending = false;
        // The main view's scene band: projection, fog and viewport.
        float projection[16] = {};
        float fogMatrix[16] = {};
        float camera[3] = {};
        float focal = 1.0f;
        float lod = 1.0f;
        float fogDensity = 1.0f;
        // The air's haze, as the lit shaders' (hazeParams).
        float haze[4] = {};
        QRhiViewport viewport;
        QRhiBuffer *instances = nullptr;
        quint32 capacity = 0;
        quint32 count = 0;
        QRhiBuffer *uniforms = nullptr;
        QRhiShaderResourceBindings *bindings = nullptr;
        QRhiGraphicsPipeline *pipeline = nullptr;
        QRhiRenderPassDescriptor *pipelinePass = nullptr;
        // Colour targets of the pass the pipeline was made for (3, or 4
        // with the velocity).
        int pipelineTargets = 0;
        // Gathered for the sky enclosure (task 27), and the map bound.
        bool enclosed = false;
        QRhiTexture *enclosureTexture = nullptr;
    } glowSplats;
    void gatherGlowSplats();
    void prepareGlowSplats();
    // targets: the pass's colour targets (the view's colour, ambient share,
    // glow and, when motion is tracked, velocity).
    bool uploadGlowSplats(QRhiResourceUpdateBatch *batch, QRhiRenderPassDescriptor *pass, int targets);
    void drawGlowSplats(QRhiCommandBuffer *cb);
    void releaseGlowSplats();
public:
    // The fragment shaders of present and bloom, for tests.
    static QList<QByteArray> imageShaders();
    // The glow splats' vertex and fragment shaders, for tests.
    static QList<QByteArray> glowSplatShaders();
private:
    QRhiBuffer *presentUniforms = nullptr;
    QRhiSampler *presentLinear = nullptr;
    QRhiTexture *presentBloomTexture = nullptr;
    QRhiTexture *dummyBlack = nullptr;
    // Clears the view's glow to black: a pass clears every colour output
    // with one colour, and the background colour must not glow.
    QRhiTextureRenderTarget *glowClear = nullptr;
    QRhiRenderPassDescriptor *glowClearPass = nullptr;
    // The velocity starts at no motion (task 38).
    QRhiTextureRenderTarget *velocityClear = nullptr;
    QRhiRenderPassDescriptor *velocityClearPass = nullptr;
    void releaseGlowClear();
    // Ambient occlusion (task 23, RhiAmbientOcclusion.cpp): GTAO from the
    // view's depth after the opaque passes, taken off the ambient light
    // share the lit shaders write as the view's second colour output.
    // Quality 0 is off.
    int ambientOcclusionQuality() const;
public:
    // The fragment shaders of the occlusion, blur and composite passes, for
    // tests.
    static QList<QByteArray> ambientOcclusionShaders();
private:
    void applyAmbientOcclusion();
    void releaseAmbientOcclusion();
    struct AmbientOcclusion {
        int quality = 0;
        QSize size;
        QRhiTexture *raw = nullptr;
        QRhiTexture *blurred = nullptr;
        QRhiTextureRenderTarget *rawTarget = nullptr;
        QRhiTextureRenderTarget *blurTarget = nullptr;
        QRhiTextureRenderTarget *compositeTarget = nullptr;
        QRhiRenderPassDescriptor *rawPass = nullptr;
        QRhiRenderPassDescriptor *blurPass = nullptr;
        QRhiRenderPassDescriptor *compositePass = nullptr;
        QRhiBuffer *uniforms = nullptr;
        QRhiSampler *nearest = nullptr;
        QRhiSampler *linear = nullptr;
        QRhiShaderResourceBindings *aoBindings = nullptr;
        QRhiShaderResourceBindings *blurBindings = nullptr;
        QRhiShaderResourceBindings *compositeBindings = nullptr;
        QRhiGraphicsPipeline *aoPipeline = nullptr;
        QRhiGraphicsPipeline *blurPipeline = nullptr;
        QRhiGraphicsPipeline *compositePipeline = nullptr;
    } ambientOcclusion;
    bool createAmbientOcclusion(int quality);
    // Whether this frame's main view has had its occlusion.
    bool ambientOcclusionApplied = false;
    // The main view's scene band: projection terms (x and y scale, near,
    // far) and its slice of the depth range, for reading its depth back.
    bool sceneProjectionValid = false;
    float sceneProjection[4] = {1.0f, 1.0f, 0.2f, 1000.0f};
    float sceneDepthRange[2] = {0.0f, 1.0f};
    // Local lights of the frame (task 21), binned once before the first
    // view draws and read by every view.
    void prepareLights();
    void releaseLights();
public:
    static QList<QByteArray> skyShaders();
private:
    // Physical sky (RhiSky.cpp).
    struct SkyResources {
        QRhiTexture *transmittance = nullptr;
        QRhiTexture *multiple = nullptr;
        QRhiTexture *view = nullptr;
        QRhiTexture::Format tableFormat = QRhiTexture::RGBA16F;
        QRhiTextureRenderTarget *viewTarget = nullptr;
        QRhiRenderPassDescriptor *viewPass = nullptr;
        QRhiBuffer *viewUniforms = nullptr;
        QRhiSampler *linear = nullptr;
        QRhiShaderResourceBindings *viewBindings = nullptr;
        QRhiGraphicsPipeline *viewPipeline = nullptr;
        // One per sky pass in a frame (a frame may draw several cube faces):
        // a dynamic buffer holds its last values for the whole frame.
        struct Use {
            QRhiBuffer *uniforms = nullptr;
            QRhiShaderResourceBindings *bindings = nullptr;
        };
        std::vector<Use> uses;
        size_t usesThisFrame = 0;
        std::vector<std::pair<QRhiRenderPassDescriptor *, QRhiGraphicsPipeline *>> pipelines;
        bool tablesUploaded = false;
        bool viewRendered = false;
    } skyResources;
    float skyInverse[TargetCount][16] = {};
    // Projection x camera rotation (the clouds' reprojection).
    float skyForward[TargetCount][16] = {};
    // The main view's distant band far plane (m).
    float distantFar = 10000.0f;
    bool skyInverseValid[TargetCount] = {};
    // The main view's directions where no sky band gives them
    // (setViewDirections: the Shape Viewer's exhaust); the sky's, fog's,
    // clouds' and shafts' passes still see no sky.
    float viewInverse[16] = {};
    bool viewInverseValid = false;
    bool skyFor(int which) const;
    bool createSkyResources();
    void releaseSkyResources();
    void setSkyInverse(const float *projection, const float *viewMatrix);
    void drawSky(QRhiCommandBuffer *cb, Attachments &attachments, QRhiResourceUpdateBatch *&updates);
public:
    static QList<QByteArray> cloudShaders();
private:
    // Volumetric clouds (RhiClouds.cpp).
    Clouds clouds;
    bool cloudsApplied = false;
    // A view's own clouds: the march, the image built from it over frames
    // and the composite into the view. The main view's are part of
    // CloudResources; the water reflection and each environment cube face
    // have their own.
    struct CloudView {
        // The march (one texel per update block) and the cloud image.
        QSize size;
        QSize imageSize;
        QRhiBuffer *uniforms = nullptr;
        QRhiBuffer *updateUniforms = nullptr;
        quint32 updateStride = 0;
        QRhiTexture *march = nullptr;
        // The finished cloud image (the history alternates): the composite
        // and the light shafts read it.
        QRhiTexture *image = nullptr;
        // Where the clouds of each pixel are (front, mean distance, layer,
        // each times their cover, and the cover): from the march, kept with
        // the image's history; the composite tests the scene's depth against
        // it, the history follows each pixel's own cloud.
        QRhiTexture *marchDepth = nullptr;
        QRhiTexture *historyDepth[2] = {};
        QRhiTexture *imageDepth = nullptr;
        QRhiTextureRenderTarget *marchTarget = nullptr;
        QRhiRenderPassDescriptor *marchPass = nullptr;
        QRhiShaderResourceBindings *marchBindings = nullptr;
        QRhiGraphicsPipeline *marchPipeline = nullptr;
        // The march for heavy weather (long steps in deep layers split, storm
        // clouds' towers and anvils, rain under the clouds), used while deep
        // is set (such layers, clouds or rain in the weather): its larger
        // code slows every view a little.
        QRhiGraphicsPipeline *marchDeepPipeline = nullptr;
        bool deep = false;
        QRhiTexture *history[2] = {};
        QRhiTextureRenderTarget *historyTargets[2] = {};
        QRhiRenderPassDescriptor *historyPasses[2] = {};
        QRhiShaderResourceBindings *temporalBindings[2] = {};
        QRhiGraphicsPipeline *temporalPipeline = nullptr;
        int current = 0;
        // The update pass (pixel of each block) the next run starts with.
        int nextPass = 0;
        bool historyValid = false;
        float previous[16] = {};
        bool previousValid = false;
        double lastEast = 0.0;
        double lastNorth = 0.0;
        // The layers' drift at the last frame (m east, north).
        float lastDrift[3][2] = {};
        bool driftValid = false;
        QRhiTexture *compositeColor = nullptr;
        QRhiTextureRenderTarget *compositeTarget = nullptr;
        QRhiRenderPassDescriptor *compositePass = nullptr;
        QRhiShaderResourceBindings *compositeBindings[2] = {};
        QRhiGraphicsPipeline *compositePipeline = nullptr;
        // Off where another view's pipelines are used (the cube's faces
        // share face 0's).
        bool ownsPipelines = true;
    };
    struct CloudResources : CloudView {
        int quality = 0;
        QRhiTexture *shape = nullptr;
        QRhiTexture *detail = nullptr;
        QRhiTexture *curl = nullptr;
        QRhiTexture *blue = nullptr;
        QRhiResourceUpdateBatch *pendingUploads = nullptr;
        QRhiTexture *weather = nullptr;
        quint64 weatherRevision = ~0ull;
        QRhiTexture *coverNear = nullptr;
        QRhiTexture *coverFar = nullptr;
        QRhiTextureRenderTarget *coverTargets[2] = {};
        QRhiRenderPassDescriptor *coverPasses[2] = {};
        QRhiBuffer *coverUniforms[2] = {};
        QRhiShaderResourceBindings *coverBindings[2] = {};
        QRhiGraphicsPipeline *coverPipeline = nullptr;
        std::vector<double> coverKey;
        // What the cloud shadow map was last drawn for.
        std::vector<double> shadowKey;
        int frame = 0;
        // The main view's march parameters as last written: the reflection
        // and the cube, drawn before this frame's are, take them with their
        // own views.
        std::vector<float> parameters;
        QRhiSampler *linear = nullptr;
        QRhiSampler *nearest = nullptr;
        QRhiSampler *repeat = nullptr;
        QRhiTexture *shadow = nullptr;
        QRhiTextureRenderTarget *shadowTarget = nullptr;
        QRhiRenderPassDescriptor *shadowPass = nullptr;
        QRhiGraphicsPipeline *shadowPipeline = nullptr;
        bool shadowValid = false;
        // The shadow map's centre per layer (low, mid) on that layer's own
        // ground, its drift taken off (m east, north): the map drifts with
        // the layer between draws.
        double shadowCentre[2][2] = {};
        // The centres moved back to the camera: the map is drawn there
        // before the view reads it.
        bool shadowPlaced = false;
        // The sky's light through the clouds around the camera: what they
        // let through straight down over the shadow map's extent (64 x 64),
        // then their cover and the mean of what they let through, read back
        // after the shadow map is drawn (cloudSkyLight).
        QRhiTexture *skyLight = nullptr;
        QRhiTextureRenderTarget *skyLightTarget = nullptr;
        QRhiRenderPassDescriptor *skyLightPass = nullptr;
        QRhiGraphicsPipeline *skyLightPipeline = nullptr;
        QRhiTexture *skyMean = nullptr;
        QRhiTextureRenderTarget *skyMeanTarget = nullptr;
        QRhiRenderPassDescriptor *skyMeanPass = nullptr;
        QRhiShaderResourceBindings *skyMeanBindings = nullptr;
        QRhiGraphicsPipeline *skyMeanPipeline = nullptr;
        QRhiReadbackResult skyReadback;
        bool skyWanted = false;
        bool skyPending = false;
        bool skyValid = false;
        float skyCover = 0.0f;
        float skyThrough = 1.0f;
    } cloudResources;
    // The share of the clear sky's light (linear) the ground gets with the
    // clouds overhead: the open sky, the light through the clouds, and the
    // sun's light their sides scatter down into a broken field; 1 without
    // clouds. The ambient takes it.
    float cloudSkyLight() const;
    bool cloudsPrepared = false;
    // The clouds in the water reflection: their own image at a quarter of
    // the main view's pixels (the reflection has a quarter of the view's).
    CloudView reflectionClouds;
    bool reflectionCloudsApplied = false;
    // The environment cube's clouds, per face (task 28): a preset below
    // Low, as the cube is read blurred.
    CloudView environmentClouds[6];
    int environmentFace = -1;
    bool environmentCloudsApplied = false;
    // The cameras' and mirrors' clouds (renderer task 53), by their view's
    // handle, at the cube's preset (the views take the cube's values for
    // now): the first made owns the pipelines the others use, all freed
    // with it.
    std::unordered_map<unsigned int, CloudView> viewClouds;
    unsigned int viewCloudsOwner = 0;
    bool viewCloudsApplied = false;
    // A view's clouds (0: every view's).
    void releaseViewClouds(unsigned int handle = 0);
    // Each target's scene band projection scale (x, y), for the clouds.
    float bandScale[TargetCount][2] = {};
    bool createCloudView(CloudView &v, const QSize &viewSize, int pixels, QRhiTexture *color,
                         QRhiTexture *glow, QRhiTexture *depth, int colorLayer = 0,
                         const CloudView *share = nullptr);
    void releaseCloudView(CloudView &v);
    void releaseEnvironmentClouds();
    void writeCloudUpdates(CloudView &v, QRhiResourceUpdateBatch *updates);
    void runCloudView(CloudView &v, QRhiCommandBuffer *cb, const QSize &viewSize, QRhiResourceUpdateBatch *updates,
                      int passes);
    // The clouds of the reflection or a cube face, after its opaque passes.
    void applySecondaryClouds();
    void applyViewClouds(CloudView &v, int target, const Attachments &attachments, int colorLayer, int pixels,
                         int steps, int lightSteps, int passes, const CloudView *share);
    // The sky enclosure maps (task 27): near, and far behind it; each also
    // seen from below.
    Attachments enclosureMap;
    Attachments enclosureFarMap;
    Attachments enclosureBottomMap;
    Attachments enclosureFarBottomMap;
    SkyEnclosure enclosure;
    bool enclosureDrawn = false;
    bool enclosureFarDrawn = false;
    // How open the sky is around each point of the near and the far map.
    struct EnclosureOpenness {
        QRhiTexture *texture = nullptr;
        QRhiTextureRenderTarget *target = nullptr;
        QRhiRenderPassDescriptor *pass = nullptr;
        QRhiBuffer *uniforms = nullptr;
        QRhiShaderResourceBindings *bindings = nullptr;
        const QRhiTexture *boundTop = nullptr;
        const QRhiTexture *boundBottom = nullptr;
        // The terrain's heights under the map (finishSkyEnclosure).
        QRhiTexture *ground = nullptr;
        const QRhiTexture *boundGround = nullptr;
        bool valid = false;
    } enclosureOpen[2];
    QRhiGraphicsPipeline *opennessPipeline = nullptr;
    bool enclosureTarget(int which) const;
    void releaseEnclosureOpenness();
    void recordCasters(int statsSlot);
    bool cloudShadowPlane(float &altitude) const;
    // The cloud shadow map's extent (km) and texels per side.
    static constexpr float CloudShadowExtent = 14.0f;
    static constexpr int CloudShadowSize = 512;
    // A layer's (0 low, 1 mid) cloud shadow map centre now: its offset from
    // the camera (m east, north) and its place in the view's space (x, z).
    void cloudShadowOffset(int layer, double &east, double &north) const;
    void cloudShadowCentre(int layer, float &x, float &z) const;
    // The weather texture's and the far cover map's places about the camera
    // (as the march takes them: weatherMap, farMap) and the low and mid
    // layers' shifts since drawn (km): the light shafts' far cloud shadows.
    bool cloudFarMaps(float *weatherMap, float *farMap, float *shift) const;
    // The same with the near cover map, the low layer's shift since drawn
    // and the rain's slant (km aside a km of fall): the fog volume's rain.
    bool cloudRainMaps(float *weatherMap, float *nearMap, float *shift) const;
    // Moves a layer's map back near the camera when it has drifted too far,
    // before the frame's draws take its place.
    void placeCloudShadow();
    // The planet radius of the cloud shell (km): smaller than the Earth's,
    // so the clouds reach the horizon within the weather around the camera.
    float cloudShellRadius() const;
    // Extra samples a march ray of so many steps may take in deep layers
    // (none without such layers).
    float deepSamples(int steps) const;
    // The clouds' light (task 31): towards it (normalized) and its light
    // relative to the sun's. The sun, also under the horizon while it still
    // reaches the clouds; then the moon, fading in.
    void cloudLight(float *direction, float *colour) const;
    // The layers' moves since the view's last frame (km east, north: low and
    // mid; high) and the low layer's middle height (km), for its history;
    // the cloud shell's radius (km).
    void cloudMotion(CloudView &v, float *motion, float *motionHigh);
    void writeCloudShadowUniforms(RhiProgram *program);
    void prepareClouds(QRhiCommandBuffer *cb, QRhiResourceUpdateBatch *&updates);
public:
    static QList<QByteArray> lightShaftShaders();
private:
    // Screen-space light shafts (RhiLightShafts.cpp).
    struct LightShafts {
        QSize size;
        QRhiTexture *viewColor = nullptr;
        QRhiTexture *cloudTexture = nullptr;
        QRhiTexture *white = nullptr;
        QRhiResourceUpdateBatch *whiteUpload = nullptr;
        QRhiTexture *mask = nullptr;
        QRhiTexture *blurred = nullptr;
        QRhiTextureRenderTarget *maskTarget = nullptr;
        QRhiTextureRenderTarget *blurTarget = nullptr;
        QRhiTextureRenderTarget *addTarget = nullptr;
        QRhiRenderPassDescriptor *maskPass = nullptr;
        QRhiRenderPassDescriptor *blurPass = nullptr;
        QRhiRenderPassDescriptor *addPass = nullptr;
        QRhiShaderResourceBindings *maskBindings = nullptr;
        QRhiShaderResourceBindings *blurBindings = nullptr;
        QRhiShaderResourceBindings *addBindings = nullptr;
        QRhiGraphicsPipeline *maskPipeline = nullptr;
        QRhiGraphicsPipeline *blurPipeline = nullptr;
        QRhiGraphicsPipeline *addPipeline = nullptr;
        QRhiBuffer *uniforms = nullptr;
        QRhiSampler *linear = nullptr;
        // Volumetric (step 8).
        QRhiBuffer *volumeUniforms = nullptr;
        QRhiShaderResourceBindings *volumeBindings = nullptr;
        QRhiShaderResourceBindings *volumeAddBindings = nullptr;
        QRhiGraphicsPipeline *volumePipeline = nullptr;
        QRhiGraphicsPipeline *volumeAddPipeline = nullptr;
        const QRhiTexture *volumeCloudMap = nullptr;
        // The far maps: static, vegetation's and what moves (task 48).
        const QRhiTexture *volumeSunMap = nullptr;
        const QRhiTexture *volumeVegetationMap = nullptr;
        const QRhiTexture *volumeDynamicMap = nullptr;
        const QRhiTexture *volumeShadeMap = nullptr;
        const QRhiTexture *volumeWeather = nullptr;
        const QRhiTexture *volumeFarCover = nullptr;
        const QRhiTexture *volumeBlue = nullptr;
        // The march's result read by its mips: the surroundings' average.
        QRhiSampler *mipLinear = nullptr;
    } lightShafts;
    bool shaftsApplied = false;
public:
    // The fog's passes (RhiFog.cpp), for tests: the injection and the
    // integration (compute), the sky's (fragment).
    static QList<QByteArray> fogShaders();
    // The falling drops' vertex and fragment shaders (RhiRain.cpp), for tests.
    static QList<QByteArray> rainShaders();
    static QList<QByteArray> exhaustShaders();
    // Motion blur's passes (RhiMotionBlur.cpp), for tests: the blur vector,
    // blocks, tiles, neighbours, the gather.
    static QList<QByteArray> motionBlurShaders();
    // TAA's resolve (RhiTemporal.cpp), for tests.
    static QList<QByteArray> temporalShaders();
    void setFog(const Fog &fog) override;
private:
    // Fog lying on the ground (task 33, RhiFog.cpp). A volume of cells over
    // the main view (froxels): x and y by the screen, slices by the distance,
    // spaced evenly in its logarithm from 1 m to the far end. Each frame,
    // before the view's geometry, a compute pass fills every cell with the
    // fog's density there (the weather's fog where the floor map pools it)
    // and the light it scatters (the sun through the shadow maps and the
    // cloud shadow map, the sky), blended with last frame's cells moved with
    // the camera; a second sums each column front to back into the light
    // added and the share let through. The lit shaders read it at their
    // fragments (Haze.glsl), the sky and the clouds behind it a pass after
    // the clouds' composite. Vulkan and Direct3D 11 (compute); off elsewhere.
    Fog fog;
    struct FogResources {
        int quality = 0;
        QSize viewSize;
        int width = 0, height = 0, slices = 0;
        // The cells of this frame and the last (alternating), the sums.
        QRhiTexture *scatter[2] = {};
        QRhiTexture *integrated = nullptr;
        // The lamps' and signals' light in the cells, this frame's only.
        QRhiTexture *lamps = nullptr;
        QRhiTexture *floor = nullptr;
        quint64 floorRevision = ~0ull;
        // The highest fog top on the map, for the map and depth it was found for.
        float highestTop = 0.0f;
        quint64 topRevision = ~0ull;
        float topDepth = -1.0f;
        float topPooling = -1.0f;
        QRhiBuffer *uniforms = nullptr;
        QRhiSampler *linear = nullptr;
        QRhiShaderResourceBindings *injectBindings[2] = {};
        QRhiShaderResourceBindings *integrateBindings[2] = {};
        QRhiComputePipeline *inject = nullptr;
        QRhiComputePipeline *integrate = nullptr;
        // The maps the injection's bindings hold (shadow maps, the cloud
        // shadow map, the terrain's shade, the lamps' and the signals' grids
        // come and go).
        const QRhiTexture *boundMaps[25] = {};
        int current = 0;
        bool historyValid = false;
        float previousForward[16] = {};
        float previousCamera[3] = {};
        // The scale of the light in the cells last frame (0: none yet).
        float cellScale = 0.0f;
        // How far the fog had drifted last frame (world metres east, north).
        double previousDrift[2] = {0.0, 0.0};
        unsigned frame = 0;
        // The sky and the clouds behind the fog.
        QRhiBuffer *skyUniforms = nullptr;
        QRhiTextureRenderTarget *skyTarget = nullptr;
        QRhiRenderPassDescriptor *skyPass = nullptr;
        QRhiShaderResourceBindings *skyBindings = nullptr;
        QRhiGraphicsPipeline *skyPipeline = nullptr;
        const QRhiTexture *skyViewColor = nullptr;
        // A copy of the view, which the sky's pass reads under the fog.
        QRhiTexture *skyUnder = nullptr;
        // This frame's volume is filled; the sky has its fog; the volume
        // has been filled once (until then the lit shaders take none).
        bool ready = false;
        bool skyApplied = false;
        bool filled = false;
        bool unsupported = false;
    } fogResources;
    // A volume letting everything through, where a lit shader has no fog.
    QRhiTexture *dummy3D = nullptr;
    // Whether the main view has fog this frame.
    bool fogWanted() const;
    // The volume's quality: the fog's, or Low for rain alone with the fog
    // off; whether it carries rain.
    int fogQuality() const;
    bool fogRain() const;
    // Whether the volume holds the weather's fog (not rain alone).
    bool fogFogged() const;
    // Rain and snow falling near the camera (RhiRain.cpp), before the UI.
    void applyRain();
    void releaseRain();
    // Motion blur (task 38, RhiMotionBlur.cpp): after the rain, before the
    // UI.
    void applyMotionBlur();
    void releaseMotionBlur();
    // TAA (task 39, RhiTemporal.cpp): after the scene's composites, before
    // the rain and motion blur; then the editor's overlays, kept from the
    // scene band without the jitter.
    void applyTemporal();
    void resolveTemporal();
    void releaseTemporal();
    bool overlaysAfterTemporal() const;
    void drawDeferredOverlays();
    bool temporalApplied = false;
    // This frame's view gave its motion (the 3D view's paint; not the map,
    // the selection pass): TAA's jitter and resolve only then.
    bool viewMotionTaken = false;
    float overlayProjection[16];
    bool overlayProjectionValid = false;
    struct TemporalResources {
        const QRhiTexture *viewColor = nullptr;
        QSize size;
        bool failed = false;
        bool historyValid = false;
        int current = 0;
        QRhiTexture *history[2] = {};
        // The 3 x 3's nearest distance (m) with each history; negative for a
        // moving instance's.
        QRhiTexture *historyDepth[2] = {};
        QRhiBuffer *uniforms = nullptr;
        // Targets: history 0, history 1, the view; pipelines: the resolve
        // into history 0 and 1, the sharpening from history 0 and 1.
        QRhiTextureRenderTarget *targets[3] = {};
        QRhiRenderPassDescriptor *passes[3] = {};
        QRhiShaderResourceBindings *bindings[4] = {};
        QRhiGraphicsPipeline *pipelines[4] = {};
    } temporal;
    // The velocity's (view.color4): half floats, the whole motion and the
    // blur's (half normalized device units).
    QRhiTexture::Format velocityFormat() const { return QRhiTexture::RGBA16F; }
    bool motionBlurApplied = false;
    bool viewMotionUsed = false;
    struct MotionBlurResources {
        const QRhiTexture *viewColor = nullptr;
        const QRhiTexture *viewGlow = nullptr;
        QSize size;
        bool failed = false;
        QRhiTexture *blur = nullptr;
        QRhiTexture *blocks = nullptr;
        QRhiTexture *tiles = nullptr;
        QRhiTexture *neighbours = nullptr;
        QRhiTexture *colorCopy = nullptr;
        QRhiTexture *glowCopy = nullptr;
        // The gather's jitter (CloudNoise::blue, 64 x 64).
        QRhiTexture *blue = nullptr;
        bool blueUploaded = false;
        QRhiBuffer *uniforms = nullptr;
        QRhiTextureRenderTarget *targets[5] = {};
        QRhiRenderPassDescriptor *passes[5] = {};
        QRhiShaderResourceBindings *bindings[5] = {};
        QRhiGraphicsPipeline *pipelines[5] = {};
    } motionBlur;
    struct RainResources {
        QRhiBuffer *uniforms = nullptr;
        QRhiTextureRenderTarget *target = nullptr;
        QRhiRenderPassDescriptor *pass = nullptr;
        QRhiShaderResourceBindings *bindings = nullptr;
        QRhiGraphicsPipeline *pipeline = nullptr;
        QRhiTexture *viewColor = nullptr;
        QRhiTexture *viewDepth = nullptr;
        QRhiTexture *cover = nullptr;
        QRhiTexture *coverFar = nullptr;
        QElapsedTimer clock;
    } rainResources;
    bool rainApplied = false;
    // Smoke and steam (task 41, RhiExhaust.cpp): ExhaustParticles' particles
    // in the main view, after its opaque passes: their light at their centres
    // (a pass of the scene's shading, one texel a particle), then each a soft
    // sphere of noisy density, back to front, in a target of half the view's
    // size (High: the view's), composited over the view by depth.
    struct ExhaustResources {
        QRhiTexture *noise = nullptr;
        QRhiSampler *noiseSampler = nullptr;
        QRhiSampler *nearest = nullptr;
        QRhiSampler *linear = nullptr;
        // The noise's upload, until the first frame's particles take it.
        QRhiResourceUpdateBatch *uploads = nullptr;
        // Centres and radii, matter, tints: 256 particles a row.
        QRhiTexture *particles[3] = {};
        // The plume seen from the sun: each puff's optical depth added, with
        // its depth's first two moments (the plume's depth before a puff).
        QRhiTexture *sunMap = nullptr;
        QRhiTextureRenderTarget *sunTarget = nullptr;
        QRhiRenderPassDescriptor *sunPass = nullptr;
        QRhiBuffer *sunUniforms = nullptr;
        QRhiShaderResourceBindings *sunBindings = nullptr;
        QRhiGraphicsPipeline *sunPipeline = nullptr;
        // Their light (ExhaustLight.fs): the sun's, the sky's, the fog's, the
        // air's.
        QRhiTexture *light[5] = {};
        QRhiTextureRenderTarget *lightTarget = nullptr;
        QRhiRenderPassDescriptor *lightPass = nullptr;
        RhiProgram *lightProgram = nullptr;
        QRhiBuffer *lightUniforms = nullptr;
        QRhiShaderResourceBindings *lightBindings = nullptr;
        // The textures and samplers its bindings hold (the frame's change).
        std::vector<QRhiTexture *> lightTextures;
        std::vector<QRhiSampler *> lightSamplers;
        QRhiGraphicsPipeline *lightPipeline = nullptr;
        // The puffs drawn: the plume's nearest dense surface (a pass before
        // their colour), their colour and coverage; the view's size over
        // scale.
        QSize size;
        int scale = 0;
        QRhiTexture *image = nullptr;
        QRhiTexture *front = nullptr;
        QRhiTextureRenderTarget *frontTarget = nullptr;
        QRhiRenderPassDescriptor *frontPass = nullptr;
        QRhiGraphicsPipeline *frontPipeline = nullptr;
        QRhiTextureRenderTarget *imageTarget = nullptr;
        QRhiRenderPassDescriptor *imagePass = nullptr;
        QRhiBuffer *drawUniforms = nullptr;
        QRhiShaderResourceBindings *drawBindings = nullptr;
        // The front pass's: drawBindings' layout, a placeholder for the
        // front (binding 12), which that pass draws into and never reads.
        QRhiShaderResourceBindings *frontBindings = nullptr;
        QRhiGraphicsPipeline *drawPipeline = nullptr;
        QRhiTexture *viewColor = nullptr;
        QRhiTexture *viewDepth = nullptr;
        QRhiTextureRenderTarget *compositeTarget = nullptr;
        QRhiRenderPassDescriptor *compositePass = nullptr;
        QRhiBuffer *compositeUniforms = nullptr;
        QRhiShaderResourceBindings *compositeBindings = nullptr;
        QRhiGraphicsPipeline *compositePipeline = nullptr;
        bool failed = false;
        // This frame's: the puffs (the particles, with copies filling the gaps
        // between an even flow's), those drawn far to near, then those out of
        // view shading them; their texels.
        struct Puff {
            float position[3];
            float radius;
            float matter[4];  // steam's and smoke's extinction, place in the noise, age
            float tint[3];
        };
        std::vector<Puff> puffs;
        std::vector<int> order;
        std::vector<float> keys;
        std::vector<char> drawn;
        std::vector<float> data[3];
    } exhaustResources;
    int exhaustQuality = 1;
    bool exhaustApplied = false;
    void applyExhaust();
    bool createExhaust();
    bool createExhaustImage();
    void releaseExhaust();
    // The texture and sampler of a program's slot that depends on the frame
    // only (recordDraw, the exhaust's light pass); false for an item's own.
    bool frameSlot(int binding, int type, QRhiTexture *&texture, QRhiSampler *&sampler);
    bool createFog(int quality, const QSize &viewSize);
    void releaseFog();
    // The volume, before the main view's geometry, which reads it.
    void prepareFog(QRhiCommandBuffer *cb, QRhiResourceUpdateBatch *&updates);
    // The sky and the clouds behind the fog, after the clouds' composite.
    void applySkyFog();
    // The lit shaders' fog uniforms (Haze.glsl).
    void writeFogUniforms(RhiProgram *program);
    // The volume's sums of light to the scene's.
    float fogLightScale() const;
    // The view's directions to the volume's x and y (0-1, its y sign in).
    void fogForward(float *out) const;
    // The patches' place (the floor map's corner in world metres, wrapped;
    // patchiness) and drift (wrapped), for the shaders' noise.
    void fogPatchPlace(float patches[4], float drift[4]) const;
    // The volume's slices: nearest and farthest distance (m).
    static constexpr float FogNear = 1.0f;
    static constexpr float FogFar = 10000.0f;
public:
    void setTerrainShade(const TerrainShade &shade) override;
private:
    // The terrain's shade of a low sun or moon past the shadow maps: its map
    // as a texture of the tops (half floats from the map's reference
    // height), read by the lit shaders (ShadowSampling.glsl), the volumetric
    // light shafts and the fog's light.
    TerrainShade terrainShade;
    struct ShadeResources {
        QRhiTexture *texture = nullptr;
        quint64 revision = ~0ull;
        float reference = 0.0f;
        bool filled = false;
    } shadeResources;
    // A changed map, uploaded in the frame's first pass, before anything
    // reads it.
    void prepareTerrainShade(QRhiResourceUpdateBatch *updates);
    void releaseTerrainShade();
    bool terrainShadeReady() const;
    // The map's place in the view: its north-west corner (x, z), size (m),
    // the view's y less heights above sea level; on, the tops' reference
    // height, 1 / the light's fading band (m), 0.
    void terrainShadePlace(float place[4], float params[4]) const;
    bool createLightShafts(QRhiTexture *cloudTexture);
    void applyLightShafts();
    void applyVolumetricShafts(const QVector3D &sunDirection, float elevation);
    void releaseLightShafts();
    bool cloudsWanted() const;
    bool createCloudVolumes();
    bool createCloudResources(const QSize &viewSize, int quality);
    void applyClouds();
    void releaseCloudBuffers();
    // The maps the views share (weather, cover, shadow, the sky's light).
    bool createSharedCloudMaps();
    // The main view's own cloud resources, for a new view target: the shared
    // maps and what they hold stay.
    void releaseMainCloudView();
    void releaseCloudResources();
    void writeLightUniforms(RhiProgram *program);
    LightGrid lightGrid;
    std::vector<LightGrid::Light> frameLights;
    bool lightsPrepared = false;
    // The frame's lights as the lamps and the scene take them.
    void gatherFrameLights(std::vector<LightGrid::Light> &lights, bool carsOnly = false);
    // The lamps' static shadow maps (task 46): layers of R16F (or R32F)
    // arrays holding 1 - depth (floats are finest near 0), each a lamp's
    // depth seen from it, drawn once and kept while its array has room. Two
    // sets: fine maps for the lamps nearest the camera, coarse ones for the
    // others. QRhi draws into no layer of a depth texture: a colour layer,
    // the set's depth texture for the test. A lamp is kept by its place in
    // the world (lampShadowKey).
    struct LampShadowSet {
        QRhiTexture *array = nullptr;
        QRhiTexture *depth = nullptr;
        std::vector<Attachments> targets;
        std::vector<quint64> owners;
        int size = 0;
        QRhiTexture::Format format = QRhiTexture::UnknownFormat;
        // The moving trains over the maps (task 46 A): the layers from
        // tileBase on are tiles, a lamp's each that reaches a car its map
        // does not hold: its map copied in (through staging: QRhi copies
        // between two textures, not within one) and the cars' boxes drawn
        // over it (the colour's maximum, no depth), each frame or every
        // other. The lights read a tile as any layer: one code path (a
        // branch of its own cost 1.3 ms at the standing EMU at Prudnik).
        int tileBase = 0;
        std::vector<Attachments> tileTargets;
        std::vector<quint64> tileOwners;
        // The cars' own point lamps' cubes (task 46 C): CubeFaces layers a
        // cube from cubeBase on (after the maps, before the tiles), each
        // slot's lamp.
        int cubeBase = 0;
        std::vector<quint64> cubeOwners;
        // The world point lamps' cube tiles (task 57): CubeFaces layers a
        // tile from cubeTileBase on (after the tiles), each a lamp's whose
        // cube reaches a moving car or a person: its cube's faces copied in,
        // the movers drawn over the faces seeing them. Kept from frame to
        // frame: a face copied again only when it held movers or its cube
        // was drawn again.
        int cubeTileBase = 0;
        std::vector<Attachments> cubeTileTargets;
        std::vector<quint64> cubeTileOwners;
        QRhiTexture *staging = nullptr;
    };
    static constexpr int LampShadowSets = 2;
    static constexpr int LampTilesMost = 64;
    LampShadowSet lampShadowSets[LampShadowSets];
    struct LampShadow {
        int layer[LampShadowSets] = {-1, -1};
        bool drawn[LampShadowSets] = {false, false};
        // Static casters within its reach changed since it was drawn (still
        // used until drawn again), or were loading when it was.
        bool stale[LampShadowSets] = {false, false};
        bool incomplete[LampShadowSets] = {false, false};
        // It had a map to show (drawn in either set) last frame.
        bool shown = false;
        // A moving lamp's (a train's head lamp): known by its car and its
        // order there, its map drawn each frame with the moving cars, no
        // tile (task 46 A).
        bool moving = false;
        // A car's own lamp's (task 46 C): known by its car and the light,
        // its map in the car's frame drawn with the car alone, kept while
        // the car draws the same (content), moved with the car (carLocal:
        // the map's matrix times the car's box when drawn), no tile.
        bool car = false;
        quint64 content = 0;
        float carLocal[16] = {};
        // A car's own point lamp's cube (task 46 C): its set and slot
        // (-1 none), drawn, stale (its car draws something else: still
        // used until drawn again, else the lamp flashed unshadowed), the
        // frame it was drawn and the last frame it was wanted.
        bool cube = false;
        int cubeSet = -1;
        int cubeSlot = -1;
        bool cubeDrawn = false;
        bool cubeStale = false;
        quint64 cubeDrawnFrame = 0;
        quint64 cubeWanted = 0;
        // A world point lamp's cube (task 57; cube, not car): the faces of
        // the drawing under way (a bit a face, drawn over frames), and
        // casters in its reach loading when one was drawn (drawn again once
        // they have come).
        int cubeFaces = 0;
        bool cubeIncomplete = false;
        // Its cube tile (task 57): the tile (-1 none), the frame it was last
        // drawn, the faces holding movers there (copied again next time),
        // the cube's drawing it was copied from (cubeVersion: one more a face
        // drawn), and the standing cars its cube holds (no boxes for them).
        int cubeTile = -1;
        quint64 cubeTileFrame = 0;
        int cubeTileFaces = 0;
        quint64 cubeVersion = 0;
        quint64 cubeTileVersion = 0;
        std::vector<const void *> cubeCars;
        // The standing cars drawn into its map of each set: their boxes are
        // left out of its light (the map shadows them).
        std::vector<const void *> cars[LampShadowSets];
        // Its tile over the moving trains (task 46 A): the set (-1 none), the
        // tile there and the frame it was last drawn.
        int tileSet = -1;
        int tile = -1;
        quint64 tileFrame = 0;
        // The last frame it wanted a map of each set.
        quint64 wanted[LampShadowSets] = {0, 0};
        quint64 usedFrame = 0;
        // Its place in the world and its reach.
        double world[3] = {0.0, 0.0, 0.0};
        float range = 0.0f;
    };
    QHash<quint64, LampShadow> lampShadows;
    // The cached maps' casters last time (RenderQueue::shadowObjects): by
    // their hash, their bounding spheres in the world; and the signature
    // they made.
    QHash<quint64, std::array<double, 4>> lampObjects;
    quint64 lampObjectsSignature = 0;
    int lampShadowProgram = -1;
    // The quality the maps were made for: a change makes them again.
    int lampShadowQuality = -1;
    bool lampShadowDrawing = false;
    int viewTile[2] = {0, 0};
    // The tile frameLights were gathered in (their submission space's).
    int lightsTile[2] = {0, 0};
    quint64 lampShadowFrame = 0;
    // The frame (frameSerial) the maps were last prepared in: the tiles and
    // the moving lamps' maps are for that frame alone.
    quint64 lampShadowsSerial = 0;
    static constexpr float LampShadowNear = 0.1f;
    // How far a lamp's map reaches at most: a lamp asking for a longer reach
    // (its object's light range, up to 250 m) lights on past it unshadowed,
    // the shadow fading out over the last fifth (LocalLightShadowFar in
    // LocalLights.glsl, the same). Bounds a map's casters and its texels.
    static constexpr float LampShadowFar = 100.0f;
    bool createLampShadowSet(int set, int layers, int tiles, int size, QRhiTexture::Format format, int cubes = 0,
                             int cubeTiles = 0);
    static constexpr int CubeFaces = 6;
    // A car's own point lamp's cube (task 46 C): its frame (submission
    // space to the cube's: the car's axes, the lamp at the origin; near and
    // far kept in its spare bottom row, as the shaders read them), and a
    // face's matrix (OpenGL clip space: a 90 degree view along +x, -x, +y,
    // -y, +z, -z of that frame, as LocalLights.glsl's cube lookup takes it).
    void cubeFrame(const RenderQueue::CarBox &box, const float *lamp, float nearPlane, float farPlane,
                   float *frame) const;
    static void cubeFaceMatrix(const float *frame, int face, float *matrix);
    void releaseLampShadowSet(int set);
    void releaseLampShadows();
    quint64 lampShadowKey(const LightGrid::Light &light, const int *tile) const;
    // A moving lamp's key: its car and its order among the car's lamps.
    static quint64 movingLampKey(const void *car, int order);
    // The moving lamps' groups (task 46 A): a car's lamps shining one way
    // (within 30 degrees; a loco end's) share one map, drawn from their
    // middle with a cone over all theirs and the longest reach. group[i]: lights[i]'s
    // (-1 none); each group's key (its car, its order there) and lamp.
    // TSRE_LAMP_MOVING_PER_LIGHT=1: a map a lamp (to compare).
    struct MovingGroups {
        std::vector<int> group;
        std::vector<quint64> keys;
        std::vector<LightGrid::Light> lamps;
    };
    // carLamps: each light's car box (carLamp), its own lamps left out.
    static MovingGroups groupMovingLamps(const std::vector<LightGrid::Light> &lights,
                                         const std::vector<int> &carLamps);
    void lampShadowMatrix(const LightGrid::Light &light, float *matrix, float nearPlane = LampShadowNear) const;
    // A car's own lamp's near plane (task 46 C): its Radius, the lamp's
    // size, so its own fixture (a diffuser round it) does not shadow it.
    static float ownLampNear(const LightGrid::Light &light) {
        return std::clamp(light.radius, LampShadowNear, 1.0f);
    }
    // cars: the moving cars within its reach too, as boxes, but its own
    // (a moving lamp's map, drawn each frame). own: a car's own lamp's map
    // (task 46 C), that car alone.
    void drawLampShadow(int set, int layer, const LightGrid::Light &light, bool cars = false,
                        const void *own = nullptr, const float *matrix = nullptr);
    // A car's own lamps (task 46 C, the user's design 2026-11-22 to 23): a
    // lamp whose shape says Shadows ( Own ) on a car with boxes (not a
    // static consist's: the world's cached maps hold it) keeps a map in the
    // car's frame: drawn once with the car alone, moved with it, drawn
    // again only when the car draws something else (its cab shown, a door
    // come to rest, a cab control at rest elsewhere); a point a cube. A
    // point with Scene on such a car is taken as Own (task 57, the user
    // 2026-12-12: a better fallback than none; the world around it would
    // need its cube drawn each frame). The index of the car's first box, -1
    // for any other light (a spot with Scene: the world's frame; None: no
    // map).
    // TSRE_CAR_LAMP_SHADOWS=0: none, as before.
    QHash<const void *, int> carBoxIndex() const;
    int carLamp(const LightGrid::Light &light, const QHash<const void *, int> &boxes) const;
    std::vector<int> carLamps(const std::vector<LightGrid::Light> &lights) const;
    static quint64 carLampKey(const LightGrid::Light &light);
    // A car's box's inverse (submission space to the unit box).
    static void carBoxInverse(const float *toWorld, float *inverse);
    // The frame's lights given the layers and matrices of the maps drawn.
    void assignLampShadows(std::vector<LightGrid::Light> &lights) const;
    // The moving cars' casters this frame (planned per lamp drawn in detail).
    std::vector<const DrawInstance *> carCasters;
    // The casters moving without a car this frame (people, task 54): in the
    // tiles of the lamps reaching them and in the moving lamps' maps.
    std::vector<const DrawInstance *> movingCasters;
    // An ordered instance's copies in view (recordInstances).
    std::vector<DrawCopy> orderedCopies;
    bool lampTileDrawing = false;
    RenderItem *lampBoxItem = nullptr;
    // The unit cube the boxes are drawn with (made once).
    RenderItem *lampBox();
    void prepareLampTiles(const std::vector<quint64> &keys, const std::vector<LightGrid::Light> &lamps);
    // The world point lamps' cube tiles (task 57): cubes, this frame's
    // world cubes (the nearest first) with their keys; set, the cubes' set.
    void prepareCubeTiles(const std::vector<std::pair<LightGrid::Light, quint64>> &cubes, int set);
    // The passes' GPU times (TSRE_GPU_PASS_TIMES=1, RhiPassTimes), made on
    // first use; and what the log calls a target.
    std::unique_ptr<RhiPassTimes> passTimes;
    RhiPassTimes *passTimer();
    const char *targetName(int which) const;
    // Resources made during a frame (pipelines, resource sets, textures,
    // mesh buffers) and the time they took; a frame that spent long on them
    // (the first after a jump) is logged.
    struct Creation {
        int pipelines = 0, bindings = 0, textures = 0;
        qint64 pipelineNs = 0, bindingNs = 0, textureNs = 0, meshNs = 0;
    } creation;
    // Per-frame upload budget (core.rendering.objectLoading.uploadBudgetMs):
    // a world item's texture or mesh is made while the frame's texture and
    // mesh making stays under it (always the first), else it waits for a
    // later frame and the item with it. Terrain and overlays never wait, nor
    // a frame that shows everything at once (uploadsUnlimited).
    qint64 uploadBudgetNs = 0;
    bool uploadsUnlimited = false;
    bool uploadBudgeted = false;
    int uploadsDeferred = 0;
    quint64 waitingDraws = 0;
    bool mayUpload() const {
        return !uploadBudgeted || uploadsUnlimited || uploadBudgetNs <= 0
                || creation.textureNs + creation.meshNs < uploadBudgetNs;
    }
    // Uploads after the frame (setIdleUploads, task renderer 43): a budgeted
    // world item's texture still to be made (its library id, and whether it
    // takes the shape textures' mipmaps: 1, 0, or -1 as a library texture)
    // is queued, once, and its draw waits; idleUploads makes them. Meshes
    // are made in the frame as before.
    bool idleUploadsOn = false;
    // Under a frame-rate limit: idle time comes, so large textures wait for
    // it even in frames without it, at most MaxIdleWaitMs (since queued, or
    // since their last part).
    bool idleUploadsPossible = false;
    QHash<int, qint64> idleSince;
    QElapsedTimer idleClock;
    static constexpr qint64 MaxIdleWaitMs = 500;
    bool textureReady(int id, Texture *texture, int mipmaps);
    struct IdleTexture {
        int id;
        int mipmaps;
    };
    std::vector<IdleTexture> idleTextures;
    QSet<int> idleTextureIds;
    // Textures uploaded in parts (over IdlePartBytes), by library id, and
    // the most a part copies.
    std::vector<int> partTextures;
    static constexpr qint64 IdlePartBytes = 8 << 20;
    // A part in a frame: what is left of its upload budget, in bytes at the
    // measured copy speed (at least a row; IdlePartBytes without a budget).
    qint64 frameRoomBytes() const {
        if (uploadBudgetNs <= 0 || uploadsUnlimited)
            return IdlePartBytes;
        const qint64 left = uploadBudgetNs - creation.textureNs - creation.meshNs;
        return std::max<qint64>(1, qint64(double(left) / idleCopyNsPerByte));
    }
    // Measured while making them: the copy's nanoseconds a byte.
    double idleCopyNsPerByte = 0.7;
    bool waitsForIdle() const { return idleUploadsOn && uploadBudgeted && !uploadsUnlimited; }
    void queueIdleTexture(int id, int mipmaps);
    // Whether a textured item's texture is still coming (loading, released,
    // or waiting for the budget) rather than failed: its draw waits too.
    bool textureComing(const RenderItem *item) const;
    void logCreation();
    quint64 lightsHash = 0;
    QRhiTexture *lightData = nullptr;
    QRhiTexture *lightCells = nullptr;
    QRhiTexture *lightIndices = nullptr;
    // A grid's lights, cells and indices into textures (grown to its needs)
    // in a batch; false when they cannot be made.
    bool uploadLightGrid(const LightGrid &grid, QRhiTexture *&data, QRhiTexture *&cells, QRhiTexture *&indices,
                         QRhiResourceUpdateBatch *batch);
    // The signals' lights for the fog (task 33): their emitters (the glow
    // splats'), binned as the lamps are; the lit shaders do not read them.
    LightGrid signalGrid;
    quint64 signalHash = 0;
    QRhiTexture *signalData = nullptr;
    QRhiTexture *signalCells = nullptr;
    QRhiTexture *signalIndices = nullptr;
    void prepareSignalGrid(QRhiResourceUpdateBatch *batch);
    // Reads a texture back now: ends the current pass and waits for the
    // GPU. Rows come top first unless the backend's framebuffer has y up.
    QByteArray readNow(QRhiTexture *texture, QSize *size = nullptr);
    // Depth probe: samples the view's depth at one pixel into a 1 x 1 float
    // target, which is read back.
    struct DepthProbe {
        QRhiTexture *result = nullptr;
        QRhiTextureRenderTarget *target = nullptr;
        QRhiRenderPassDescriptor *pass = nullptr;
        QRhiBuffer *uniforms = nullptr;
        QRhiSampler *sampler = nullptr;
        QRhiShaderResourceBindings *bindings = nullptr;
        QRhiTexture *boundDepth = nullptr;
        QRhiGraphicsPipeline *pipeline = nullptr;
    } depthProbe;
    // The asynchronous read of readDepthLatest, completed with its frame.
    struct LatestDepth {
        QRhiReadbackResult result;
        bool pending = false;
        bool valid = false;
        float depth = 1.0f;
    };
    std::unique_ptr<LatestDepth> latestDepth;
    // Draws the view's depth at a pixel into the probe's 1x1 texture; false
    // when there is no view to read.
    bool recordDepthProbe(int x, int y);
    void releaseDepthProbe();
    // The wave cascades of the water program (WaterWaves), an RGBA16F
    // array updated once a frame.
    QRhiTexture *waterWaves();
    QRhiTexture *waterWaveArray = nullptr;
    quint64 waterWaveSerial = 0;
    std::vector<qfloat16> waterWaveTexels;
    QRhiTexture *packetTexture(const RenderItem *item, bool &mipmapped);
    quint32 appendUniforms(RhiProgram *program);
    quint32 appendInstances(const float *const *matrices, int count, const quint32 *motions = nullptr);
    QRhiBuffer *uploadArena(Arena &arena, QRhiBuffer::UsageFlags usage,
                            QRhiResourceUpdateBatch *batch);
    void releaseResources();

    // Fragment program of the main, terrain and unlit variants
    // (StandardFast for manual testing, as OpenGL3Renderer::mainProgramName).
    const char *mainFragment = "StandardFog";
    RhiContext *context;
    QRhi *rhi;
    GLUU *gluu;
    RhiRenderSurface *surface() const;

    // Program variants: index = base program * VariantsPerProgram + variant.
    std::vector<std::unique_ptr<RhiProgram>> programs;
    Program baseProgram = PROGRAM_MAIN;
    RhiProgram *currentVariant = nullptr;
    float fogLod = 0.0f;
    bool fogLodOverride = false;
    bool blending = true;
    std::unordered_map<PipelineKey, QRhiGraphicsPipeline *, PipelineKeyHash> pipelines;
    std::unordered_map<BindingKey, QRhiShaderResourceBindings *, BindingKeyHash> resourceSets;
    // flushTarget's: the resource set of each of the target's keys.
    std::vector<QRhiShaderResourceBindings *> resolvedSets;
    // Programs' layout sets that left resourceSets with a released texture,
    // kept for the programs' pipelines until the resources go.
    std::vector<QRhiShaderResourceBindings *> retiredLayouts;
    // By wrapSampler's 6-bit key; looked up for every texture of every draw.
    std::array<QRhiSampler *, 64> samplers{};
    // The anisotropic filtering asked for, mipmapped samplers' (1: off).
    float anisotropy = 1.0f;
    bool anisotropyLogged = false;
    // Motion blur (task 38, core.rendering.motionBlur): the exposure's
    // 1 / seconds, 0 off; the main view's motion; last frame's full matrices
    // of moving instances (MotionMatricesBinding), up to its capacity.
    int motionExposure = 0;
    // Anti-aliasing (task 39): 0 off, 1 TAA.
    int antiAliasing = 0;
    // The velocity and moving instances' last-frame matrices kept: for motion
    // blur or TAA.
    bool motionTracked() const { return motionExposure > 0 || antiAliasing == 1; }
    // TAA's sub-pixel offset this frame (pixels, -0.5 to 0.5), on the main
    // view's distant and scene bands; its phase (Halton 2, 3).
    float temporalJitter[2] = {0.0f, 0.0f};
    quint32 temporalPhase = 0;
    // 1 Normal, 2 High: the longest blur and the samples.
    int motionQuality = 1;
    // Floats a draw instance's record takes: 20, 24 with the motion index.
    int instanceFloats = 20;
    int instanceStride() const { return instanceFloats * int(sizeof(float)); }
    ViewMotion viewMotion;
    QRhiTexture *motionTable = nullptr;
    static constexpr int MotionTableRows = 64;
    void uploadMotionTable(QRhiResourceUpdateBatch *batch);
public:
    void setViewMotion(const ViewMotion &motion) override;
    bool viewMotionWanted() const override { return motionTracked(); }
    bool tracksMotion() const override;
private:
    // Stand-ins for textures a program declares but a draw does not use.
    QRhiTexture *dummy2D = nullptr;
    QRhiTexture *dummyArray = nullptr;
    QRhiTexture *dummyCube = nullptr;
    QRhiTexture *dummyDepth = nullptr;
    QRhiSampler *shadowSampler = nullptr;

    // Offscreen view and the shader copying it to the surface's frame.
    Attachments view;
    QRhiGraphicsPipeline *presentPipeline = nullptr;
    QRhiShaderResourceBindings *presentBindings = nullptr;
    QRhiSampler *presentSampler = nullptr;
    QRhiRenderPassDescriptor *presentPassKey = nullptr;
    // The surface's overlay, composed over the view by present().
    QRhiTexture *overlayTexture = nullptr;
    QRhiShaderResourceBindings *overlayBindings = nullptr;
    QRhiGraphicsPipeline *overlayPipeline = nullptr;
    QRhiRenderPassDescriptor *overlayPassKey = nullptr;
    // The 2D user interface of the frame, drawn by present() after the view
    // and before the overlay.
    std::unique_ptr<RhiUiDrawer> uiDrawer;
    UiDrawList *pendingUi = nullptr;
    // Textures drawn from UI lists (drawUiTexture), by their RhiTextures
    // handle: each its render target, pass descriptor and drawer (a
    // drawer's uniforms hold one list a frame), and the list waiting to be
    // drawn.
    struct UiTexture {
        std::unique_ptr<QRhiTextureRenderTarget> target;
        std::unique_ptr<QRhiRenderPassDescriptor> pass;
        // A stencil (task scripting 12), made with the target again the first
        // time its list holds clip masks; none before.
        std::unique_ptr<QRhiRenderBuffer> depthStencil;
        std::unique_ptr<RhiUiDrawer> drawer;
        QSize size;
        UiDrawList *pending = nullptr;
    };
    std::unordered_map<unsigned int, UiTexture> uiTextures;
    void drawUiTextures();
    // The views' targets (renderer task 53), by their RhiTextures handle:
    // the colour the handle's texture (sampled by the glass and documents),
    // a depth of their own. All share viewTemplate's pass (1 x 1, alike),
    // so their pipelines are one set, freed with the last view.
    std::unordered_map<unsigned int, Attachments> viewTargets;
    Attachments viewTemplate;
    // The view being drawn: its own glass (or a display showing it) left
    // out, as a texture cannot be sampled where it is drawn.
    unsigned int drawingViewTexture = 0;
    // A view's colour times the main view's exposure (as display colour,
    // exposure^(1/2.2)), drawn: the glass and the documents showing it show
    // a texel as painted (unlitScale undoes the exposure), so the picture
    // carries it and looks as the scene does at any hour. One pipeline for
    // all views (their template's pass), freed with the template.
    QRhiGraphicsPipeline *viewExposurePipeline = nullptr;
    QRhiShaderResourceBindings *viewExposureBindings = nullptr;
    void exposeView(Attachments &target);
    QRhiTexture::Format surfaceFormat() const;
    void releaseViewTarget(unsigned int handle);
    void releaseViewTargets();
    // The cube's faces and the views (which take the cube's values for now):
    // the cube's cheap shadow lookups and its draws within its limits.
    bool cubeLikeTarget() const { return currentTarget == TargetEnvironment || currentTarget == TargetViewSurface; }

    // The dynamic shadow maps (task 48): near, middle and far, what moves,
    // at the static maps' sizes divided by dynamicDivisor.
    Attachments shadowMaps[3];
    // The cab's sun shadow map (TARGET_SHADOW_CAB), cabShadowSize() square.
    Attachments cabShadowMap;
    // A car's (task renderer 49), made the first time the camera is in a
    // car: four times as wide as high, the target's while carShadow.
    Attachments carShadowMap;
    bool carShadow = false;
    // The trains passing through the cab's or car's map's column (task
    // renderer 50, TARGET_SHADOW_PASSING): half its texels each way, made
    // when one first passes, made again for another size.
    Attachments passingShadowMap;
    // Where each dynamic map (near, middle, far) holds something (task
    // renderer 48's early-out, 2026-11-24): a 32 x 32 grid over its square,
    // a bit a cell, set around every caster drawn into it when it was last
    // drawn (a caster's shadow lies within its own outline in the light's
    // view); the lit shaders skip its taps elsewhere (dynamicShadowCells),
    // and inside a cached cab's or car's box. TSRE_DYNAMIC_SHADOW_CELLS=0:
    // every cell set; TSRE_DYNAMIC_SHADOW_CELLS_LOG=1 logs the counts.
    static constexpr int DynamicCellsSide = 32;
    quint32 dynamicCells[3][DynamicCellsSide * DynamicCellsSide / 32] = {};
    void markDynamicCells(int map, const float *viewProjection);
    // The static maps: the cached static casters (task 37; 0 to 2 the main
    // maps', 3 to 5 vegetation's), read by the lit shaders as they are
    // (task 48), at staticSizes.
    Attachments shadowCaches[6];
    int staticSizes[3] = {1, 1, 1};
    int dynamicDivisor = 1;
    // A static map's depth for the readers: the cache's, else the dummy.
    QRhiTexture *staticShadowDepth(int map) const;
    // A dynamic map's.
    QRhiTexture *dynamicShadowDepth(int map) const;
    // Environment map: the cube drawn into, its convolved copy the scene
    // samples, and the prefilter pass.
    struct Environment {
        QRhiTexture *cube = nullptr;
        QRhiTexture *prefiltered = nullptr;
        QRhiTexture *depth = nullptr;
        // RGBA16F where the GPU has it (createEnvironment), else RGBA8.
        QRhiTexture::Format format = QRhiTexture::RGBA8;
        Attachments faces[6];
        // Prefilter targets, face * levels + level.
        std::vector<Attachments> prefilterTargets;
        int size = 0;
        int levels = 0;
        QRhiTexture *sampled = nullptr;
        bool mipmapsPending = false;
        QVector<int> prefilterPending;
        std::unique_ptr<RhiProgram> program;
        QRhiBuffer *uniforms = nullptr;
        quint32 uniformStride = 0;
        QRhiShaderResourceBindings *bindings = nullptr;
        QRhiGraphicsPipeline *pipeline = nullptr;
        QRhiSampler *sampler = nullptr;
        // The preview cross of the raw faces, drawn over the view.
        std::unique_ptr<RhiProgram> previewProgram;
        QRhiBuffer *previewUniforms = nullptr;
        QRhiShaderResourceBindings *previewBindings = nullptr;
        QRhiGraphicsPipeline *previewPipeline = nullptr;
        QRhiRenderPassDescriptor *previewPass = nullptr;
    } environment;
    // Water reflection, sampled mipmapped by screen position.
    Attachments reflection;
    QRhiTexture *reflectionSampled = nullptr;
    // Selection ids, read back once per selection pass.
    Attachments selection;
    QByteArray selectionIds;
    bool selectionRead = false;
    // The flush beginSelection makes of the view: no clouds' or fog's
    // preparation in it, which would take their state (the fog's history,
    // its signal grid) from a pass without the view's items.
    bool selectionFlush = false;
    int selectionViewport[4] = {0, 0, 0, 0};
    // TSRE_SELECT_DEBUG (task renderer 42): what the last selection pass
    // drew without an id, by the number its debug id carries (recordDraw);
    // kept until the next pass, for the click's log.
    struct SelectionDebugDraw {
        int category = 0;
        int pass = 0;
        int instances = 0;
        // The first instance's model matrix, in the camera tile's frame.
        float matrix[16] = {};
        bool textured = false;
        int textureId = -1;
        unsigned int textureObject = 0;
        int surface = 0;
        RenderItem::Mesh range;
        Meshes::RhiPlace place;
    };
    std::vector<SelectionDebugDraw> selectionDebugDraws;

    TargetState targets[TargetCount];
    int currentTarget = TARGET_VIEW;
    QColor nextClearColor = Qt::black;
    QRhiViewport currentViewport;
    int viewportRect[4] = {0, 0, 0, 0};
    float depthRange[2] = {0.0f, 1.0f};
    bool frontCw = false;

    Arena uniformArena;
    Arena instanceArena;
    quint32 uniformStride = 256;
    // Draws pick their instances with firstInstance (QRhi::BaseInstance),
    // so consecutive draws keep one vertex input.
    bool baseInstance = false;
    // Indexed draws with a base vertex (a mesh's place in a shared buffer).
    bool baseVertex = false;
    // QRhi's timestamp of the last completed frame (gpuFrameMs).
    float gpuMs = -1.0f;
    QRhiResourceUpdateBatch *frameBatch = nullptr;
    quint64 frameSerial = 0;
};

#endif
