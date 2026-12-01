/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef UIVIEWSURFACES_H
#define UIVIEWSURFACES_H

#include <QMatrix4x4>
#include <QSize>
#include <QString>
#include <QVector3D>
#include <memory>
#include <optional>
#include <vector>

#include <tsre/renderer/ViewRequest.h>
#include <tsre/shape/ShapeDisplays.h>

class Renderer;

namespace Ui {

class Display;

// A view surface (task scripting 11): a camera's or a mirror's texture, which
// the renderer draws a view into (ViewRequest, Renderer::drawViews). A
// camera's is shown by displays naming it (a View display's square or
// replaced texture) and in documents' pictures (<img src="view:name"/>); a
// mirror's on its glass, a square. Made by a shape's displays
// (Ui::ShapeDisplays) for its .sd's ESD_TSRECamera and ESD_TSREMirror blocks,
// held by them while they are. GUI thread only.
struct ViewSurface {
    ::ShapeDisplays::Display::Kind kind = ::ShapeDisplays::Display::Kind::Camera;
    QString name;
    // Its texture's size in pixels.
    QSize size;
    float fov = 60.0f;
    float farthest = 0.0f;
    // Seconds between a camera's pictures (0: as often as the budget lets).
    float refreshSeconds = 0.0f;
    // Whose it is: a car's (its train and its place from the front, or a
    // standing train's), else a placed object's or the Shape Viewer's
    // (`object`, its displays).
    struct Owner {
        int train = -1;
        int car = -1;
        int standing = -1;
        const void *object = nullptr;
        // A train's (a car's, or a Train display's: car -1).
        bool onTrain() const { return object == nullptr && (train >= 0 || standing >= 0); }
        bool operator==(const Owner &o) const {
            return train == o.train && car == o.car && standing == o.standing && object == o.object;
        }
    };
    Owner owner;
    // Its place this frame (submission space), set in `placedFrame` (its
    // shape drawn): a camera's square sized one metre (its centre its place,
    // its look +z, its up +y), a mirror's glass square at its size (its
    // texture's left at +x, its top at +y, its face +z).
    QMatrix4x4 pose;
    // A mirror's glass turned in its housing (its Aim): the face of the
    // plane it reflects in, set with `pose`; null for the square's own.
    QVector3D aimedFace;
    unsigned int placedFrame = 0;
    // A camera's picture shown this frame: a View display or a document
    // showing it was drawn in the view (seen).
    unsigned int shownFrame = 0;
    // Shown on a texture of an .e3d model (its rows bottom first): a View
    // display replacing one.
    bool bottomRowFirst = false;
    // The texture: the renderer's view, else the placeholder; 0 none yet.
    unsigned int texture = 0;
    // Counts its pictures: documents showing it are drawn again when it
    // changes.
    quint64 version = 0;
    // When its last view was drawn (ms, monotonic); -1 never.
    qint64 drawnAt = -1;
    // Its texture shows the placeholder.
    bool placeholder = false;
};

class ViewSurfaces {
public:
    static ViewSurfaces &instance();
    ViewSurfaces();
    ~ViewSurfaces();
    ViewSurfaces(const ViewSurfaces &) = delete;
    ViewSurfaces &operator=(const ViewSurfaces &) = delete;

    // How surfaces are made (TSRE_VIEW_SURFACES, read once; a developer's
    // switch): Views (the renderer's views; nothing before the first: a
    // mirror's glass shows its model's, a monitor its own picture),
    // Placeholders (`placeholder`: colour bars and the surface's name, no
    // views, to place cameras and mirrors in their .sd; the user
    // 2026-12-01), Off (none: mirrors not drawn, View displays and view:
    // pictures left blank).
    enum class Mode { Views, Placeholders, Off };
    static Mode mode();
    // Tests: a mode over the environment's (nullopt: the environment's).
    static void forceMode(std::optional<Mode> mode);

    // A camera's or a mirror's surface for its block and owner (its size:
    // its Resolution, else a camera's 512 x 384, a mirror's 256 pixels
    // along its glass's longer side), kept while held. Null when Off.
    std::shared_ptr<ViewSurface> make(const ::ShapeDisplays::Display &block, const ViewSurface::Owner &owner);
    // A camera's surface by its name for an owner: its own first, then (a
    // train's) its train's car nearest the owner's (its first for a Train
    // display's). Null for none.
    std::shared_ptr<ViewSurface> find(const ViewSurface::Owner &owner, const QString &name) const;
    // A frame of the view, before its scene is gathered: a placeholder drawn
    // for each surface without a picture (once; while the renderer draws no
    // views, or in Placeholders); the textures of surfaces no one holds any
    // more freed.
    void prepare(Renderer &renderer);
    // After the gather: the views due this frame (`frame` Renderer's
    // frameNumber), at most budget() mirrors and cameras together (renderer
    // task 53), the longest overdue first. Mirrors placed this frame, the eye
    // (submission space) in front of the glass within MirrorReach, while
    // reflections are on (Game::environmentMapEnabled); cameras placed and
    // shown this frame, due by their RefreshRate. None while the renderer
    // draws no views (or not Views).
    std::vector<ViewRequest> due(const Renderer &renderer, const float *eye, unsigned int frame);
    // The requests back from the renderer (in due's order): those drawn have
    // new pictures, their textures the renderer's.
    void drawn(const std::vector<ViewRequest> &requests);
    // Every texture freed (the renderer goes); the surfaces drawn again.
    void release(Renderer &renderer);
    // How many surfaces are held (tests).
    int count() const;

    // Views a frame, mirrors and cameras together; TSRE_VIEW_BUDGET=n
    // overrides it (to measure).
    static constexpr int ViewBudget = 1;
    static int budget();
    static constexpr float MirrorReach = 40.0f;
    static constexpr float Nearest = 0.05f;
    static constexpr float DefaultFarthest = 500.0f;

    // A camera's matrices from its pose (its place, its look +z, its up
    // +y: the square's), its vertical field of view (degrees) and aspect
    // (width / height).
    static void cameraMatrices(const QMatrix4x4 &pose, float fov, float aspect, float farthest, ViewRequest &out);
    // A mirror's from its glass (the square: its centre, x across with the
    // texture's left at +x, y up with its top at +y, z out of its face) and
    // the eye: the eye reflected in the glass's plane, looking through the
    // glass, its frustum through the glass's corners and its near plane the
    // glass's; `flipped` set when the picture is mirrored (the triangles
    // then wind the other way). False when the eye is not in front of the
    // glass. `aimedFace` (a glass turned in its housing, its Aim): the eye
    // reflected in that plane through the glass's centre instead, the
    // frustum, near plane and clip still the glass's own (its picture fits
    // the square, the housing stays out); a few degrees' turn.
    static bool mirrorMatrices(const QMatrix4x4 &glass, const float *eye, float farthest, ViewRequest &out,
                               const QVector3D *aimedFace = nullptr);
    // Which of the surfaces a frame draws: indices into `overdue` (ms each
    // is overdue; negative: not due), at most `budget`, the longest overdue
    // first.
    static std::vector<int> pick(const std::vector<qint64> &overdue, int budget);

private:
    struct Entry;
    std::vector<std::unique_ptr<Entry>> entries;
    // The surfaces of due's requests, in their order (drawn).
    std::vector<std::weak_ptr<ViewSurface>> requested;
    // An entry's texture freed and the placeholder with it.
    static void free(Renderer &renderer, Entry &entry);
};

}

#endif // UIVIEWSURFACES_H
