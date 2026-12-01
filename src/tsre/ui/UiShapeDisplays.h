/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef UISHAPEDISPLAYS_H
#define UISHAPEDISPLAYS_H

#include <QMatrix4x4>
#include <QSize>
#include <QString>
#include <functional>
#include <memory>
#include <vector>

#include <tsre/shape/ShapeDisplays.h>
#include <tsre/ui/UiViewSurfaces.h>

class ComplexShape;
class RenderQueue;
class RenderItem;

namespace Ui {

class DisplayDocument;

// The displays of a shape's state (task scripting 02): its .sd's blocks
// (ComplexShape::displays), each showing a document's texture through the
// state's texture override (a texture replaced: the whole texture is the
// document) or on a square of its own hung on one of the shape's parts. The
// documents are drawn by their owner: shared by placed objects
// (RouteDisplays), or the Shape Viewer's own. GUI thread only.
class ShapeDisplays {
public:
    // The shape's displays (loaded) and a document for each, in its order
    // (null for none).
    ShapeDisplays(const ComplexShape &shape, std::vector<std::shared_ptr<DisplayDocument>> documents);
    // These displays on the shape (its own and those its cab's description
    // gives, task scripting 07) and a document for each.
    ShapeDisplays(const QVector<::ShapeDisplays::Display> &displays,
                  std::vector<std::shared_ptr<DisplayDocument>> documents);
    // Its squares retired; the state's overrides stay (release()).
    ~ShapeDisplays();
    ShapeDisplays(const ShapeDisplays &) = delete;
    ShapeDisplays &operator=(const ShapeDisplays &) = delete;

    // A document of its own for each display (the Shape Viewer's).
    static std::vector<std::shared_ptr<DisplayDocument>> ownDocuments(const ComplexShape &shape);
    // A display's document's file (::ShapeDisplays::documentFile: in the
    // shape's documents folder or down from it, or from a root; empty, with
    // `problem`, otherwise; a cab description's display: its own, found by
    // TSRE) and size: its resolution, else the replaced texture's, else
    // 512 x 256.
    static QString documentPath(const ComplexShape &shape, const ::ShapeDisplays::Display &display,
                                QString *problem = nullptr);
    static QSize documentSize(const ComplexShape &shape, const ::ShapeDisplays::Display &display);
    // The part a square names, by name (any case); -1 for none named or not
    // found (squareMatrix hangs it on the root).
    static int squarePart(const ComplexShape &shape, const ::ShapeDisplays::Display &display);
    // A loaded shape's displays' problems to its author's messages, once a
    // shape (displayMessage): its blocks left out, a document not found or
    // outside its folder, an Image the shape has not, a ShapeHierarchy it
    // has not (the square on its root).
    static void report(const ComplexShape &shape);
    // A square's transform in the shape's space: its part as the state
    // poses it (without one the shape's root part, as lights and emitters:
    // an MSTS shape's first matrix, which mirrors x), then its place, turn
    // (about x, then y, then z) and size. It faces +z (its readers' side),
    // its face an MSTS square's on every model (task shapes 20): its x
    // flipped on a model of glTF axes, as an S file's root flips it.
    // `aimed`: a mirror's glass turned by its Aim after the square's turn.
    static QMatrix4x4 squareMatrix(const ComplexShape &shape, unsigned int stateId, int part,
                                   const ::ShapeDisplays::Display &display, bool aimed = false);

    const std::vector<::ShapeDisplays::Display> &definitions() const { return blocks; }
    const std::vector<std::shared_ptr<DisplayDocument>> &documents() const { return docs; }
    // Whose its cameras and mirrors are (task scripting 11): a car's, set
    // by RouteDisplays when it binds them; else its own (the Shape Viewer's,
    // a placed object's). Its View displays find their cameras by it.
    void setOwner(const ViewSurface::Owner &owner);
    // The registry its cameras and mirrors are made in and its View
    // displays and documents look in (ViewSurfaces::instance() by default;
    // the Shape Viewer's own: its renderer's textures). Before its first
    // push.
    void setViewSurfaces(ViewSurfaces *surfaces);
    // Its cameras' and mirrors' surfaces (null for other displays and before
    // its first push).
    const std::vector<std::shared_ptr<ViewSurface>> &viewSurfaces() const { return surfaces; }
    // The camera a View display shows: its own of that name, else its
    // owner's (ViewSurfaces::find). Null for none.
    std::shared_ptr<ViewSurface> viewOf(const ::ShapeDisplays::Display &display) const;

