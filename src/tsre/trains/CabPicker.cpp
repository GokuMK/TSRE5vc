#include <tsre/trains/CabPicker.h>
#include <QFileInfo>
#include <QMatrix4x4>
#include <algorithm>
#include <cmath>
#include <limits>
#include <tsre/math3d/Intersections.h>
#include <tsre/shape/SFileComplex.h>
#include <tsre/trains/CabView.h>

bool CabPicker::interactive(const QString &kind) {
    for (const char *k : {"Lever", "TwoState", "TriState", "MultiState", "CombinedControl"})
        if (kind.compare(QLatin1String(k), Qt::CaseInsensitive) == 0)
            return true;
    return false;
}

void CabPicker::add(Part part) {
    // Its sphere: round the middle of its box, through its farthest point.
    const std::vector<float> &p = part.points;
    if (p.size() < 9)
        return;
    float low[3] = {p[0], p[1], p[2]}, high[3] = {p[0], p[1], p[2]};
    for (size_t i = 0; i + 2 < p.size(); i += 3)
        for (int k = 0; k < 3; ++k) {
            low[k] = std::min(low[k], p[i + size_t(k)]);
            high[k] = std::max(high[k], p[i + size_t(k)]);
        }
    float farthest = 0.0f;
    for (int k = 0; k < 3; ++k)
        part.center[k] = 0.5f * (low[k] + high[k]);
    for (size_t i = 0; i + 2 < p.size(); i += 3) {
        const float dx = p[i] - part.center[0], dy = p[i + 1] - part.center[1], dz = p[i + 2] - part.center[2];
        farthest = std::max(farthest, dx * dx + dy * dy + dz * dz);
    }
    part.radius = std::sqrt(farthest);
    list.push_back(std::move(part));
}

std::shared_ptr<const CabPicker> CabPicker::make(const SFileComplex &shape, const CabView &view,
                                                 const CabParts &parts, const std::vector<int> &keyParts) {
    auto picker = std::make_shared<CabPicker>();
    for (const CabParts::Control &c : parts.controls) {
        if (c.control < 0 || size_t(c.control) >= view.controls().size()
                || !interactive(view.controls()[size_t(c.control)].kind))
            continue;
        std::vector<int> taken;
        for (int index : c.parts)
            if (!shape.partBright(index))
                taken.push_back(index);
        if (taken.empty())
            taken = c.parts;
        for (int index : taken) {
            Part part;
            part.part = index;
            part.control = c.control;
            if (shape.partTriangles(index, part.points, part.uvs))
                picker->add(std::move(part));
        }
    }
    for (int index : keyParts) {
        Part part;
        part.part = index;
        part.key = true;
        if (shape.partTriangles(index, part.points, part.uvs))
            picker->add(std::move(part));
    }
    return picker;
}

CabPicker::Loaded CabPicker::load(const QString &shapePath, const CabView &view, const CabParts &parts,
                                  const std::vector<int> &keyParts) {
    const QFileInfo file(shapePath);
    Loaded loaded;
    loaded.shape = std::make_shared<SFileComplex>(shapePath, file.fileName(), file.path());
    if (loaded.shape->loadData())
        loaded.picker = make(*loaded.shape, view, parts, keyParts);
    return loaded;
}

CabPicker::Hit CabPicker::pick(const float *origin, const float *direction,
                               const std::function<bool(int part, float *matrix)> &place,
                               const std::function<bool(const Part &part)> &accept) const {
    Hit best;
    float bestDistance = std::numeric_limits<float>::max();
    const QVector3D from(origin[0], origin[1], origin[2]), way(direction[0], direction[1], direction[2]);
    const float wayLength = way.length();
    if (wayLength <= 0.0f)
        return best;
    for (const Part &part : list) {
        // A screen's part (no control) only where asked for: a control
        // behind its glass stays the press's, the wheel's and the hover's.
        // A display's key of its own (Part::key) as a control.
        if (accept ? !accept(part) : (part.control < 0 && !part.key))
            continue;
        QMatrix4x4 m;
        if (!place(part.part, m.data()))
            continue;
        bool invertible = false;
        const QMatrix4x4 inverse = m.inverted(&invertible);
        if (!invertible)
            continue;
        // The ray in the part's space.
        const QVector3D o = inverse.map(from), d = inverse.mapVector(way);
        const float local[3] = {o.x(), o.y(), o.z()}, along[3] = {d.x(), d.y(), d.z()};
        float t = 0.0f;
        if (!Intersections::raySphere(local, along, part.center, part.radius, t))
            continue;
        const std::vector<float> &p = part.points;
        for (size_t i = 0; i + 8 < p.size(); i += 9) {
            float u = 0.0f, v = 0.0f;
            if (!Intersections::rayTriangle(local, along, &p[i], &p[i + 3], &p[i + 6], t, u, v))
                continue;
            // Back in the ray's space, where the parts compare.
            const QVector3D at = m.map(QVector3D(o + d * t));
            const float distance = (at - from).length() / wayLength;
            if (distance >= bestDistance)
                continue;
            bestDistance = distance;
            best.control = part.control;
            best.part = part.part;
            best.distance = distance;
            best.point[0] = at.x();
            best.point[1] = at.y();
            best.point[2] = at.z();
            for (int c = 0; c < 3; ++c) {
                const QVector3D corner = m.map(QVector3D(p[i + 3 * c], p[i + 3 * c + 1], p[i + 3 * c + 2]));
                best.corners[3 * c] = corner.x();
                best.corners[3 * c + 1] = corner.y();
                best.corners[3 * c + 2] = corner.z();
            }
            const size_t triangle = i / 9 * 6;
            if (triangle + 5 < part.uvs.size()) {
                const float *uv = &part.uvs[triangle];
                best.uv[0] = uv[0] + u * (uv[2] - uv[0]) + v * (uv[4] - uv[0]);
                best.uv[1] = uv[1] + u * (uv[3] - uv[1]) + v * (uv[5] - uv[1]);
                std::copy(uv, uv + 6, best.cornerUvs);
            }
        }
    }
    return best;
}
