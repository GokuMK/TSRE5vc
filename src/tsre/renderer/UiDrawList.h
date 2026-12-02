/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef UIDRAWLIST_H
#define UIDRAWLIST_H

#include <QImage>
#include <QtGlobal>
#include <unordered_map>
#include <vector>

// A frame of 2D user interface for the renderers (RmlUi's documents, task
// scripting 01), drawn over the finished view: after tone mapping, in pixels
// from the view's top left, colours with premultiplied alpha, in the order
// of `draws`. Geometry and textures stay between frames under ids unique in
// the program; a renderer keeps its own copies of them by id and frees them
// when they are released.
struct UiDrawList {
    // As RmlUi's vertex: 20 bytes.
    struct Vertex {
        float x, y;
        quint8 rgba[4];
        float u, v;
    };
    struct Geometry {
        std::vector<Vertex> vertices;
        std::vector<quint32> indices;
    };
    struct Draw {
        quint64 geometry = 0;
        // 0: untextured.
        quint64 texture = 0;
        float translation[2] = {0.0f, 0.0f};
        // Applied after the translation, column-major; identity when not
        // transformed.
        bool transformed = false;
        float transform[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        // Pixels outside are not drawn; x, y from the top left.
        bool scissor = false;
        int scissorRect[4] = {0, 0, 0, 0};
        // A clip mask (task scripting 12), not a draw: its geometry under its
        // translation, transform and scissor makes the mask (Set), the rest
        // of the frame the mask (SetInverse) or the mask only where it was
        // and the geometry is (Intersect). RmlUi's ClipMaskOperation + 1.
        // In a stencil, cleared to 0 as the list begins: each mask a value
        // of its own, so none is cleared before it. Set writes `clipValue`
        // under the geometry; SetInverse writes it over the whole frame and
        // 0 under the geometry; Intersect adds 1 where the stencil holds
        // `clipValue` (the mask before) under the geometry. `clearStencil`:
        // the values ran out, the stencil cleared to 0 first.
        enum Mask : quint8 { None = 0, Set, SetInverse, Intersect };
        Mask mask = None;
        bool clearStencil = false;
        // A draw: only where the stencil holds `clipValue` (the mask's).
        bool clipped = false;
        quint8 clipValue = 0;
    };

    int width = 0;
    int height = 0;
    // Drawn into a texture with its bottom row first (task scripting 07: a
    // texture an .e3d model takes, its v up), else its top row first.
    bool bottomRowFirst = false;
    std::unordered_map<quint64, Geometry> geometries;
    // QImage::Format_RGBA8888_Premultiplied.
    std::unordered_map<quint64, QImage> textures;
    // TexLib's textures (the documents' images: ACE, DDS, PNG...) by their
    // TexLib ids: straight alpha, premultiplied when drawn; draws of one
    // TexLib has not loaded yet are left out.
    std::unordered_map<quint64, int> libraryTextures;
    // A renderer's own texture objects (task scripting 11: a camera's view
    // or its placeholder in a document's picture, view:<name>), as
    // RenderItem::Material::textureObject takes them; premultiplied as they
    // are (a view is opaque). A draw of 0 is left out.
    std::unordered_map<quint64, unsigned int> objectTextures;
    // Released since a renderer last drew the list.
    std::vector<quint64> releasedGeometries;
    std::vector<quint64> releasedTextures;
    std::vector<Draw> draws;
    // Some of `draws` are clip masks (a renderer drawing them needs a stencil).
    bool clipMasks = false;
};

#endif // UIDRAWLIST_H