    // Each drawn document's texture given to the state (a texture
    // replaced), again when it changes (made again after it was freed,
    // RouteDisplays::frame; 0 the shape's own): before the shape's own
    // submission, which takes the state's textures as they are then. A View
    // display's: its camera's picture.
    void overrideTextures(ComplexShape &shape, unsigned int stateId);
    // After the shape's own submission (the same transform): the textures
    // given to the state (overrideTextures) and its squares submitted on
    // their parts as the state poses them; the documents marked seen in
    // `frame`, `distance` metres from the camera. Its cameras and mirrors
    // placed for the frame (task scripting 11: the queue's transform and
    // their squares, ViewSurface::pose), its mirrors' glass squares showing
    // their pictures while reflections are on, its View displays' cameras
    // marked shown.
    void push(RenderQueue &queue, ComplexShape &shape, unsigned int stateId, quint32 selectionId,
              unsigned int frame, float distance);
    // The state's overrides cleared and the squares retired.
    void release(ComplexShape &shape, unsigned int stateId);
    // Its squares' documents (loaded, not failed), their sizes and their
    // matrices placed by `transform` (the shape's space to another's: the
    // queue's while it is pushed), in turn (task scripting 10: the squares
    // drawn, for looking at them).
    void eachSquare(const ComplexShape &shape, unsigned int stateId, const float *transform,
                    const std::function<void(const std::shared_ptr<DisplayDocument> &, QSize,
                                             const QMatrix4x4 &)> &take);

    // What a ray meets of its squares (task scripting 07: touch): the shape
    // placed by `placement` (its space to the ray's) in its state; the
    // nearest square met from either side, its document (null: none met),
    // how far along the ray (in its direction's lengths) and the point in
    // the document's pixels (its top left the origin).
    struct Touched {
        std::shared_ptr<DisplayDocument> document;
        float distance = 0.0f;
        float x = 0.0f, y = 0.0f;
        // The square's matrix in the ray's space (its face: task scripting
        // 10, DisplayFocus::squareFace).
        float square[16] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                            0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    };
    Touched pick(const ComplexShape &shape, unsigned int stateId, const QMatrix4x4 &placement,
                 const float *origin, const float *direction);
    // Where a ray meets a square's plane (`square` its transform to the
    // ray's space, squareMatrix's placed): the point in a `size` document's
    // pixels and how far along the ray; false when it runs along the plane,
    // meets it behind its origin, or meets it off the square.
    static bool hitSquare(const QMatrix4x4 &square, QSize size, const float *origin, const float *direction,
                          float &distance, float &x, float &y);

private:
    std::vector<::ShapeDisplays::Display> blocks;
    std::vector<std::shared_ptr<DisplayDocument>> docs;
    std::vector<std::shared_ptr<ViewSurface>> surfaces;
    ViewSurface::Owner owner;
    ViewSurfaces *registry = nullptr;
    // Per display: the texture given to the state, a square's item (its
    // producer's) and the part it hangs on (-1 the root; -2 not found yet).
    // The square's matrix here, the same pointer each frame: motion blur
    // knows a part by it (QueueRenderer::motionOf), and a matrix from the
    // frame's storage made the square new each frame, blurred by the
    // camera's motion as still world on a moving car (renderer task 53).
    struct Shown {
        unsigned int texture = 0;
        RenderItem *square = nullptr;
        int part = -2;
        float matrix[16] = {};
    };
    std::vector<Shown> shown;
};

}

#endif // UISHAPEDISPLAYS_H
