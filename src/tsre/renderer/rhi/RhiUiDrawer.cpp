/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/renderer/rhi/RhiUiDrawer.h>
#include <tsre/renderer/UiDrawList.h>
#include <tsre/renderer/UiProjection.h>
#include <tsre/renderer/MemoryLog.h>
#include <tsre/renderer/rhi/RhiProgram.h>
#include <tsre/renderer/rhi/RhiTextures.h>

#include <QDebug>
#include <QDateTime>
#include <QElapsedTimer>
#include <QMatrix4x4>
#include <cstring>
#include <rhi/qrhi.h>

namespace {

const char *VertexShader = R"(#version 440
layout(location = 0) in vec2 position;
layout(location = 1) in vec4 colour;
layout(location = 2) in vec2 uv;
layout(std140, binding = 0) uniform Draw {
    mat4 transform;
    vec2 translation;
    float premultiply;
    int gradient;
    vec2 gradientP;
    vec2 gradientV;
    int stops;
    int repeating;
    vec4 stopColours[16];
    vec4 stopPositions[4];
};
layout(location = 0) out vec4 vColour;
layout(location = 1) out vec2 vUv;
void main() {
    vColour = colour;
    vUv = uv;
    gl_Position = transform * vec4(position + translation, 0.0, 1.0);
}
)";

const char *FragmentShader = R"(#version 440
layout(location = 0) in vec4 vColour;
layout(location = 1) in vec2 vUv;
layout(std140, binding = 0) uniform Draw {
    mat4 transform;
    vec2 translation;
    // 1 for straight alpha textures (TexLib's).
    float premultiply;
    // A gradient (task scripting 15): 0 none, 1 linear, 2 radial, 3 conic;
    // vUv the element's own pixels.
    int gradient;
    vec2 gradientP;
    vec2 gradientV;
    int stops;
    int repeating;
    vec4 stopColours[16];
    vec4 stopPositions[4];
};
layout(binding = 1) uniform sampler2D image;
layout(location = 0) out vec4 fragColor;
const float PI = 3.14159265;
float stopPosition(int i) {
    return stopPositions[i >> 2][i & 3];
}
// Between two stops eased as RmlUi's backend; two at one place a step.
vec4 stopColour(float t) {
    vec4 colour = stopColours[0];
    for (int i = 1; i < stops; ++i) {
        float a = stopPosition(i - 1), b = stopPosition(i);
        colour = mix(colour, stopColours[i], b > a ? smoothstep(a, b, t) : step(b, t));
    }
    return colour;
}
void main() {
    if (gradient == 0) {
        vec4 texel = texture(image, vUv);
        texel.rgb *= mix(1.0, texel.a, premultiply);
        fragColor = vColour * texel;
        return;
    }
    vec2 d = vUv - gradientP;
    float t;
    if (gradient == 1) {
        t = dot(gradientV, d) / max(dot(gradientV, gradientV), 1e-12);
    } else if (gradient == 2) {
        t = length(gradientV * d);
    } else {
        mat2 r = mat2(gradientV.x, -gradientV.y, gradientV.y, gradientV.x);
        vec2 v = r * d;
        t = 0.5 + atan(-v.x, v.y) / (2.0 * PI);
    }
    float t0 = stopPosition(0), t1 = stopPosition(stops - 1);
    if (repeating != 0 && t1 > t0)
        t = t0 + mod(t - t0, t1 - t0);
    fragColor = vColour * stopColour(t);
}
)";

// The Draw block, std140: mat4, vec2, float, int, vec2, vec2, int, int (to
// 112), vec4[16], vec4[4] (task scripting 15's gradients).
const quint32 UniformBytes = 432;
const auto UniformStages = QRhiShaderResourceBinding::VertexStage | QRhiShaderResourceBinding::FragmentStage;

}

RhiUiDrawer::RhiUiDrawer(QRhi *rhi) : rhi(rhi) {
}

