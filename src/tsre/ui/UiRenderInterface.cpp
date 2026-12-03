/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/ui/UiRenderInterface.h>
#include <tsre/ui/UiDisplayDocument.h>

#include <RmlUi/Core/DecorationTypes.h>
#include <RmlUi/Core/Variant.h>
#include <RmlUi/Core/Vertex.h>
#include <tsre/texture/TexLib.h>
#include <QDebug>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

namespace Ui {

namespace {

static_assert(sizeof(Rml::Vertex) == sizeof(UiDrawList::Vertex), "RmlUi's vertex is the draw list's");

// Ids unique in the program, so renderers can keep copies of several lists.
quint64 nextId() {
    static std::atomic<quint64> id{1};
    return id++;
}

}

void RenderInterface::beginFrame(int width, int height) {
    drawList.width = width;
    drawList.height = height;
    drawList.draws.clear();
    drawList.clipMasks = false;
    clipped = false;
    clipValue = 0;
    nextClipValue = 1;
}

Rml::CompiledGeometryHandle RenderInterface::CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                             Rml::Span<const int> indices) {
    const quint64 id = nextId();
    UiDrawList::Geometry &geometry = drawList.geometries[id];
    geometry.vertices.resize(vertices.size());
    std::memcpy(geometry.vertices.data(), vertices.data(), vertices.size() * sizeof(Rml::Vertex));
    geometry.indices.assign(indices.begin(), indices.end());
    ++counts.compiles;
    counts.compiledVertices += (long long)vertices.size();
    return Rml::CompiledGeometryHandle(id);
}

// Clip masks (task scripting 12) in a stencil, as RmlUi's OpenGL 3 backend
// makes them but without clearing it for each mask (on a software rasterizer
// 26 clears of a 1280 x 800 stencil cost 11 ms a redraw): each mask a value of
// its own, counting up from 1, the draws then pass where the stencil holds
// it; older masks keep lower values. Cleared when the values run out.
void RenderInterface::EnableClipMask(bool enable) {
    if (enable)
        ++counts.clipMaskEnables;
    clipped = enable && clipMasksOn();
}

void RenderInterface::RenderToClipMask(Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle geometry,
                                       Rml::Vector2f translation) {
    ++counts.clipMaskRenders;
    if (!clipMasksOn())
        return;
    UiDrawList::Draw draw;
    draw.geometry = quint64(geometry);
    draw.translation[0] = translation.x;
    draw.translation[1] = translation.y;
    draw.scissor = scissor;
    std::copy(scissorRect, scissorRect + 4, draw.scissorRect);
    draw.transformed = transformed;
    if (transformed)
        std::copy(transform, transform + 16, draw.transform);
    // A new mask (Set, SetInverse) past the last value: the stencil cleared.
    // An Intersect follows its mask's Set at once (RmlUi applies a mask's list
    // together), so the value after the mask's is still free.
    if (operation != Rml::ClipMaskOperation::Intersect && nextClipValue > 255) {
        draw.clearStencil = true;
        nextClipValue = 1;
    }
    switch (operation) {
    case Rml::ClipMaskOperation::Set:
        draw.mask = UiDrawList::Draw::Set;
        draw.clipValue = quint8(nextClipValue);
        break;
    case Rml::ClipMaskOperation::SetInverse:
        draw.mask = UiDrawList::Draw::SetInverse;
        draw.clipValue = quint8(nextClipValue);
        break;
    case Rml::ClipMaskOperation::Intersect:
        draw.mask = UiDrawList::Draw::Intersect;
        // Where the stencil holds the mask's value, one more.
        draw.clipValue = clipValue;
        break;
    }
    clipValue = quint8(std::min(nextClipValue, 255));
    ++nextClipValue;
    drawList.draws.push_back(draw);
    drawList.clipMasks = true;
}

bool RenderInterface::clipMasksOn() {
    // TSRE_UI_CLIP_MASKS=0: none, as before task 12 (comparisons).
    static const bool on = qEnvironmentVariable("TSRE_UI_CLIP_MASKS") != QLatin1String("0");
    return on;
}

