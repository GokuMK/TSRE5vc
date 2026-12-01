/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/ui/UiShapeDisplays.h>
#include <tsre/ui/UiDisplayDocument.h>
#include <tsre/Game.h>
#include <tsre/shape/ComplexShape.h>
#include <tsre/shape/ShapeAxes.h>
#include <tsre/renderer/Mesh.h>
#include <tsre/renderer/RenderContext.h>
#include <tsre/renderer/RenderItem.h>
#include <tsre/renderer/RenderQueue.h>
#include <tsre/renderer/Renderer.h>
#include <tsre/texture/TexLib.h>

#include <QDir>
#include <QFileInfo>
#include <tsre/fileFunctions/RouteFiles.h>
#include <QSet>
#include <QHash>
#include <QPair>
#include <algorithm>
#include <cmath>

namespace Ui {

namespace {

// A square: one unit across, in the x-y plane facing +z, the document's top
// row at +y (its first texture row) and its left at +x: a shape's space is
// left-handed (MSTS), so seen from +z, +x is on the left. Position, normal,
// texture coordinates and alpha (VNTA, as MSTS shapes).
MeshHandle squareMesh() {
    static MeshHandle mesh;
    if (mesh.valid() || !RenderContext::ready())
        return mesh;
    const float corners[4][4] = {{-0.5f, 0.5f, 1.0f, 0.0f}, {-0.5f, -0.5f, 1.0f, 1.0f},
                                 {0.5f, -0.5f, 0.0f, 1.0f}, {0.5f, 0.5f, 0.0f, 0.0f}};
    MeshData data;
    data.layout = RenderItem::VNTA;
    for (int index : {0, 1, 2, 0, 2, 3}) {
        const float *c = corners[index];
        data.vertices.insert(data.vertices.end(), {c[0], c[1], 0.0f, 0.0f, 0.0f, 1.0f, c[2], c[3], 1.0f});
    }
    mesh = Meshes::create(std::move(data));
    return mesh;
}

// A mirror's glass in its outline's shape (task scripting 11): the outline's
// triangles in the square's plane, each point's texture coordinates its
// place in the square (as squareMesh's), so the mirror's view lies as on the
// square. One mesh an outline, kept as the square's is (shared by every
// mirror of that shape, never freed while a frame may draw it).
MeshHandle outlineMesh(const QVector<float> &outline, int &count) {
    static QHash<QByteArray, QPair<MeshHandle, int>> meshes;
    const QByteArray key(reinterpret_cast<const char *>(outline.constData()), qsizetype(outline.size() * sizeof(float)));
    auto found = meshes.find(key);
    if (found != meshes.end() && found->first.valid()) {
        count = found->second;
        return found->first;
    }
    if (!RenderContext::ready())
        return MeshHandle();
    const QVector<float> triangles = ::ShapeDisplays::triangulate(outline);
    MeshData data;
    data.layout = RenderItem::VNTA;
    for (int i = 0; i + 1 < triangles.size(); i += 2) {
        const float x = triangles[i], y = triangles[i + 1];
        data.vertices.insert(data.vertices.end(), {x, y, 0.0f, 0.0f, 0.0f, 1.0f, 0.5f - x, 0.5f - y, 1.0f});
    }
    count = int(triangles.size() / 2);
    MeshHandle mesh = Meshes::create(std::move(data));
    meshes.insert(key, {mesh, count});
    return mesh;
}

}

ShapeDisplays::ShapeDisplays(const ComplexShape &shape, std::vector<std::shared_ptr<DisplayDocument>> documents)
    : ShapeDisplays(shape.displays(), std::move(documents)) {
}

ShapeDisplays::ShapeDisplays(const QVector<::ShapeDisplays::Display> &displays,
                             std::vector<std::shared_ptr<DisplayDocument>> documents)
    : blocks(displays.cbegin(), displays.cend()), docs(std::move(documents)) {
    docs.resize(blocks.size());
    shown.resize(blocks.size());
    surfaces.resize(blocks.size());
    owner.object = this;
    registry = &ViewSurfaces::instance();
}

void ShapeDisplays::setViewSurfaces(ViewSurfaces *by) {
    registry = by != nullptr ? by : &ViewSurfaces::instance();
    for (const std::shared_ptr<DisplayDocument> &document : docs)
        if (document != nullptr)
            document->setViewSurfaces(registry);
}

void ShapeDisplays::setOwner(const ViewSurface::Owner &by) {
    owner = by;
    for (const std::shared_ptr<ViewSurface> &s : surfaces)
        if (s != nullptr)
            s->owner = by;
}

std::shared_ptr<ViewSurface> ShapeDisplays::viewOf(const ::ShapeDisplays::Display &display) const {
    if (display.kind != ::ShapeDisplays::Display::Kind::View || display.view.isEmpty())
        return nullptr;
    for (size_t i = 0; i < blocks.size(); ++i)
        if (surfaces[i] != nullptr && blocks[i].kind == ::ShapeDisplays::Display::Kind::Camera
                && blocks[i].name.compare(display.view, Qt::CaseInsensitive) == 0)
            return surfaces[i];
    return registry->find(owner, display.view);
}

ShapeDisplays::~ShapeDisplays() {
    for (const Shown &s : shown)
        if (s.square != nullptr)
            Renderer::retirePacket(s.square);
}

QString ShapeDisplays::documentPath(const ComplexShape &shape, const ::ShapeDisplays::Display &display,
                                    QString *problem) {
    // A cab description's (a MaSzyna screen's): found already, from the
    // .mmd's place (MaszynaCabControls::displays; the cab's model may lie
    // in another folder).
    if (!display.part.isEmpty() && QDir::isAbsolutePath(display.document))
        return display.document;
    return ::ShapeDisplays::documentFile(shape.getPathId(), display.document, problem);
}

void ShapeDisplays::report(const ComplexShape &shape) {
    const QString shapePath = shape.getPathId();
    if (!shape.isLoaded() || !ComplexShape::firstReport(shapePath, "displays"))
        return;
    const QString name = shapePath.section('/', -1);
    for (const QString &problem : shape.displayProblems())
        //% "Shape %1: a display (ESD_TSREDisplay) left out: %2."
        displayMessage(false, qtTrId("displays.shape.left.out").arg(name, problem), shapePath);
    const QStringList images = shape.imageNames();
    for (const ::ShapeDisplays::Display &d : shape.displays()) {
        if (d.kind == ::ShapeDisplays::Display::Kind::Camera || d.kind == ::ShapeDisplays::Display::Kind::Mirror) {
            if (!d.hierarchy.isEmpty() && squarePart(shape, d) < 0)
                //% "Shape %1: its camera's or mirror's ShapeHierarchy %2 is not one of the shape's matrices; it hangs on its root."
                displayMessage(false, qtTrId("displays.shape.view.hierarchy").arg(name, d.hierarchy), shapePath);
            continue;
        }
        QString problem;
        const QString path = d.kind == ::ShapeDisplays::Display::Kind::View ? QString("-")
                                                                              : documentPath(shape, d, &problem);
        if (d.kind == ::ShapeDisplays::Display::Kind::View)
            ;
        else if (path.isEmpty())
            //% "Shape %1: the display document %2 cannot be used: %3."
            displayMessage(true, qtTrId("displays.shape.document.path").arg(name, d.document, problem), shapePath);
        else if (!RouteFiles::exists(path))
            //% "Shape %1: the display document %2 was not found."
            displayMessage(true, qtTrId("displays.shape.document.missing").arg(name, path), shapePath);
        if (!d.square && !images.isEmpty()
                && std::none_of(images.cbegin(), images.cend(), [&d](const QString &image) {
                       return image.compare(d.image, Qt::CaseInsensitive) == 0;
                   }))
            //% "Shape %1: its display's Image %2 is not one of the shape's images; nothing shows it."
            displayMessage(false, qtTrId("displays.shape.image").arg(name, d.image), shapePath);
        if (d.square && !d.hierarchy.isEmpty() && squarePart(shape, d) < 0)
            //% "Shape %1: its display's ShapeHierarchy %2 is not one of the shape's matrices; the square hangs on its root."
            displayMessage(false, qtTrId("displays.shape.hierarchy").arg(name, d.hierarchy), shapePath);
    }
}

QSize ShapeDisplays::documentSize(const ComplexShape &shape, const ::ShapeDisplays::Display &display) {
    QSize size(display.resolution[0], display.resolution[1]);
    if ((size.width() < 1 || size.height() < 1) && !display.image.isEmpty())
        size = TexLib::imageSize(QDir(shape.getTexPath()).filePath(display.image));
    if (size.width() < 1 || size.height() < 1)
        size = QSize(512, 256);
    return size;
}

int ShapeDisplays::squarePart(const ComplexShape &shape, const ::ShapeDisplays::Display &display) {
    for (int part = 0; part < shape.partCount() && !display.hierarchy.isEmpty(); ++part)
        if (shape.partName(part).compare(display.hierarchy, Qt::CaseInsensitive) == 0)
            return part;
    return -1;
}

QMatrix4x4 ShapeDisplays::squareMatrix(const ComplexShape &shape, unsigned int stateId, int part,
                                       const ::ShapeDisplays::Display &d, bool aimed) {
    QMatrix4x4 m;
    const int on = part >= 0 ? part : shape.rootPart();
    if (on >= 0) {
        float posed[16];
        if (shape.partMatrix(stateId, on, posed))
            std::copy(posed, posed + 16, m.data());
    }
    m.translate(d.position[0], d.position[1], d.position[2]);
    m.rotate(d.rotation[2], 0.0f, 0.0f, 1.0f);
    m.rotate(d.rotation[1], 0.0f, 1.0f, 0.0f);
    m.rotate(d.rotation[0], 1.0f, 0.0f, 0.0f);
    if (aimed) {
        m.rotate(d.aim[1], 0.0f, 1.0f, 0.0f);
        m.rotate(d.aim[0], 1.0f, 0.0f, 0.0f);
    }
    // The square's mesh is an MSTS one (its texture along -x, read the right
    // way once an S file's root mirrors it): flipped on a model of glTF axes.
    const bool gltf = ShapeAxes::ofModel(shape.getPathId()) == ShapeAxes::Axes::Gltf;
    m.scale(gltf ? -d.size[0] : d.size[0], d.size[1], 1.0f);
    return m;
}

std::vector<std::shared_ptr<DisplayDocument>> ShapeDisplays::ownDocuments(const ComplexShape &shape) {
    report(shape);
    std::vector<std::shared_ptr<DisplayDocument>> documents;
    for (const ::ShapeDisplays::Display &d : shape.displays()) {
        // Cameras, mirrors and View displays show no document.
        const QString path = d.kind == ::ShapeDisplays::Display::Kind::Document ? documentPath(shape, d) : QString();
        documents.push_back(path.isEmpty() ? nullptr
                : std::make_shared<DisplayDocument>(path, documentSize(shape, d), d.refreshSeconds, d.input));
        // A texture an .e3d model takes: drawn bottom row first.
        if (documents.back() != nullptr)
            documents.back()->setBottomRowFirst(!d.square && shape.texturesBottomUp());
    }
    return documents;
}

void ShapeDisplays::overrideTextures(ComplexShape &shape, unsigned int stateId) {
    for (size_t i = 0; i < blocks.size(); ++i) {
        const ::ShapeDisplays::Display &d = blocks[i];
        // A View display's texture: its camera's picture (glass, unless its
        // .sd says).
        if (d.kind == ::ShapeDisplays::Display::Kind::View && !d.image.isEmpty()) {
            const std::shared_ptr<ViewSurface> view = viewOf(d);
            const unsigned int texture = view != nullptr ? view->texture : 0;
            if (texture != shown[i].texture)
                shape.setTextureOverride(stateId, d.image, texture,
                                         d.surfaceStated ? d.surface : ::ShapeDisplays::Display::Surface::Glass);
            shown[i].texture = texture;
            continue;
        }
        DisplayDocument *document = docs[i].get();
        if (d.image.isEmpty() || document == nullptr || document->failed())
            continue;
        const unsigned int texture = document->texture();
        if (texture != shown[i].texture)
            shape.setTextureOverride(stateId, d.image, texture, document->shownSurface(d, d.surface));
        shown[i].texture = texture;
    }
}

void ShapeDisplays::push(RenderQueue &queue, ComplexShape &shape, unsigned int stateId, quint32 selectionId,
                         unsigned int frame, float distance) {
    overrideTextures(shape, stateId);
    using Kind = ::ShapeDisplays::Display::Kind;
    for (size_t i = 0; i < blocks.size(); ++i) {
        const ::ShapeDisplays::Display &d = blocks[i];
        DisplayDocument *document = docs[i].get();
        Shown &s = shown[i];
        unsigned int texture = 0;
        ::ShapeDisplays::Display::Surface surface = ::ShapeDisplays::Display::Surface::Glass;
        if (d.kind == Kind::Camera || d.kind == Kind::Mirror) {
            // Placed for the frame: the queue's transform (the shape's, in
            // the submission space) and its square.
            if (surfaces[i] == nullptr)
                surfaces[i] = registry->make(d, owner);
            ViewSurface *view = surfaces[i].get();
            if (view == nullptr)
                continue;
            if (s.part == -2)
                s.part = squarePart(shape, d);
            QMatrix4x4 placed;
            std::copy(queue.transform(), queue.transform() + 16, placed.data());
            view->pose = placed * squareMatrix(shape, stateId, s.part, d);
            // A mirror's glass turned in its housing: the plane it reflects in.
            view->aimedFace = d.kind == Kind::Mirror && (d.aim[0] != 0.0f || d.aim[1] != 0.0f)
                    ? (placed * squareMatrix(shape, stateId, s.part, d, true))
                              .mapVector(QVector3D(0.0f, 0.0f, 1.0f)).normalized()
                    : QVector3D();
            view->placedFrame = frame;
            // A mirror's glass shows its picture while reflections are on.
            if (d.kind == Kind::Camera || !Game::environmentMapEnabled)
                continue;
            texture = view->texture;
        } else if (d.kind == Kind::View) {
            const std::shared_ptr<ViewSurface> view = viewOf(d);
            if (view == nullptr)
                continue;
            view->shownFrame = frame;
            // On an .e3d model's texture: its rows bottom first.
            if (!d.square && shape.texturesBottomUp())
                view->bottomRowFirst = true;
            texture = view->texture;
            if (d.surfaceStated)
                surface = d.surface;
        } else {
            if (document == nullptr || document->failed())
                continue;
            document->see(frame, distance);
            texture = document->texture();
            // Glass unless paper (its .sd's, else its document's).
            surface = document->shownSurface(d, ::ShapeDisplays::Display::Surface::Glass);
        }
        if (!d.square || texture == 0)
            continue;
        // A mirror's glass in its outline's shape, else the square.
        int vertices = 6;
        const MeshHandle mesh = d.kind == Kind::Mirror && !d.outline.isEmpty() ? outlineMesh(d.outline, vertices)
                                                                              : squareMesh();
        if (!mesh.valid())
            return;
        if (s.part == -2)
            s.part = squarePart(shape, d);
        if (s.square == nullptr) {
            s.square = new RenderItem();
            RenderItem &r = *s.square;
            r.mesh.handle = mesh;
            r.mesh.first = 0;
            r.mesh.count = vertices;
            r.mesh.primitive = RenderItem::PRIMITIVE_TRIANGLES;
            r.setVertexAttributes(RenderItem::VNTA);
            ::ShapeDisplays::applySurface(r, surface == ::ShapeDisplays::Display::Surface::Paper
                                                     ? surface : ::ShapeDisplays::Display::Surface::Glass);
            r.material.surface = RenderItem::SURFACE_OPAQUE;
            r.material.doubleSided = true;
            r.shared = true;
        }
        s.texture = texture;
        s.square->material.textured = true;
        s.square->material.textureId = -1;
        s.square->material.textureObject = texture;
        const QMatrix4x4 m = squareMatrix(shape, stateId, s.part, d);
        std::copy(m.constData(), m.constData() + 16, s.matrix);
        s.square->msMatrix = s.matrix;
        s.square->setSelectionId(selectionId);
        queue.submit(s.square, selectionId, RenderQueue::SUBMIT_ORDERED);
    }
}

bool ShapeDisplays::hitSquare(const QMatrix4x4 &square, QSize size, const float *origin, const float *direction,
                              float &distance, float &x, float &y) {
    bool invertible = false;
    const QMatrix4x4 inverse = square.inverted(&invertible);
    if (!invertible)
        return false;
    const QVector3D o = inverse.map(QVector3D(origin[0], origin[1], origin[2]));
    const QVector3D d = inverse.mapVector(QVector3D(direction[0], direction[1], direction[2]));
    if (std::fabs(d.z()) < 1e-9f)
        return false;
    // The ray's parameter is the same through an affine map.
    const float t = -o.z() / d.z();
    if (t <= 0.0f)
        return false;
    const QVector3D p = o + t * d;
    if (std::fabs(p.x()) > 0.5f || std::fabs(p.y()) > 0.5f)
        return false;
    // The square's mesh: the texture's left (u 0) at x 0.5, its top (v 0)
    // at y 0.5 (squareMesh).
    distance = t;
    x = (0.5f - p.x()) * float(size.width());
    y = (0.5f - p.y()) * float(size.height());
    return true;
}

ShapeDisplays::Touched ShapeDisplays::pick(const ComplexShape &shape, unsigned int stateId,
                                           const QMatrix4x4 &placement, const float *origin,
                                           const float *direction) {
    Touched best;
    if (origin == nullptr || direction == nullptr)
        return best;
    eachSquare(shape, stateId, placement.constData(),
               [&](const std::shared_ptr<DisplayDocument> &document, QSize size, const QMatrix4x4 &square) {
                   float distance = 0.0f, x = 0.0f, y = 0.0f;
                   if (!hitSquare(square, size, origin, direction, distance, x, y))
                       return;
                   if (best.document == nullptr || distance < best.distance) {
                       best = {document, distance, x, y};
                       std::copy(square.constData(), square.constData() + 16, best.square);
                   }
               });
    return best;
}

void ShapeDisplays::eachSquare(const ComplexShape &shape, unsigned int stateId, const float *transform,
                               const std::function<void(const std::shared_ptr<DisplayDocument> &, QSize,
                                                        const QMatrix4x4 &)> &take) {
    QMatrix4x4 placed;
    if (transform != nullptr)
        std::copy(transform, transform + 16, placed.data());
    for (size_t i = 0; i < blocks.size(); ++i) {
        const ::ShapeDisplays::Display &d = blocks[i];
        const std::shared_ptr<DisplayDocument> &document = docs[i];
        if (!d.square || document == nullptr || document->failed())
            continue;
        Shown &s = shown[i];
        if (s.part == -2)
            s.part = squarePart(shape, d);
        take(document, documentSize(shape, d), placed * squareMatrix(shape, stateId, s.part, d));
    }
}

void ShapeDisplays::release(ComplexShape &shape, unsigned int stateId) {
    for (size_t i = 0; i < blocks.size(); ++i) {
        Shown &s = shown[i];
        if (!blocks[i].image.isEmpty() && s.texture != 0)
            shape.setTextureOverride(stateId, blocks[i].image, 0, blocks[i].surface);
        s.texture = 0;
        if (s.square != nullptr)
            Renderer::retirePacket(s.square);
        s.square = nullptr;
    }
}

}