// With the renderer's resources going, or in a frame (a UI texture released:
// a view's placeholder once the view is drawn): a pass of this frame may hold
// its buffers and sets, QRhi's resource tracking reads them at the frame's
// end (deleted, a barrier on a freed buffer crashed the driver: renderer task
// 53). deleteLater waits for the frame's end; outside a frame it deletes.
RhiUiDrawer::~RhiUiDrawer() {
    const auto drop = [](QRhiResource *resource) {
        if (resource != nullptr)
            resource->deleteLater();
    };
    for (auto &entry : bindings)
        drop(entry.second.bindings);
    for (auto &entry : geometries) {
        drop(entry.second.vertices);
        drop(entry.second.indices);
    }
    for (auto &entry : textures)
        drop(entry.second);
    for (QRhiGraphicsPipeline *pipeline : pipelines)
        drop(pipeline);
    drop(quad.vertices);
    drop(quad.indices);
    drop(layout);
    drop(uniforms);
    drop(sampler);
    drop(mipmapSampler);
    drop(white);
}

void RhiUiDrawer::dropPipelines() {
    for (QRhiGraphicsPipeline *&pipeline : pipelines) {
        if (pipeline != nullptr)
            pipeline->deleteLater();
        pipeline = nullptr;
    }
}

QRhiGraphicsPipeline *RhiUiDrawer::makePipeline(Kind kind, QRhiRenderPassDescriptor *pass) {
    static QShader vertex, fragment;
    if (!fragment.isValid()) {
        vertex = bakeInline(VertexShader, QShader::VertexStage, rhi);
        fragment = bakeInline(FragmentShader, QShader::FragmentStage, rhi);
    }
    if (!vertex.isValid() || !fragment.isValid())
        return nullptr;
    QRhiGraphicsPipeline *made = rhi->newGraphicsPipeline();
    made->setShaderStages({{QRhiShaderStage::Vertex, vertex}, {QRhiShaderStage::Fragment, fragment}});
    QRhiVertexInputLayout input;
    input.setBindings({QRhiVertexInputBinding(sizeof(UiDrawList::Vertex))});
    input.setAttributes({QRhiVertexInputAttribute(0, 0, QRhiVertexInputAttribute::Float2, 0),
                         QRhiVertexInputAttribute(0, 1, QRhiVertexInputAttribute::UNormByte4, 8),
                         QRhiVertexInputAttribute(0, 2, QRhiVertexInputAttribute::Float2, 12)});
    made->setVertexInputLayout(input);
    QRhiGraphicsPipeline::TargetBlend blend;
    if (kind == MaskReplace || kind == MaskAdd) {
        // The stencil only.
        blend.colorWrite = QRhiGraphicsPipeline::ColorMask();
    } else {
        blend.enable = true;
        blend.srcColor = QRhiGraphicsPipeline::One;
        blend.dstColor = QRhiGraphicsPipeline::OneMinusSrcAlpha;
        blend.srcAlpha = QRhiGraphicsPipeline::One;
        blend.dstAlpha = QRhiGraphicsPipeline::OneMinusSrcAlpha;
    }
    made->setTargetBlends({blend});
    QRhiGraphicsPipeline::Flags flags = QRhiGraphicsPipeline::UsesScissor;
    if (kind != Plain) {
        // Both faces: a mask's or a draw's triangles may be turned over
        // (a transform mirroring them).
        QRhiGraphicsPipeline::StencilOpState state;
        // A mask set writes its value anywhere; one intersected adds 1
        // where the stencil holds the mask before it; a draw passes where
        // it holds its mask's value.
        state.compareOp = kind == MaskReplace ? QRhiGraphicsPipeline::Always : QRhiGraphicsPipeline::Equal;
        state.passOp = kind == MaskReplace ? QRhiGraphicsPipeline::Replace
                : kind == MaskAdd ? QRhiGraphicsPipeline::IncrementAndClamp : QRhiGraphicsPipeline::Keep;
        made->setStencilTest(true);
        made->setStencilFront(state);
        made->setStencilBack(state);
        made->setStencilReadMask(0xFF);
        made->setStencilWriteMask(kind == Tested ? 0 : 0xFF);
        flags |= QRhiGraphicsPipeline::UsesStencilRef;
    }
    made->setFlags(flags);
    made->setShaderResourceBindings(layout);
    made->setRenderPassDescriptor(pass);
    if (!made->create()) {
        delete made;
        return nullptr;
    }
    return made;
}