Rml::LayerHandle RenderInterface::PushLayer() {
    ++counts.layers;
    return {};
}

Rml::CompiledFilterHandle RenderInterface::CompileFilter(const Rml::String &name, const Rml::Dictionary &) {
    ++counts.filters[name];
    return {};
}

Rml::CompiledShaderHandle RenderInterface::CompileShader(const Rml::String &name,
                                                         const Rml::Dictionary &parameters) {
    ++counts.shaders[name];
    using Gradient = UiDrawList::Gradient;
    Gradient gradient;
    const auto vector = [&parameters](const char *key) {
        const auto it = parameters.find(key);
        return it != parameters.end() ? it->second.Get<Rml::Vector2f>() : Rml::Vector2f(0.0f, 0.0f);
    };
    const auto number = [&parameters](const char *key) {
        const auto it = parameters.find(key);
        return it != parameters.end() ? it->second.Get<float>() : 0.0f;
    };
    if (name == "linear-gradient") {
        const Rml::Vector2f p0 = vector("p0"), p1 = vector("p1");
        gradient.function = Gradient::Linear;
        gradient.p[0] = p0.x;
        gradient.p[1] = p0.y;
        gradient.v[0] = p1.x - p0.x;
        gradient.v[1] = p1.y - p0.y;
    } else if (name == "radial-gradient") {
        const Rml::Vector2f centre = vector("center"), radius = vector("radius");
        gradient.function = Gradient::Radial;
        gradient.p[0] = centre.x;
        gradient.p[1] = centre.y;
        gradient.v[0] = radius.x != 0.0f ? 1.0f / radius.x : 0.0f;
        gradient.v[1] = radius.y != 0.0f ? 1.0f / radius.y : 0.0f;
    } else if (name == "conic-gradient") {
        const Rml::Vector2f centre = vector("center");
        const float angle = number("angle");
        gradient.function = Gradient::Conic;
        gradient.p[0] = centre.x;
        gradient.p[1] = centre.y;
        gradient.v[0] = std::cos(angle);
        gradient.v[1] = std::sin(angle);
    } else {
        return {};
    }
    const auto repeating = parameters.find("repeating");
    gradient.repeating = repeating != parameters.end() && repeating->second.Get<bool>();
    const auto list = parameters.find("color_stop_list");
    if (list == parameters.end() || list->second.GetType() != Rml::Variant::COLORSTOPLIST)
        return {};
    const Rml::ColorStopList &stops = list->second.GetReference<Rml::ColorStopList>();
    for (const Rml::ColorStop &stop : stops) {
        if (gradient.stops == Gradient::MaxStops)
            break;
        float *colour = gradient.colours[gradient.stops];
        colour[0] = stop.color.red / 255.0f;
        colour[1] = stop.color.green / 255.0f;
        colour[2] = stop.color.blue / 255.0f;
        colour[3] = stop.color.alpha / 255.0f;
        gradient.positions[gradient.stops] = stop.position.number;
        ++gradient.stops;
    }
    if (gradient.stops == 0)
        return {};
    const quint64 id = nextId();
    drawList.gradients[id] = gradient;
    return Rml::CompiledShaderHandle(id);
}

void RenderInterface::RenderShader(Rml::CompiledShaderHandle shader, Rml::CompiledGeometryHandle geometry,
                                   Rml::Vector2f translation, Rml::TextureHandle) {
    if (drawList.gradients.count(quint64(shader)) != 0)
        pushDraw(geometry, translation, {}, quint64(shader));
}

void RenderInterface::ReleaseShader(Rml::CompiledShaderHandle shader) {
    drawList.gradients.erase(quint64(shader));
}

void RenderInterface::RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                                     Rml::TextureHandle texture) {
    pushDraw(geometry, translation, texture, 0);
}

