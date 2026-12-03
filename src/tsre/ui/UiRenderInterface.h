/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef UIRENDERINTERFACE_H
#define UIRENDERINTERFACE_H

#include <RmlUi/Core/RenderInterface.h>
#include <tsre/renderer/UiDrawList.h>
#include <QString>
#include <QStringList>
#include <functional>
#include <unordered_map>
#include <map>
#include <string>

namespace Ui {

// RmlUi's drawing for TSRE's renderers (task scripting 01): what a context
// renders goes into a UiDrawList, which the view hands to its renderer
// (Renderer::drawUi). Images load through TexLib, as all of TSRE's textures
// (ACE, DDS, PNG, JPEG, BMP, TGA), on a thread of their own; their size is
// read from the file's header, so documents are laid out at once and an
// image shows when it has loaded. Clip masks (rounded or transformed
// clipping) are entries of the list (task scripting 12). Layers, filters and
// shaders are not supported yet: RmlUi draws without them (no blur, drop
// shadows or shader gradients such as linear-gradient).
class RenderInterface : public Rml::RenderInterface {
public:
    // A new frame of the given size in pixels: the last frame's draws gone.
    void beginFrame(int width, int height);
    UiDrawList &list() { return drawList; }
    // A picture of a camera's view (task scripting 11): <img src="view:name"/>
    // takes the texture object `views` gives for the name when the frame is
    // drawn (0: none yet, the picture left out); laid out at the size its
    // style gives (else 512 x 384).
    using Views = std::function<unsigned int(const QString &name)>;
    void setViews(Views resolve) { views = std::move(resolve); }
    // The view names its pictures show.
    QStringList viewNames() const;
    // Each view picture's texture object as `views` gives it now (before a
    // frame's draws are handed to a renderer).
    void resolveViews();
    // Whether a picture's source names a view (view:<name>), and the name.
    static bool viewName(const QString &source, QString *name = nullptr);

    Rml::CompiledGeometryHandle CompileGeometry(Rml::Span<const Rml::Vertex> vertices,
                                                Rml::Span<const int> indices) override;
    void RenderGeometry(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation,
                        Rml::TextureHandle texture) override;
    void ReleaseGeometry(Rml::CompiledGeometryHandle geometry) override;
    Rml::TextureHandle LoadTexture(Rml::Vector2i &dimensions, const Rml::String &source) override;
    Rml::TextureHandle GenerateTexture(Rml::Span<const Rml::byte> source, Rml::Vector2i dimensions) override;
    void ReleaseTexture(Rml::TextureHandle texture) override;
    void EnableScissorRegion(bool enable) override;
    void SetScissorRegion(Rml::Rectanglei region) override;
    void SetTransform(const Rml::Matrix4f *transform) override;

    // Clip masks (task scripting 12): entries of the draw list.
    void EnableClipMask(bool enable) override;
    void RenderToClipMask(Rml::ClipMaskOperation operation, Rml::CompiledGeometryHandle geometry,
                          Rml::Vector2f translation) override;
    // Shaders (task scripting 15): RmlUi's gradients (linear-, radial-,
    // conic-gradient, repeating or not), UiDrawList::Gradient; any other
    // shader none, as RmlUi's default.
    Rml::CompiledShaderHandle CompileShader(const Rml::String &name, const Rml::Dictionary &parameters) override;
    void RenderShader(Rml::CompiledShaderHandle shader, Rml::CompiledGeometryHandle geometry,
                      Rml::Vector2f translation, Rml::TextureHandle texture) override;
    void ReleaseShader(Rml::CompiledShaderHandle shader) override;
    // What RmlUi asks for that TSRE does not draw, counted for the display
    // log (TSRE_DISPLAY_LOG); the same results as RmlUi's defaults.
    Rml::LayerHandle PushLayer() override;
    Rml::CompiledFilterHandle CompileFilter(const Rml::String &name, const Rml::Dictionary &parameters) override;
    struct Counts {
        int clipMaskEnables = 0, clipMaskRenders = 0, layers = 0, compiles = 0;
        long long compiledVertices = 0;
        std::map<std::string, int> filters, shaders; // kept, not reset
    } counts;
    void resetCounts() {
        counts.clipMaskEnables = counts.clipMaskRenders = counts.layers = counts.compiles = 0;
        counts.compiledVertices = 0;
    }

private:
    UiDrawList drawList;
    Views views;
    // The view pictures' ids and names.
    std::unordered_map<quint64, QString> viewPictures;
    bool scissor = false;
    int scissorRect[4] = {0, 0, 0, 0};
    bool transformed = false;
    float transform[16];
    // The clip mask's state (task scripting 12): draws tested, and against
    // which value.
    bool clipped = false;
    quint8 clipValue = 0;
    int nextClipValue = 1;
    static bool clipMasksOn();
    // A draw of the geometry as the state is now (its transform, scissor and
    // clip mask), its texture or its gradient.
    void pushDraw(Rml::CompiledGeometryHandle geometry, Rml::Vector2f translation, Rml::TextureHandle texture,
                  quint64 gradient);
};

}

#endif // UIRENDERINTERFACE_H