bool RhiUiDrawer::ensurePipeline(QRhiRenderPassDescriptor *pass, QRhiResourceUpdateBatch *batch, bool masks) {
    if (sampler == nullptr) {
        sampler = rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None,
                                  QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
        sampler->create();
        mipmapSampler = rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::Linear,
                                        QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge);
        mipmapSampler->create();
        // Untextured draws sample white.
        white = rhi->newTexture(QRhiTexture::RGBA8, QSize(1, 1));
        white->create();
        QImage pixel(1, 1, QImage::Format_RGBA8888_Premultiplied);
        pixel.fill(Qt::white);
        batch->uploadTexture(white, pixel);
    }
    if (pipelinePass != pass)
        dropPipelines();
    pipelinePass = pass;
    // The pipeline's layout: the kinds of bindings every draw's set has.
    if (layout == nullptr) {
        layout = rhi->newShaderResourceBindings();
        layout->setBindings({QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(
                                 0, UniformStages, uniforms, UniformBytes),
                             QRhiShaderResourceBinding::sampledTexture(
                                 1, QRhiShaderResourceBinding::FragmentStage, white, sampler)});
        layout->create();
    }
    if (pipelines[Plain] == nullptr && (pipelines[Plain] = makePipeline(Plain, pass)) == nullptr)
        return false;
    if (!masks)
        return true;
    for (Kind kind : {Tested, MaskReplace, MaskAdd})
        if (pipelines[kind] == nullptr && (pipelines[kind] = makePipeline(kind, pass)) == nullptr)
            return false;
    if (quad.vertices == nullptr) {
        // The unit square, white, two triangles.
        const UiDrawList::Vertex corners[4] = {{0.0f, 0.0f, {255, 255, 255, 255}, 0.0f, 0.0f},
                                               {1.0f, 0.0f, {255, 255, 255, 255}, 0.0f, 0.0f},
                                               {1.0f, 1.0f, {255, 255, 255, 255}, 0.0f, 0.0f},
                                               {0.0f, 1.0f, {255, 255, 255, 255}, 0.0f, 0.0f}};
        const quint32 indices[6] = {0, 1, 2, 0, 2, 3};
        quad.vertices = rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, sizeof(corners));
        quad.indices = rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::IndexBuffer, sizeof(indices));
        if (!MemoryLog::created(quad.vertices, "UI geometry") || !MemoryLog::created(quad.indices, "UI geometry")) {
            delete quad.vertices;
            delete quad.indices;
            quad = Geometry();
            return false;
        }
        batch->uploadStaticBuffer(quad.vertices, corners);
        batch->uploadStaticBuffer(quad.indices, indices);
        quad.count = 6;
    }
    return true;
}

bool RhiUiDrawer::ensureUniforms(quint32 draws) {
    if (uniformStride == 0)
        uniformStride = quint32(rhi->ubufAligned(int(UniformBytes)));
    if (uniforms != nullptr && draws <= uniformCapacity)
        return true;
    // The resource sets and the pipeline's layout name the buffer: made
    // again with it.
    for (auto &entry : bindings)
        entry.second.bindings->deleteLater();
    bindings.clear();
    if (layout != nullptr)
        layout->deleteLater();
    layout = nullptr;
    dropPipelines();
    if (uniforms != nullptr)
        uniforms->deleteLater();
    uniformCapacity = std::max<quint32>(64, draws + draws / 2);
    uniforms = rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, uniformStride * uniformCapacity);
    if (MemoryLog::created(uniforms, "UI uniforms"))
        return true;
    // Out of memory: no UI this frame, another try the next.
    delete uniforms;
    uniforms = nullptr;
    return false;
}

const RhiUiDrawer::Geometry *RhiUiDrawer::geometryFor(UiDrawList &list, quint64 id,
                                                      QRhiResourceUpdateBatch *batch) {
    auto kept = geometries.find(id);
    if (kept != geometries.end())
        return &kept->second;
    auto source = list.geometries.find(id);
    if (source == list.geometries.end() || source->second.indices.empty())
        return nullptr;
    const auto &vertices = source->second.vertices;
    const auto &indices = source->second.indices;
    Geometry geometry;
    const quint32 vertexBytes = quint32(vertices.size() * sizeof(UiDrawList::Vertex));
    const quint32 indexBytes = quint32(indices.size() * sizeof(quint32));
    geometry.vertices = rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, vertexBytes);
    geometry.indices = rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::IndexBuffer, indexBytes);
    if (!MemoryLog::created(geometry.vertices, "UI geometry") || !MemoryLog::created(geometry.indices, "UI geometry")) {
        // Out of memory: not drawn, made again when next drawn.
        delete geometry.vertices;
        delete geometry.indices;
        return nullptr;
    }
    batch->uploadStaticBuffer(geometry.vertices, vertices.data());
    batch->uploadStaticBuffer(geometry.indices, indices.data());
    geometry.count = quint32(indices.size());
    return &(geometries[id] = geometry);
}

