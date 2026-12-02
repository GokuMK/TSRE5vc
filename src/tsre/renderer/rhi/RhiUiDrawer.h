/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef RHIUIDRAWER_H
#define RHIUIDRAWER_H

#include <QSize>
#include <QtGlobal>
#include <functional>
#include <unordered_map>
#include <vector>

class QRhi;
class QRhiBuffer;
class QRhiCommandBuffer;
class QRhiGraphicsPipeline;
class QRhiRenderPassDescriptor;
class QRhiResourceUpdateBatch;
class QRhiSampler;
class QRhiShaderResourceBindings;
class QRhiTexture;
struct UiDrawList;

// The QRhi renderer's 2D user interface (task scripting 01): a UiDrawList
// drawn into the frame after the view is composed (tone mapped), with one
// small pipeline, premultiplied alpha and a scissor rectangle per draw.
// Clip masks (task scripting 12) in the target's stencil, where it has one.
// Geometry and textures are kept by their ids until the list releases them.
class RhiUiDrawer {
public:
    // The texture of a TexLib texture, null while it is not loaded, and
    // whether it has mipmaps (the renderer's own lookup).
    using LibraryTexture = std::function<QRhiTexture *(int textureId, bool &mipmapped)>;

    explicit RhiUiDrawer(QRhi *rhi);
    ~RhiUiDrawer();
    // Before the frame's pass: the list's new geometry and textures and the
    // draws' uniforms recorded into `batch`, the pipeline for `pass`.
    // topRowFirst: the list's top row goes to the target's first row (a
    // texture's first, as an image's), not to the top of a view. stencil:
    // the pass's target has one (8 bits, cleared to 0 as the pass begins),
    // for the list's clip masks; without it they are left out (unclipped).
    void prepare(UiDrawList &list, QRhiResourceUpdateBatch *batch, QRhiRenderPassDescriptor *pass,
                 const QSize &frameSize, const LibraryTexture &library, bool topRowFirst = false,
                 bool stencil = false);
    // Inside the pass: the draws prepared.
    void record(QRhiCommandBuffer *cb);

private:
    struct Geometry {
        QRhiBuffer *vertices = nullptr;
        QRhiBuffer *indices = nullptr;
        quint32 count = 0;
    };
    // A command's pipeline: a draw, a draw tested against the stencil, the
    // stencil written (replaced; a mask set or cleared) or added to where it
    // holds a value (a mask intersected). The last three only for lists with
    // clip masks.
    enum Kind : quint8 { Plain = 0, Tested, MaskReplace, MaskAdd, Kinds };
    struct Command {
        const Geometry *geometry = nullptr;
        QRhiShaderResourceBindings *bindings = nullptr;
        quint32 uniformOffset = 0;
        bool scissor = false;
        int scissorRect[4] = {0, 0, 0, 0};
        Kind kind = Plain;
        quint8 stencilValue = 0;
    };

    QRhi *rhi;
    QRhiGraphicsPipeline *pipelines[Kinds] = {nullptr, nullptr, nullptr, nullptr};
    QRhiRenderPassDescriptor *pipelinePass = nullptr;
    // A unit square, scaled to the target: a value written over the whole
    // stencil midway (cleared; a mask set inverse), as a pass cannot be
    // cleared but as it begins.
    Geometry quad;
    // A list with clip masks drawn where there is no stencil: logged once.
    bool unstencilledLogged = false;
    QRhiShaderResourceBindings *layout = nullptr;
    QRhiBuffer *uniforms = nullptr;
    quint32 uniformStride = 0;
    quint32 uniformCapacity = 0;
    QRhiSampler *sampler = nullptr;
    // For textures with mipmaps (TexLib's), as the renderer samples them.
    QRhiSampler *mipmapSampler = nullptr;
    QRhiTexture *white = nullptr;
    std::unordered_map<quint64, Geometry> geometries;
    std::unordered_map<quint64, QRhiTexture *> textures;
    // One resource set for each texture drawn with (0: white), and the
    // texture it was made with.
    struct Set {
        QRhiShaderResourceBindings *bindings = nullptr;
        QRhiTexture *texture = nullptr;
    };
    std::unordered_map<quint64, Set> bindings;
    std::vector<Command> commands;
    QSize size;
    // The list's rows from the framebuffer's bottom (topRowFirst where the
    // framebuffer's y goes up): scissors as given.
    bool rowsFromBottom = false;
    // TSRE_UI_LOG: CPU time of prepare() and record(), every 5 s in the log.
    qint64 timed = 0;
    qint64 timedMost = 0;
    qint64 prepared = 0;
    int timedFrames = 0;
    qint64 timedSince = 0;

    bool ensurePipeline(QRhiRenderPassDescriptor *pass, QRhiResourceUpdateBatch *batch, bool masks);
    QRhiGraphicsPipeline *makePipeline(Kind kind, QRhiRenderPassDescriptor *pass);
    void dropPipelines();
    // False when its buffer could not be created (out of memory).
    bool ensureUniforms(quint32 draws);
    const Geometry *geometryFor(UiDrawList &list, quint64 id, QRhiResourceUpdateBatch *batch);
    QRhiShaderResourceBindings *bindingsFor(UiDrawList &list, quint64 texture, QRhiResourceUpdateBatch *batch,
                                            const LibraryTexture &library);
    QRhiShaderResourceBindings *makeBindings(quint64 key, QRhiTexture *texture, bool mipmapped = false);
    void freeReleased(UiDrawList &list);
};

#endif // RHIUIDRAWER_H