void RenderInterface::pushDraw(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                               Rml::TextureHandle texture, quint64 gradient) {
    UiDrawList::Draw draw;
    draw.geometry = quint64(geometry);
    draw.texture = quint64(texture);
    draw.gradient = gradient;
    draw.translation[0] = translation.x;
    draw.translation[1] = translation.y;
    draw.scissor = scissor;
    std::copy(scissorRect, scissorRect + 4, draw.scissorRect);
    draw.transformed = transformed;
    if (transformed)
        std::copy(transform, transform + 16, draw.transform);
    draw.clipped = clipped;
    draw.clipValue = clipValue;
    drawList.draws.push_back(draw);
}

void RenderInterface::ReleaseGeometry(Rml::CompiledGeometryHandle geometry) {
    drawList.geometries.erase(quint64(geometry));
    drawList.releasedGeometries.push_back(quint64(geometry));
}

bool RenderInterface::viewName(const QString &source, QString *name) {
    if (!source.startsWith(QLatin1String("view:"), Qt::CaseInsensitive))
        return false;
    if (name != nullptr)
        *name = source.mid(5).trimmed();
    return true;
}

QStringList RenderInterface::viewNames() const {
    QStringList names;
    for (const auto &picture : viewPictures)
        if (!names.contains(picture.second, Qt::CaseInsensitive))
            names << picture.second;
    return names;
}

void RenderInterface::resolveViews() {
    for (const auto &picture : viewPictures)
        drawList.objectTextures[picture.first] = views ? views(picture.second) : 0u;
}

Rml::TextureHandle RenderInterface::LoadTexture(Rml::Vector2i &dimensions, const Rml::String &source) {
    const QString path = QString::fromStdString(source);
    QString view;
    if (viewName(path, &view)) {
        dimensions = Rml::Vector2i(512, 384);
        const quint64 id = nextId();
        viewPictures[id] = view;
        drawList.objectTextures[id] = 0;
        return Rml::TextureHandle(id);
    }
    // Its size now, its pixels from TexLib's thread: the render thread does
    // not wait for them.
    const QSize size = TexLib::imageSize(path);
    const int texture = size.isEmpty() ? -1 : TexLib::addTex(path, false, TexLib::Loading::Background);
    if (texture < 0) {
        qWarning().noquote() << "[ui] image not read:" << path;
        //% "A picture in a UI document was not found or could not be read: %1"
        displayMessage(false, qtTrId("displays.picture.missing").arg(path));
        return 0;
    }
    dimensions = Rml::Vector2i(size.width(), size.height());
    const quint64 id = nextId();
    drawList.libraryTextures[id] = texture;
    return Rml::TextureHandle(id);
}

Rml::TextureHandle RenderInterface::GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions) {
    // RmlUi gives premultiplied RGBA, rows from the top.
    QImage image(dimensions.x, dimensions.y, QImage::Format_RGBA8888_Premultiplied);
    for (int y = 0; y < dimensions.y; ++y)
        std::memcpy(image.scanLine(y), source.data() + size_t(y) * size_t(dimensions.x) * 4,
                    size_t(dimensions.x) * 4);
    const quint64 id = nextId();
    drawList.textures[id] = image;
    return Rml::TextureHandle(id);
}

void RenderInterface::ReleaseTexture(Rml::TextureHandle texture) {
    auto library = drawList.libraryTextures.find(quint64(texture));
    if (library != drawList.libraryTextures.end()) {
        TexLib::delRef(library->second);
        drawList.libraryTextures.erase(library);
    }
    drawList.textures.erase(quint64(texture));
    drawList.objectTextures.erase(quint64(texture));
    viewPictures.erase(quint64(texture));
    drawList.releasedTextures.push_back(quint64(texture));
}

void RenderInterface::EnableScissorRegion(bool enable) {
    scissor = enable;
}

void RenderInterface::SetScissorRegion(Rml::Rectanglei region) {
    scissorRect[0] = region.Left();
    scissorRect[1] = region.Top();
    scissorRect[2] = region.Width();
    scissorRect[3] = region.Height();
}

void RenderInterface::SetTransform(const Rml::Matrix4f *matrix) {
    transformed = matrix != nullptr;
    if (transformed)
        std::memcpy(transform, matrix->data(), sizeof(transform));
}

}
