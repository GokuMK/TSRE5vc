/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/camera/DisplayFocus.h>

#include <QMatrix4x4>
#include <QVector3D>
#include <QVector4D>

#include <algorithm>
#include <cmath>

namespace {

QVector3D vec(const float *v) { return QVector3D(v[0], v[1], v[2]); }

void put(const QVector3D &v, float *out) {
    out[0] = v.x();
    out[1] = v.y();
    out[2] = v.z();
}

// Eased: slow at both ends.
float smooth(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

}

bool DisplayFocus::viewOf(const float *viewProjection, View &view) {
    QMatrix4x4 m;
    std::copy(viewProjection, viewProjection + 16, m.data());
    bool invertible = false;
    const QMatrix4x4 inverse = m.inverted(&invertible);
    if (!invertible)
        return false;
    // The eye: what the projection sends to w 0 (on the view's axis).
    const QVector4D eye = inverse * QVector4D(0.0f, 0.0f, 1.0f, 0.0f);
    if (std::fabs(eye.w()) < 1e-12f)
        return false;
    const auto at = [&inverse](float x, float y, float z) {
        return (inverse * QVector4D(x, y, z, 1.0f)).toVector3DAffine();
    };
    const QVector3D e = eye.toVector3DAffine();
    const QVector3D forward = (at(0.0f, 0.0f, 1.0f) - at(0.0f, 0.0f, -1.0f)).normalized();
    QVector3D right = at(1.0f, 0.0f, -1.0f) - at(-1.0f, 0.0f, -1.0f);
    right = (right - QVector3D::dotProduct(right, forward) * forward).normalized();
    const QVector3D up = QVector3D::crossProduct(right, forward);
    const QVector3D edge = at(1.0f, 0.0f, -1.0f) - e, top = at(0.0f, 1.0f, -1.0f) - e;
    const float ahead = QVector3D::dotProduct(edge, forward), aheadTop = QVector3D::dotProduct(top, forward);
    if (forward.isNull() || right.isNull() || ahead <= 0.0f || aheadTop <= 0.0f)
        return false;
    put(e, view.eye);
    put(right, view.right);
    put(up, view.up);
    put(forward, view.forward);
    view.tanAcross = QVector3D::dotProduct(edge, right) / ahead;
    view.tanUp = QVector3D::dotProduct(top, up) / aheadTop;
    view.nearPlane = QVector3D::dotProduct(at(0.0f, 0.0f, -1.0f) - e, forward);
    return view.tanAcross > 0.0f && view.tanUp > 0.0f && view.nearPlane > 0.0f;
}

DisplayFocus::View DisplayFocus::viewFrom(const float *eye, const float *target, const float *up, float tanAcross,
                                          float tanUp, float nearPlane) {
    View view;
    view.nearPlane = nearPlane;
    const QVector3D forward = (vec(target) - vec(eye)).normalized();
    const QVector3D right = QVector3D::crossProduct(forward, vec(up)).normalized();
    put(vec(eye), view.eye);
    put(forward, view.forward);
    put(right, view.right);
    put(QVector3D::crossProduct(right, forward), view.up);
    view.tanAcross = tanAcross;
    view.tanUp = tanUp;
    return view;
}

DisplayFocus::Face DisplayFocus::squareFace(const float *matrix) {
    QMatrix4x4 m;
    std::copy(matrix, matrix + 16, m.data());
    Face face;
    put(m.map(QVector3D(0.0f, 0.0f, 0.0f)), face.centre);
    put(m.mapVector(QVector3D(-1.0f, 0.0f, 0.0f)), face.across);
    put(m.mapVector(QVector3D(0.0f, 1.0f, 0.0f)), face.up);
    return face;
}

bool DisplayFocus::textureFace(const float *corners, const float *uvs, const float *at, Face &face) {
    const QVector3D p0 = vec(corners), e1 = vec(corners + 3) - p0, e2 = vec(corners + 6) - p0;
    const float t1u = uvs[2] - uvs[0], t1v = uvs[3] - uvs[1], t2u = uvs[4] - uvs[0], t2v = uvs[5] - uvs[1];
    const float det = t1u * t2v - t2u * t1v;
    if (std::fabs(det) < 1e-12f)
        return false;
    // The texture's plane: a point at (u, v) is p0 + (u - u0) Eu + (v - v0) Ev.
    const QVector3D eu = (e1 * t2v - e2 * t1v) / det, ev = (e2 * t1u - e1 * t2u) / det;
    const float u = std::floor(at[0]) + 0.5f, v = std::floor(at[1]) + 0.5f;
    put(p0 + (u - uvs[0]) * eu + (v - uvs[1]) * ev, face.centre);
    put(eu, face.across);
    put(ev, face.up);
    return !QVector3D::crossProduct(eu, ev).isNull();
}

DisplayFocus::Face DisplayFocus::moved(const Face &face, const View &from, const View &to) {
    const auto local = [&from](const QVector3D &v) {
        return QVector3D(QVector3D::dotProduct(v, vec(from.right)), QVector3D::dotProduct(v, vec(from.up)),
                         QVector3D::dotProduct(v, vec(from.forward)));
    };
    const auto world = [&to](const QVector3D &l) {
        return l.x() * vec(to.right) + l.y() * vec(to.up) + l.z() * vec(to.forward);
    };
    Face out;
    put(vec(to.eye) + world(local(vec(face.centre) - vec(from.eye))), out.centre);
    put(world(local(vec(face.across))), out.across);
    put(world(local(vec(face.up))), out.up);
    return out;
}

bool DisplayFocus::lookAt(const Face &face, const View &view, float *eye, float *forward, float *zoom) {
    const QVector3D across = vec(face.across), up = vec(face.up), centre = vec(face.centre);
    QVector3D normal = QVector3D::crossProduct(across, up);
    if (normal.isNull() || view.tanAcross <= 0.0f || view.tanUp <= 0.0f)
        return false;
    normal.normalize();
    // The side the view is on.
    if (QVector3D::dotProduct(vec(view.eye) - centre, normal) < 0.0f)
        normal = -normal;
    const float needed = std::max(across.length() / (2.0f * WidthShare * view.tanAcross),
                                  up.length() / (2.0f * HeightShare * view.tanUp));
    const float distance = std::max(needed, NearShare * view.nearPlane);
    put(centre + distance * normal, eye);
    // A display lying flat (a cab radio on the desk): looked at from
    // MostSteep, so the camera (no roll; its pitch stops short of straight
    // down or up) has it upright, its top up the view: heading towards its
    // top looking down, away from it looking up.
    QVector3D look = -normal;
    const QVector3D level(up.x(), 0.0f, up.z());
    if (std::fabs(look.y()) > std::sin(MostSteep) && !level.isNull()) {
        const float sign = look.y() < 0.0f ? -1.0f : 1.0f;
        look = -sign * level.normalized() * std::cos(MostSteep) + QVector3D(0.0f, sign * std::sin(MostSteep), 0.0f);
    }
    put(look, forward);
    if (zoom != nullptr)
        *zoom = needed < distance ? needed / distance : 1.0f;
    return true;
}

DisplayFocus::Pose DisplayFocus::mix(const Pose &a, const Pose &b, float t) {
    Pose out;
    for (int k = 0; k < 3; ++k)
        out.position[k] = a.position[k] + (b.position[k] - a.position[k]) * t;
    // The yaw the short way round.
    const float yaw = std::remainder(b.look[0] - a.look[0], float(2.0 * M_PI));
    out.look[0] = a.look[0] + yaw * t;
    out.look[1] = a.look[1] + (b.look[1] - a.look[1]) * t;
    out.zoom = a.zoom + (b.zoom - a.zoom) * t;
    return out;
}

void DisplayFocus::begin(const Pose &head, const Pose &from, const Pose &target) {
    if (mode == Mode::None)
        headPose = head;
    fromPose = from;
    targetPose = target;
    progress = 0.0f;
    share = 0.0f;
    mode = Mode::In;
}

void DisplayFocus::out(bool held) {
    if (held && (mode == Mode::In || mode == Mode::Rest || mode == Mode::Return)) {
        if (mode == Mode::In)
            share = progress;
        outFrom = share;
        mode = Mode::Out;
    } else if (!held && mode == Mode::Out) {
        mode = 1.0f - share < OutCommit ? Mode::Return : Mode::Back;
    }
}

void DisplayFocus::outHeld(float seconds) {
    if (mode == Mode::Out)
        share = outFrom - std::max(0.0f, seconds) / OutSeconds;
}

void DisplayFocus::back() {
    if (mode == Mode::In)
        share = progress;
    if (mode != Mode::None)
        mode = Mode::Back;
}

void DisplayFocus::end() {
    mode = Mode::None;
    progress = share = 0.0f;
}

bool DisplayFocus::step(float seconds, Pose &pose) {
    seconds = std::max(0.0f, seconds);
    switch (mode) {
    case Mode::None:
        pose = headPose;
        return false;
    case Mode::In:
        progress = std::min(1.0f, progress + seconds / InSeconds);
        pose = mix(fromPose, targetPose, smooth(progress));
        if (progress >= 1.0f) {
            mode = Mode::Rest;
            share = 1.0f;
        }
        return true;
    case Mode::Rest:
        pose = mix(headPose, targetPose, smooth(share));
        return true;
    case Mode::Return:
        share = std::min(1.0f, share + seconds / InSeconds);
        pose = mix(headPose, targetPose, smooth(share));
        if (share >= 1.0f)
            mode = Mode::Rest;
        return true;
    case Mode::Out:
    case Mode::Back:
        // Out by outHeld (E's time held), back by the frames.
        if (mode == Mode::Back)
            share -= seconds / InSeconds;
        if (share <= 0.0f) {
            end();
            pose = headPose;
            return false;
        }
        pose = mix(headPose, targetPose, smooth(share));
        return true;
    }
    return false;
}