QRhiShaderResourceBindings *RhiUiDrawer::makeBindings(quint64 key, QRhiTexture *texture, bool mipmapped) {
    auto kept = bindings.find(key);
    if (kept != bindings.end()) {
        if (kept->second.texture == texture)
            return kept->second.bindings;
        // TexLib made the texture again (reloaded).
        kept->second.bindings->deleteLater();
        bindings.erase(kept);
    }
    QRhiShaderResourceBindings *set = rhi->newShaderResourceBindings();
    set->setBindings({QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(0, UniformStages, uniforms,
                                                                                 UniformBytes),
                      QRhiShaderResourceBinding::sampledTexture(1, QRhiShaderResourceBinding::FragmentStage,
                                                                texture, mipmapped ? mipmapSampler : sampler)});
    set->create();
    bindings[key] = {set, texture};
    return set;
}

QRhiShaderResourceBindings *RhiUiDrawer::bindingsFor(UiDrawList &list, quint64 texture,
                                                     QRhiResourceUpdateBatch *batch, const LibraryTexture &library) {
    if (texture == 0)
        return makeBindings(0, white);
    // A TexLib texture: null until it is loaded, and the draw left out.
    const auto fromLibrary = list.libraryTextures.find(texture);
    if (fromLibrary != list.libraryTextures.end()) {
        bool mipmapped = false;
        QRhiTexture *sampled = library ? library(fromLibrary->second, mipmapped) : nullptr;
        return sampled != nullptr ? makeBindings(texture, sampled, mipmapped) : nullptr;
    }
    // A renderer's texture object (task scripting 11: a view's), mipmapped
    // as drawUiTexture's and the views' are; null leaves the draw out.
    const auto object = list.objectTextures.find(texture);
    if (object != list.objectTextures.end()) {
        QRhiTexture *sampled = object->second != 0 ? RhiTextures::texture(object->second) : nullptr;
        return sampled != nullptr ? makeBindings(texture, sampled, true) : nullptr;
    }
    auto made = textures.find(texture);
    if (made == textures.end()) {
        auto source = list.textures.find(texture);
        if (source == list.textures.end() || source->second.isNull())
            return makeBindings(0, white);
        QRhiTexture *created = rhi->newTexture(QRhiTexture::RGBA8, source->second.size());
        if (!MemoryLog::created(created, "UI texture")) {
            // Out of memory: white for now, made again when next drawn.
            delete created;
            return makeBindings(0, white);
        }
        // The first row at v = 0, as RmlUi's texture coordinates count from
        // the top.
        batch->uploadTexture(created, source->second);
        made = textures.emplace(texture, created).first;
    }
    return makeBindings(texture, made->second);
}

void RhiUiDrawer::freeReleased(UiDrawList &list) {
    for (quint64 id : list.releasedGeometries) {
        auto kept = geometries.find(id);
        if (kept == geometries.end())
            continue;
        kept->second.vertices->deleteLater();
        kept->second.indices->deleteLater();
        geometries.erase(kept);
    }
    for (quint64 id : list.releasedTextures) {
        auto set = bindings.find(id);
        if (set != bindings.end()) {
            set->second.bindings->deleteLater();
            bindings.erase(set);
        }
        auto kept = textures.find(id);
        if (kept == textures.end())
            continue;
        kept->second->deleteLater();
        textures.erase(kept);
    }
    list.releasedGeometries.clear();
    list.releasedTextures.clear();
}

