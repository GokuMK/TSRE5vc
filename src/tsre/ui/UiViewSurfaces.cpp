/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/ui/UiViewSurfaces.h>
#include <tsre/Game.h>
#include <tsre/renderer/Renderer.h>
#include <tsre/ui/UiDisplay.h>
#include <tsre/ui/UiRuntime.h>

#include <QElapsedTimer>
#include <QVector3D>
#include <QtMath>
#include <QtGlobal>
#include <RmlUi/Core/Element.h>
#include <RmlUi/Core/ElementDocument.h>
#include <algorithm>
#include <cmath>
#include <limits>

namespace Ui {

using Kind = ::ShapeDisplays::Display::Kind;

struct ViewSurfaces::Entry {
    std::weak_ptr<ViewSurface> surface;
    // The texture its surface shows now and who made it: the renderer's
    // view (freed with releaseUiTexture), else the placeholder's (freed with
    // it).
    unsigned int texture = 0;
    bool rendererMade = false;
    std::unique_ptr<Display> placeholder;
    // Drawn into a texture of rows bottom first (the placeholder's state).
    bool placeholderBottomFirst = false;
};

namespace {

qint64 nowMs() {
    static QElapsedTimer clock;
    if (!clock.isValid())
        clock.start();
    return clock.elapsed();
}

// Never drawn: overdue more than any drawn one.
constexpr qint64 NeverDrawn = std::numeric_limits<qint64>::max() / 4;

}

ViewSurfaces &ViewSurfaces::instance() {
    static ViewSurfaces surfaces;
    return surfaces;
}

ViewSurfaces::ViewSurfaces() = default;
ViewSurfaces::~ViewSurfaces() = default;

namespace {
std::optional<ViewSurfaces::Mode> forcedMode;
}

void ViewSurfaces::forceMode(std::optional<Mode> mode) {
    forcedMode = mode;
}

ViewSurfaces::Mode ViewSurfaces::mode() {
    if (forcedMode)
        return *forcedMode;
    static const Mode read = [] {
        const QByteArray value = qgetenv("TSRE_VIEW_SURFACES").trimmed().toLower();
        return value == "off" ? Mode::Off : value == "placeholder" || value == "placeholders" ? Mode::Placeholders
                                                                                                : Mode::Views;
    }();
    return read;
}

std::shared_ptr<ViewSurface> ViewSurfaces::make(const ::ShapeDisplays::Display &block, const ViewSurface::Owner &owner) {
    if (mode() == Mode::Off || (block.kind != Kind::Camera && block.kind != Kind::Mirror))
        return nullptr;
    auto surface = std::make_shared<ViewSurface>();
    surface->kind = block.kind;
    surface->name = block.name;
    surface->fov = block.fov > 1.0f && block.fov < 179.0f ? block.fov : 60.0f;
    surface->farthest = block.farthest;
    surface->refreshSeconds = std::max(0.0f, block.refreshSeconds);
    surface->owner = owner;
    QSize size(block.resolution[0], block.resolution[1]);
    if (size.width() < 1 || size.height() < 1) {
        if (block.kind == Kind::Mirror && block.size[0] > 0.0f && block.size[1] > 0.0f) {
            // 256 pixels along the glass's longer side.
            const float w = std::fabs(block.size[0]), h = std::fabs(block.size[1]);
            const float scale = 256.0f / std::max(w, h);
            size = QSize(std::max(16, int(std::lround(w * scale))), std::max(16, int(std::lround(h * scale))));
        } else {
            size = QSize(512, 384);
        }
    }
    surface->size = size.boundedTo(QSize(4096, 4096));
    auto entry = std::make_unique<Entry>();
    entry->surface = surface;
    entries.push_back(std::move(entry));
    return surface;
}

std::shared_ptr<ViewSurface> ViewSurfaces::find(const ViewSurface::Owner &owner, const QString &name) const {
    std::shared_ptr<ViewSurface> nearest;
    int distance = std::numeric_limits<int>::max();
    for (const auto &entry : entries) {
        std::shared_ptr<ViewSurface> s = entry->surface.lock();
        if (s == nullptr || s->kind != Kind::Camera || s->name.compare(name, Qt::CaseInsensitive) != 0)
            continue;
        if (s->owner == owner)
            return s;
        // Its train's: the nearest car's.
        const int apart = std::abs(s->owner.car - std::max(owner.car, 0));
        if (owner.onTrain() && s->owner.onTrain() && s->owner.train == owner.train
                && s->owner.standing == owner.standing && apart < distance) {
            distance = apart;
            nearest = s;
        }
    }
    return nearest;
}

int ViewSurfaces::count() const {
    int n = 0;
    for (const auto &entry : entries)
        n += entry->surface.expired() ? 0 : 1;
    return n;
}

void ViewSurfaces::free(Renderer &renderer, Entry &entry) {
    if (entry.rendererMade && entry.texture != 0)
        renderer.releaseUiTexture(entry.texture);
    if (entry.placeholder != nullptr)
        entry.placeholder->release(renderer);
    entry.placeholder.reset();
    entry.texture = 0;
    entry.rendererMade = false;
}

void ViewSurfaces::prepare(Renderer &renderer) {
    for (auto it = entries.begin(); it != entries.end();) {
        if ((*it)->surface.expired()) {
            free(renderer, **it);
            it = entries.erase(it);
        } else {
            ++it;
        }
    }
    if (mode() == Mode::Off)
        return;
    // Placeholders only on request (TSRE_VIEW_SURFACES=placeholder: to place
    // cameras and mirrors; the user 2026-12-01); otherwise nothing until the
    // renderer's first view.
    const bool placeholders = mode() == Mode::Placeholders;
    for (const auto &entry : entries) {
        std::shared_ptr<ViewSurface> s = entry->surface.lock();
        if (!placeholders) {
            if (entry->placeholder != nullptr) {
                // Its texture the surface's until a view: none now.
                if (!entry->rendererMade) {
                    entry->texture = 0;
                    s->texture = 0;
                    s->placeholder = false;
                    ++s->version;
                }
                entry->placeholder->release(renderer);
                entry->placeholder.reset();
            }
            continue;
        }
        if (entry->placeholder != nullptr && entry->placeholderBottomFirst == s->bottomRowFirst && s->texture != 0)
            continue;
        if (entry->placeholder == nullptr) {
            auto display = std::make_unique<Display>(s->size.width(), s->size.height());
            if (display->context() == nullptr || Runtime::get() == nullptr
                    || !display->load(Runtime::get()->folder() + "/view-placeholder.rml"))
                continue;
            if (Rml::ElementDocument *document = display->document()) {
                if (Rml::Element *name = document->GetElementById("name"))
                    name->SetInnerRML(s->name.toHtmlEscaped().toStdString());
                document->SetClass(s->kind == Kind::Mirror ? "mirror" : "camera", true);
            }
            entry->placeholder = std::move(display);
        }
        entry->placeholder->setBottomRowFirst(s->bottomRowFirst);
        entry->placeholderBottomFirst = s->bottomRowFirst;
        entry->placeholder->update();
        const unsigned int texture = entry->placeholder->draw(renderer);
        if (texture == 0)
            continue;
        entry->texture = texture;
        entry->rendererMade = false;
        s->texture = texture;
        s->placeholder = true;
        ++s->version;
    }
}

void ViewSurfaces::cameraMatrices(const QMatrix4x4 &pose, float fov, float aspect, float farthest, ViewRequest &out) {
    const QVector3D place = pose.map(QVector3D(0.0f, 0.0f, 0.0f));
    QVector3D look = pose.mapVector(QVector3D(0.0f, 0.0f, 1.0f)).normalized();
    QVector3D up = pose.mapVector(QVector3D(0.0f, 1.0f, 0.0f));
    up = (up - QVector3D::dotProduct(up, look) * look).normalized();
    if (up.isNull())
        up = std::fabs(look.y()) < 0.9f ? QVector3D(0.0f, 1.0f, 0.0f) : QVector3D(1.0f, 0.0f, 0.0f);
    QMatrix4x4 view;
    view.lookAt(place, place + look, up);
    QMatrix4x4 projection;
    out.nearest = Nearest;
    out.farthest = farthest > Nearest ? farthest : DefaultFarthest;
    const float a = aspect > 0.0f ? aspect : 1.0f;
    projection.perspective(fov, a, out.nearest, out.farthest);
    const float half = std::tan(qDegreesToRadians(fov * 0.5f));
    out.frustum[0] = -half * a;
    out.frustum[1] = half * a;
    out.frustum[2] = -half;
    out.frustum[3] = half;
    out.clips = false;
    std::copy(view.constData(), view.constData() + 16, out.view);
    std::copy(projection.constData(), projection.constData() + 16, out.projection);
    out.eye[0] = place.x();
    out.eye[1] = place.y();
    out.eye[2] = place.z();
    out.flipped = false;
}

bool ViewSurfaces::mirrorMatrices(const QMatrix4x4 &glass, const float *eye, float farthest, ViewRequest &out,
                                  const QVector3D *aimedFace) {
    const QVector3D centre = glass.map(QVector3D(0.0f, 0.0f, 0.0f));
    const QVector3D across = glass.mapVector(QVector3D(1.0f, 0.0f, 0.0f));
    const QVector3D upward = glass.mapVector(QVector3D(0.0f, 1.0f, 0.0f));
    const QVector3D face = glass.mapVector(QVector3D(0.0f, 0.0f, 1.0f)).normalized();
    const QVector3D e(eye[0], eye[1], eye[2]);
    if (QVector3D::dotProduct(e - centre, face) <= 1e-3f || across.isNull() || upward.isNull() || face.isNull())
        return false;
    // The eye reflected in the plane the glass reflects in (its own, or
    // turned in its housing), looking out through the glass.
    const QVector3D reflecting = aimedFace != nullptr && !aimedFace->isNull() ? aimedFace->normalized() : face;
    const float fromPlane = QVector3D::dotProduct(e - centre, reflecting);
    if (fromPlane <= 1e-3f)
        return false;
    const QVector3D reflected = e - 2.0f * fromPlane * reflecting;
    // Its distance to the glass (the near plane).
    const float d = QVector3D::dotProduct(centre - reflected, face);
    if (d <= 1e-3f)
        return false;
    QVector3D up = (upward - QVector3D::dotProduct(upward, face) * face).normalized();
    QMatrix4x4 view;
    view.lookAt(reflected, reflected + face, up);
    // The glass's edges in the view's space: the texture's left (u 0) at
    // the square's +x, its top (v 0) at its +y (Ui::ShapeDisplays'
    // squareMesh); its plane at d.
    const float left = view.map(centre + 0.5f * across).x();
    const float right = view.map(centre - 0.5f * across).x();
    const float top = view.map(centre + 0.5f * upward).y();
    const float bottom = view.map(centre - 0.5f * upward).y();
    if (std::fabs(right - left) < 1e-6f || std::fabs(top - bottom) < 1e-6f)
        return false;
    out.nearest = d;
    out.farthest = std::max(farthest > 0.0f ? farthest : DefaultFarthest, d + 1.0f);
    QMatrix4x4 projection;
    projection.frustum(left, right, bottom, top, out.nearest, out.farthest);
    std::copy(view.constData(), view.constData() + 16, out.view);
    std::copy(projection.constData(), projection.constData() + 16, out.projection);
    out.eye[0] = reflected.x();
    out.eye[1] = reflected.y();
    out.eye[2] = reflected.z();
    out.flipped = (right < left) != (top < bottom);
    out.frustum[0] = left / d;
    out.frustum[1] = right / d;
    out.frustum[2] = bottom / d;
    out.frustum[3] = top / d;
    out.clips = true;
    out.plane[0] = face.x();
    out.plane[1] = face.y();
    out.plane[2] = face.z();
    out.plane[3] = -QVector3D::dotProduct(face, centre);
    return true;
}

int ViewSurfaces::budget() {
    static const int views = qEnvironmentVariableIsSet("TSRE_VIEW_BUDGET")
            ? std::max(0, qEnvironmentVariableIntValue("TSRE_VIEW_BUDGET")) : ViewBudget;
    return views;
}

std::vector<int> ViewSurfaces::pick(const std::vector<qint64> &overdue, int budget) {
    std::vector<int> order;
    for (int i = 0; i < int(overdue.size()); ++i)
        if (overdue[size_t(i)] >= 0)
            order.push_back(i);
    std::stable_sort(order.begin(), order.end(), [&overdue](int a, int b) {
        return overdue[size_t(a)] > overdue[size_t(b)];
    });
    if (int(order.size()) > budget)
        order.resize(size_t(std::max(budget, 0)));
    return order;
}

std::vector<ViewRequest> ViewSurfaces::due(const Renderer &renderer, const float *eye, unsigned int frame) {
    requested.clear();
    std::vector<ViewRequest> out;
    if (mode() != Mode::Views || !renderer.drawsViews() || eye == nullptr)
        return out;
    const qint64 now = nowMs();
    const QVector3D e(eye[0], eye[1], eye[2]);
    // One budget for mirrors and cameras (the user, renderer task 53), the
    // most overdue first: a mirror wants a picture every frame (overdue
    // since it was drawn), a camera every RefreshRate (overdue past it).
    std::vector<std::shared_ptr<ViewSurface>> candidates;
    std::vector<ViewRequest> made;
    std::vector<qint64> overdue;
    for (Kind kind : {Kind::Mirror, Kind::Camera}) {
        for (const auto &entry : entries) {
            std::shared_ptr<ViewSurface> s = entry->surface.lock();
            if (s == nullptr || s->kind != kind || s->placedFrame != frame)
                continue;
            ViewRequest r;
            r.kind = kind == Kind::Mirror ? ViewRequest::Kind::Mirror : ViewRequest::Kind::Camera;
            if (kind == Kind::Mirror) {
                if (!Game::environmentMapEnabled
                        || (s->pose.map(QVector3D(0.0f, 0.0f, 0.0f)) - e).length() > MirrorReach
                        || !mirrorMatrices(s->pose, eye, s->farthest, r, &s->aimedFace))
                    continue;
                overdue.push_back(s->drawnAt < 0 ? NeverDrawn : now - s->drawnAt);
            } else {
                if (s->shownFrame != frame)
                    continue;
                cameraMatrices(s->pose, s->fov, float(s->size.width()) / float(s->size.height()), s->farthest, r);
                const qint64 since = s->drawnAt < 0 ? NeverDrawn : now - s->drawnAt;
                overdue.push_back(s->drawnAt < 0 ? NeverDrawn : since - qint64(s->refreshSeconds * 1000.0f));
            }
            r.texture = s->placeholder ? 0 : s->texture;
            r.bottomRowFirst = s->bottomRowFirst;
            r.width = s->size.width();
            r.height = s->size.height();
            candidates.push_back(s);
            made.push_back(r);
        }
    }
    for (int i : pick(overdue, budget())) {
        out.push_back(made[size_t(i)]);
        requested.push_back(candidates[size_t(i)]);
    }
    return out;
}

void ViewSurfaces::drawn(const std::vector<ViewRequest> &requests) {
    const qint64 now = nowMs();
    for (size_t i = 0; i < requests.size() && i < requested.size(); ++i) {
        std::shared_ptr<ViewSurface> s = requested[i].lock();
        if (s == nullptr || !requests[i].drawn || requests[i].texture == 0)
            continue;
        for (const auto &entry : entries) {
            if (entry->surface.lock() != s)
                continue;
            // A placeholder's texture is its Display's: the renderer's own
            // from now on (prepare lets the placeholder go).
            entry->texture = requests[i].texture;
            entry->rendererMade = true;
        }
        s->texture = requests[i].texture;
        s->placeholder = false;
        s->drawnAt = now;
        ++s->version;
    }
    requested.clear();
}

void ViewSurfaces::release(Renderer &renderer) {
    for (const auto &entry : entries) {
        free(renderer, *entry);
        if (std::shared_ptr<ViewSurface> s = entry->surface.lock()) {
            s->texture = 0;
            s->placeholder = false;
            s->drawnAt = -1;
            ++s->version;
        }
    }
}

}