void RhiUiDrawer::prepare(UiDrawList &list, QRhiResourceUpdateBatch *batch, QRhiRenderPassDescriptor *pass,
                          const QSize &frameSize, const LibraryTexture &library, bool topRowFirst, bool stencil) {
    static const bool logged = qEnvironmentVariableIsSet("TSRE_UI_LOG");
    QElapsedTimer timer;
    if (logged)
        timer.start();
    struct Timed {
        QElapsedTimer &timer;
        bool logged;
        qint64 &prepared;
        ~Timed() {
            if (logged)
                prepared = timer.nsecsElapsed();
        }
    } stopwatch{timer, logged, prepared};
    commands.clear();
    size = frameSize;
    // A texture's first row is its framebuffer's top where y goes down
    // (Vulkan, Metal, Direct3D), its bottom where it goes up (OpenGL); a
    // list wanting its bottom row first the other way round.
    rowsFromBottom = topRowFirst && rhi->isYUpInFramebuffer() != list.bottomRowFirst;
    if (list.width < 1 || list.height < 1)
        return;
    freeReleased(list);
    if (list.draws.empty())
        return;
    // Clip masks (task scripting 12): a stencil cleared (the values ran out)
    // or a mask set inverse (its value over the whole target) is a command
    // more.
    const bool masks = list.clipMasks && stencil;
    if (list.clipMasks && !stencil && !unstencilledLogged) {
        unstencilledLogged = true;
        qWarning().noquote() << "[ui] a document's clip masks left out: its target has no stencil";
    }
    quint32 entries = quint32(list.draws.size());
    if (masks)
        for (const UiDrawList::Draw &draw : list.draws)
            entries += (draw.clearStencil ? 1 : 0) + (draw.mask == UiDrawList::Draw::SetInverse ? 1 : 0);
    if (!ensureUniforms(entries) || !ensurePipeline(pass, batch, masks))
        return;

    // Pixels to QRhi's clip space (its y and depth conventions).
    float pixels[16];
    UiProjection::pixels(pixels, list.width, list.height);
    if (rowsFromBottom) {
        pixels[5] = -pixels[5];
        pixels[13] = -pixels[13];
    }
    float projection[16];
    UiProjection::multiply(projection, rhi->clipSpaceCorrMatrix().constData(), pixels);

    std::vector<char> block(size_t(uniformStride) * entries, 0);
    // The unit square over the whole target.
    const float whole[16] = {float(list.width), 0, 0, 0, 0, float(list.height), 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    for (const UiDrawList::Draw &draw : list.draws) {
        if (draw.mask != UiDrawList::Draw::None && !masks)
            continue;
        const Geometry *geometry = geometryFor(list, draw.geometry, batch);
        if (geometry == nullptr)
            continue;
        // A value written over the whole target: 0 (the stencil cleared),
        // or a mask set inverse's (its geometry then writes 0).
        const auto overWhole = [&](quint8 value) {
            Command quadCommand;
            quadCommand.geometry = &quad;
            quadCommand.bindings = makeBindings(0, white);
            quadCommand.uniformOffset = quint32(commands.size()) * uniformStride;
            quadCommand.kind = MaskReplace;
            quadCommand.stencilValue = value;
            UiProjection::multiply(reinterpret_cast<float *>(block.data() + quadCommand.uniformOffset), projection,
                                   whole);
            commands.push_back(quadCommand);
        };
        if (draw.clearStencil)
            overWhole(0);
        if (draw.mask == UiDrawList::Draw::SetInverse)
            overWhole(draw.clipValue);
        // A gradient (task scripting 15): its values in the uniforms, white
        // sampled; one RmlUi has let go of: left out.
        const UiDrawList::Gradient *gradient = nullptr;
        if (draw.gradient != 0) {
            const auto found = list.gradients.find(draw.gradient);
            if (found == list.gradients.end())
                continue;
            gradient = &found->second;
        }
        Command command;
        command.geometry = geometry;
        command.bindings = draw.mask != UiDrawList::Draw::None || gradient != nullptr
                ? makeBindings(0, white) : bindingsFor(list, draw.texture, batch, library);
        if (command.bindings == nullptr)
            continue;
        command.uniformOffset = quint32(commands.size()) * uniformStride;
        command.scissor = draw.scissor;
        std::copy(draw.scissorRect, draw.scissorRect + 4, command.scissorRect);
        // A mask set writes its value under its geometry, one set inverse 0;
        // one intersected adds 1 where the stencil holds the mask before it;
        // a draw clipped passes where the stencil holds its mask's value.
        if (draw.mask == UiDrawList::Draw::Intersect) {
            command.kind = MaskAdd;
            command.stencilValue = draw.clipValue;
        } else if (draw.mask != UiDrawList::Draw::None) {
            command.kind = MaskReplace;
            command.stencilValue = draw.mask == UiDrawList::Draw::Set ? draw.clipValue : 0;
        } else if (masks && draw.clipped) {
            command.kind = Tested;
            command.stencilValue = draw.clipValue;
        }
        float *values = reinterpret_cast<float *>(block.data() + command.uniformOffset);
        UiProjection::multiply(values, projection, draw.transformed ? draw.transform : nullptr);
        values[16] = draw.translation[0];
        values[17] = draw.translation[1];
        values[18] = list.libraryTextures.count(draw.texture) != 0 ? 1.0f : 0.0f;
        if (gradient != nullptr) {
            // The block's std140 places (bytes / 4): gradient 19, its p 20,
            // its v 22, stops 24, repeating 25, the colours 28, positions 92.
            const qint32 function = gradient->function, stops = gradient->stops,
                         repeating = gradient->repeating ? 1 : 0;
            std::memcpy(values + 19, &function, sizeof(function));
            values[20] = gradient->p[0];
            values[21] = gradient->p[1];
            values[22] = gradient->v[0];
            values[23] = gradient->v[1];
            std::memcpy(values + 24, &stops, sizeof(stops));
            std::memcpy(values + 25, &repeating, sizeof(repeating));
            std::memcpy(values + 28, gradient->colours, sizeof(gradient->colours));
            std::memcpy(values + 92, gradient->positions, sizeof(gradient->positions));
        }
        commands.push_back(command);
    }
    if (!commands.empty())
        batch->updateDynamicBuffer(uniforms, 0, quint32(commands.size()) * uniformStride, block.data());
}

void RhiUiDrawer::record(QRhiCommandBuffer *cb) {
    if (commands.empty() || pipelines[Plain] == nullptr)
        return;
    static const bool logged = qEnvironmentVariableIsSet("TSRE_UI_LOG");
    QElapsedTimer timer;
    if (logged)
        timer.start();
    int bound = -1;
    for (const Command &command : commands) {
        // Its pipeline (made in prepare for each kind it holds), the
        // viewport with it.
        if (int(command.kind) != bound && pipelines[command.kind] != nullptr) {
            bound = int(command.kind);
            cb->setGraphicsPipeline(pipelines[command.kind]);
            cb->setViewport(QRhiViewport(0, 0, float(size.width()), float(size.height())));
        }
        if (int(command.kind) != bound)
            continue;
        if (command.kind != Plain)
            cb->setStencilRef(command.stencilValue);
        // From the bottom left; the whole frame when not cut.
        if (command.scissor)
            cb->setScissor(QRhiScissor(command.scissorRect[0],
                                       rowsFromBottom ? command.scissorRect[1]
                                                      : size.height() - command.scissorRect[1] - command.scissorRect[3],
                                       command.scissorRect[2], command.scissorRect[3]));
        else
            cb->setScissor(QRhiScissor(0, 0, size.width(), size.height()));
        const QRhiCommandBuffer::DynamicOffset offset(0, command.uniformOffset);
        cb->setShaderResources(command.bindings, 1, &offset);
        const QRhiCommandBuffer::VertexInput input(command.geometry->vertices, 0);
        cb->setVertexInput(0, 1, &input, command.geometry->indices, 0, QRhiCommandBuffer::IndexUInt32);
        cb->drawIndexed(command.geometry->count);
    }
    commands.clear();
    if (!logged)
        return;
    const qint64 frame = prepared + timer.nsecsElapsed();
    timed += frame;
    timedMost = std::max(timedMost, frame);
    ++timedFrames;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (timedSince == 0)
        timedSince = now;
    if (now - timedSince >= 5000) {
        qInfo().noquote() << QString("[ui] QRhi UI drawer CPU over %1 frames, mean/max ms: %2/%3")
                                 .arg(timedFrames).arg(timed / 1e6 / timedFrames, 0, 'f', 3)
                                 .arg(timedMost / 1e6, 0, 'f', 3);
        timed = timedMost = 0;
        timedFrames = 0;
        timedSince = now;
    }
}
