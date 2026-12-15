#include "ShapeCopiesTestSuite.h"
#include "TokenTestSupport.h"
#include <tsre/math3d/GLMatrix.h>
#include <tsre/renderer/OpenGL3Renderer.h>
#include <tsre/renderer/RenderItem.h>
#include <tsre/renderer/SelectionId.h>
#include <tsre/shape/GltfShape.h>
#include <QFile>
#include <QTemporaryDir>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <memory>
#include <random>
#include <vector>

namespace {

using Matrix = std::array<float, 16>;

constexpr int Objects = 12;
constexpr int Copies = 40;

// The queue's planning without a context, its plans in reach.
struct Probe : OpenGL3Renderer {
    using QueueRenderer::planGroups;
    using QueueRenderer::planShadowCasters;
    using QueueRenderer::planLampCasters;
    using QueueRenderer::planGivenCasters;
    using QueueRenderer::planCarCasters;
    using QueueRenderer::planOwnCasters;
    using QueueRenderer::planTrainCasters;
    using QueueRenderer::gatherCarCasters;
    using QueueRenderer::gatherMovingCasters;
    using QueueRenderer::gatherLights;
    using QueueRenderer::groupedOrder;
    using QueueRenderer::groupPlans;
    using QueueRenderer::instanceUpload;
    using QueueRenderer::plannedInstances;
    using QueueRenderer::shadowCasters;
    using QueueRenderer::passes;
    using QueueRenderer::instanceMatrix;
    using QueueRenderer::copyMatrix;
    using QueueRenderer::copyMotion;
    using QueueRenderer::DrawCopy;
    bool tracksMotion() const override { return true; }
    bool instanceRowsFit(int, int) override { return true; }
    void placeView(const float *at, const float *viewProjection) {
        std::copy(at, at + 3, viewPosition);
        cullFrustum = viewProjection != nullptr ? frustumOf(viewProjection) : Frustum();
    }
};

// A draw of either queue: its object and its copy, and where it is drawn.
using Draws = std::map<std::pair<int, int>, Matrix>;

struct Scene {
    std::vector<Matrix> objects;
    std::vector<Matrix> places;
    RenderItem together;
    std::vector<std::unique_ptr<RenderItem>> apart;
    int owners[Objects] = {};

    explicit Scene(std::mt19937 &random) {
        std::uniform_real_distribution<float> unit(-1.0f, 1.0f);
        const auto place = [&](float reach, float smallest, float largest) {
            Matrix m;
            const float yaw = unit(random) * 3.14f, pitch = unit(random) * 1.5f;
            const float scale = smallest + (largest - smallest) * (0.5f + 0.5f * unit(random));
            const float cy = std::cos(yaw), sy = std::sin(yaw), cp = std::cos(pitch), sp = std::sin(pitch);
            m = {cy * scale, 0, -sy * scale, 0, sy * sp * scale, cp * scale, cy * sp * scale, 0,
                 sy * cp * scale, -sp * scale, cy * cp * scale, 0, unit(random) * reach, unit(random) * 4.0f,
                 unit(random) * reach, 1};
            return m;
        };
        for (int i = 0; i < Objects; ++i)
            objects.push_back(place(300.0f, 0.8f, 1.2f));
        for (int i = 0; i < Copies; ++i)
            places.push_back(place(15.0f, 0.05f, 2.0f));
        const float center[3] = {0.1f, 0.5f, -0.2f};
        const float radius = 0.6f;
        const auto fill = [](RenderItem &item) {
            item.mesh.handle.index = 1;
            item.mesh.handle.generation = 1;
            item.mesh.count = 3;
            item.mesh.primitive = RenderItem::PRIMITIVE_TRIANGLES;
            item.mesh.layout = RenderItem::PBR;
            item.shared = true;
            item.pbr.enabled = true;
            RenderItem::Light lamp;
            lamp.intensity = 10.0f;
            lamp.position[1] = 0.5f;
            item.lights = {lamp};
        };
        fill(together);
        for (Matrix &matrix : places) {
            together.addCopy(matrix.data(), center, radius);
            apart.push_back(std::make_unique<RenderItem>());
            fill(*apart.back());
            apart.back()->msMatrix = matrix.data();
            apart.back()->setBounds(center, radius, matrix.data());
        }
        together.boundCopies();
    }

    // How the objects are submitted: what each planner looks for.
    enum Kind { Still, Moving, Cars, People };
    void submit(Probe &renderer, bool copies, Kind kind, float moved = 0.0f, bool selected = false) {
        for (int i = 0; i < Objects; ++i) {
            renderer.setAnimated(kind != Still);
            // Every third car stands.
            renderer.setLampStatic(kind == Cars && i % 3 == 0, kind == Cars ? &owners[i] : nullptr);
            renderer.setLampMoving(kind == People);
            renderer.setMotionOwner(&owners[i]);
            Matrix object = objects[size_t(i)];
            object[12] += moved;
            std::copy(object.begin(), object.end(), renderer.transform());
            const quint32 selection = selected ? quint32(i + 1) : 0u;
            if (copies)
                renderer.submit(&together, selection);
            else
                for (const std::unique_ptr<RenderItem> &item : apart)
                    renderer.submit(item.get(), selection);
        }
        renderer.setMotionOwner(nullptr);
    }

    std::pair<int, int> whichOf(const Probe &renderer, const Probe::DrawCopy &draw) const {
        const float *object = renderer.instanceMatrix(draw.instance->matrix);
        int index = -1;
        // Their heights stay when they move along x.
        for (int i = 0; i < Objects; ++i)
            if (objects[size_t(i)][13] == object[13])
                index = i;
        if (draw.instance->packet == &together)
            return {index, int(draw.copy)};
        for (int k = 0; k < Copies; ++k)
            if (apart[size_t(k)].get() == draw.instance->packet)
                return {index, k};
        return {index, -1};
    }

    Draws drawsOf(const Probe &renderer, const std::vector<Probe::DrawCopy> &list) const {
        Draws draws;
        for (const Probe::DrawCopy &draw : list) {
            Matrix full;
            const float *matrix = renderer.copyMatrix(draw);
            if (draw.instance->packet->msMatrix != nullptr)
                Mat4::multiply(full.data(), const_cast<float *>(matrix), draw.instance->packet->msMatrix);
            else
                std::copy(matrix, matrix + 16, full.begin());
            draws[whichOf(renderer, draw)] = full;
        }
        return draws;
    }
};

bool same(const Draws &a, const Draws &b) {
    if (a.size() != b.size())
        return false;
    for (auto i = a.begin(), j = b.begin(); i != a.end(); ++i, ++j) {
        if (i->first != j->first)
            return false;
        for (int k = 0; k < 16; ++k)
            if (std::fabs(i->second[size_t(k)] - j->second[size_t(k)]) > 1e-4f)
                return false;
    }
    return true;
}

// A view-projection looking along yaw from a place, 60 degrees wide.
Matrix viewFrom(const float *eye, float yaw, float far) {
    const float f = 1.732f, near = 0.1f;
    Matrix projection = {f, 0, 0, 0, 0, f, 0, 0, 0, 0, (far + near) / (near - far), -1, 0, 0,
                         2 * far * near / (near - far), 0};
    const float c = std::cos(yaw), s = std::sin(yaw);
    Matrix view = {c, 0, s, 0, 0, 1, 0, 0, -s, 0, c, 0, 0, 0, 0, 1};
    for (int row = 0; row < 3; ++row)
        view[size_t(12 + row)] = -(view[size_t(row)] * eye[0] + view[size_t(4 + row)] * eye[1]
                                   + view[size_t(8 + row)] * eye[2]);
    Matrix out;
    Mat4::multiply(out.data(), projection.data(), view.data());
    return out;
}

// A light's view from above: a box of this half side around a place.
Matrix sunOver(const float *at, float half) {
    Matrix m = {1 / half, 0, 0, 0, 0, 0, -0.01f, 0, 0, 1 / half, 0, 0, 0, 0, 0, 1};
    m[12] = -at[0] / half;
    m[13] = -at[2] / half;
    return m;
}

void plans(TokenTest::Suite &test) {
    std::mt19937 random(58);
    Scene scene(random);
    Probe together, apart;
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f);
    const auto start = [&](Scene::Kind kind, float moved = 0.0f, bool selected = false) {
        for (Probe *renderer : {&together, &apart}) {
            renderer->resetFrame();
            renderer->beginMotionFrame();
            scene.submit(*renderer, renderer == &together, kind, moved, selected);
        }
    };
    const auto planned = [&](Probe &renderer) {
        renderer.planGroups(renderer.passes[Renderer::PASS_OPAQUE].grouped,
                            renderer.groupedOrder(Renderer::PASS_OPAQUE));
        return scene.drawsOf(renderer, renderer.plannedInstances);
    };

    start(Scene::Still);
    test.check(together.passes[Renderer::PASS_OPAQUE].grouped.size() == size_t(Objects)
                       && apart.passes[Renderer::PASS_OPAQUE].grouped.size() == size_t(Objects * Copies),
               "one queue entry an object, however many copies");

    // Views all round, with and without the limits of the environment map.
    bool views = true, limited = true, rows = true, spheres = true;
    size_t least = size_t(-1), most = 0, dropped = 0;
    for (int turn = 0; turn < 24; ++turn) {
        const float eye[3] = {unit(random) * 200.0f, 2.0f, unit(random) * 200.0f};
        const Matrix view = viewFrom(eye, float(turn) * 0.262f, 400.0f);
        for (Probe *renderer : {&together, &apart})
            renderer->placeView(eye, view.data());
        const Draws a = planned(together), b = planned(apart);
        views = views && same(a, b);
        least = std::min(least, a.size());
        most = std::max(most, a.size());
        // One instanced draw of them all, its rows the draws' matrices.
        if (a.size() >= 2) {
            rows = rows && together.groupPlans.size() == 1 && together.groupPlans[0].base == 0
                    && together.groupPlans[0].visible == int(a.size())
                    && together.instanceUpload.size() == a.size() * 16;
            for (size_t k = 0; rows && k < together.plannedInstances.size(); ++k)
                rows = std::memcmp(together.instanceUpload.data() + k * 16,
                                   together.copyMatrix(together.plannedInstances[k]), 64) == 0;
        }
        std::vector<float> seenTogether, seenApart;
        together.visibleBounds(Renderer::PASS_OPAQUE, view.data(), seenTogether);
        apart.visibleBounds(Renderer::PASS_OPAQUE, view.data(), seenApart);
        spheres = spheres && seenTogether == seenApart && seenTogether.size() == a.size() * 4;
        const Renderer::ViewLimits limits{150.0f, 0.01f, 0.0f};
        for (Probe *renderer : {&together, &apart})
            renderer->setViewLimits(&limits);
        const Draws c = planned(together), d = planned(apart);
        limited = limited && same(c, d);
        dropped += a.size() - c.size();
        for (Probe *renderer : {&together, &apart})
            renderer->setViewLimits(nullptr);
    }
    test.check(views && least < most && most > 0 && most < size_t(Objects * Copies),
               QString("each copy culled on its own in a view (%1 to %2 of %3 drawn)")
                       .arg(least).arg(most).arg(Objects * Copies));
    test.check(limited && dropped > 0, QString("the view's distance and size limits by copy (%1 dropped)").arg(dropped));
    test.check(rows, "the copies of every object in one instanced draw");
    test.check(spheres, "the visible bounds are the copies'");

    // Selected one by one: a draw a copy, its object's id.
    start(Scene::Still, 0.0f, true);
    for (Probe *renderer : {&together, &apart})
        renderer->placeView(scene.objects[0].data() + 12, nullptr);
    bool ids = same(planned(together), planned(apart)) && together.groupPlans.size() == 1
            && together.groupPlans[0].base < 0;
    for (const Probe::DrawCopy &draw : together.plannedInstances)
        ids = ids && int(draw.instance->selectionId) == scene.whichOf(together, draw).first + 1;
    test.check(ids && together.plannedInstances.size() == size_t(Objects * Copies), "objects picked keep their ids");

    // Shadow maps: the sun's by range and view, moving ones under a cover,
    // the enclosure's large objects, a lamp's reach, cars, people.
    bool sun = true, enclosure = true, covered = true, lamps = true, cars = true, own = true, train = true;
    bool people = true, some = false;
    size_t coveredOut = 0;
    for (const Scene::Kind kind : {Scene::Still, Scene::Moving, Scene::Cars, Scene::People}) {
        start(kind);
        for (int turn = 0; turn < 16; ++turn) {
            const Matrix &near = scene.objects[size_t(turn) % Objects];
            const float eye[3] = {near[12] + unit(random) * 20.0f, 3.0f, near[14] + unit(random) * 20.0f};
            const Matrix light = sunOver(eye, 25.0f);
            for (Probe *renderer : {&together, &apart})
                renderer->placeView(eye, nullptr);
            const auto casters = [&](auto plan) {
                plan(together);
                const Draws a = scene.drawsOf(together, together.shadowCasters);
                plan(apart);
                const Draws b = scene.drawsOf(apart, apart.shadowCasters);
                some = some || (!a.empty() && a.size() < size_t(Objects * Copies));
                return same(a, b);
            };
            for (const Renderer::ShadowCasters which :
                 {Renderer::CASTERS_ALL, Renderer::CASTERS_STATIC, Renderer::CASTERS_DYNAMIC})
                sun = sun && casters([&](Probe &r) {
                    r.planShadowCasters(18.0f, light.data(), false, 0.0f, which);
                });
            enclosure = enclosure && casters([&](Probe &r) {
                r.planShadowCasters(60.0f, light.data(), true, 0.6f);
            });
            Renderer::ShadowCover cover;
            cover.matrix = light.data();
            cover.margin = 0.5f;
            covered = covered && casters([&](Probe &r) {
                r.planShadowCasters(60.0f, light.data(), false, 0.0f, Renderer::CASTERS_ALL, Renderer::SET_ALL, &cover);
            });
            const size_t left = together.shadowCasters.size();
            together.planShadowCasters(60.0f, light.data());
            coveredOut += together.shadowCasters.size() - left;
            std::vector<const QueueRenderer::DrawInstance *> given[2];
            lamps = lamps && casters([&](Probe &r) {
                std::vector<const QueueRenderer::DrawInstance *> &moving = given[&r == &apart];
                r.gatherMovingCasters(moving);
                r.planLampCasters(eye, 12.0f, light.data(), &moving);
            });
            people = people && casters([&](Probe &r) { r.planGivenCasters(given[&r == &apart]); });
            if (kind == Scene::Cars) {
                const std::vector<const void *> owners = {&scene.owners[turn % Objects], &scene.owners[(turn + 4) % Objects]};
                cars = cars && casters([&](Probe &r) {
                    std::vector<const QueueRenderer::DrawInstance *> moving;
                    r.gatherCarCasters(moving);
                    r.planCarCasters(moving, owners, eye, 12.0f, light.data());
                });
                own = own && casters([&](Probe &r) { r.planOwnCasters(owners[0], eye, 12.0f, light.data()); });
                for (const bool ours : {true, false})
                    train = train && casters([&](Probe &r) {
                        r.planTrainCasters(owners, ours, 18.0f, light.data());
                    });
            }
        }
    }
    test.check(sun && some, "the sun's shadow casters by copy, still and moving");
    test.check(enclosure, "the enclosure's large objects by copy");
    test.check(covered && coveredOut > 0, QString("casters a nearer map covers left out by copy (%1)").arg(coveredOut));
    test.check(lamps, "a lamp's casters by copy");
    test.check(people, "casters given are all their copies");
    test.check(cars && own && train, "cars' casters by copy: the lamps' tiles, a car's own lamp, the cab's map");

    // The copies' lights.
    start(Scene::Still);
    std::vector<LightGrid::Light> lit[2];
    together.gatherLights(lit[0], 1.0f, 1.0f);
    apart.gatherLights(lit[1], 1.0f, 1.0f);
    bool lights = lit[0].size() == size_t(Objects * Copies) && lit[1].size() == lit[0].size();
    for (std::vector<LightGrid::Light> &list : lit)
        std::sort(list.begin(), list.end(), [](const LightGrid::Light &a, const LightGrid::Light &b) {
            return a.position[0] < b.position[0];
        });
    for (size_t i = 0; lights && i < lit[0].size(); ++i)
        for (int k = 0; k < 3; ++k)
            lights = lights && std::fabs(lit[0][i].position[k] - lit[1][i].position[k]) < 1e-3f
                    && std::fabs(lit[0][i].range - lit[1][i].range) < 1e-3f;
    test.check(lights, "a light at each copy");

    // Motion: none in the first frame, then each copy's own last matrix.
    for (Probe *renderer : {&together, &apart})
        renderer->placeView(scene.objects[0].data() + 12, nullptr);
    const auto motions = [&](Probe &renderer, Draws &now) {
        now = planned(renderer);
        Draws before;
        const std::vector<Matrix> &table = renderer.motionMatrices();
        for (const Probe::DrawCopy &draw : renderer.plannedInstances) {
            const quint32 motion = renderer.copyMotion(draw);
            if (motion > 0 && motion <= table.size())
                before[scene.whichOf(renderer, draw)] = table[motion - 1];
        }
        return before;
    };
    Draws first[2], second[2];
    start(Scene::Moving, 1000.0f);
    const bool still = same(motions(together, first[0]), first[0]) && same(motions(apart, first[1]), first[1]);
    start(Scene::Moving, 1002.5f);
    const Draws before = motions(together, second[0]), beforeApart = motions(apart, second[1]);
    test.check(still && before.size() == size_t(Objects * Copies) && same(before, first[0])
                       && same(before, beforeApart) && !same(before, second[0]),
               "each copy's motion from its own place a frame before");
    start(Scene::Still, 1002.5f);
    test.check(motions(together, first[0]).empty(), "still copies have no motion");

    for (Probe *renderer : {&together, &apart})
        renderer->resetFrame();
}

// The packets a shape submits, to a queue that draws copies or not.
struct Pushed {
    QVector<RenderItem *> packets;
    QVector<quint32> ids;
};

struct PacketRecorder : RenderQueue {
    bool copies = true;
    Pushed pushed;
    using RenderQueue::submit;
    bool drawsCopies() const override { return copies; }
    void submit(RenderItem *item, quint32 id = 0, SubmitOrder = SUBMIT_GROUPED) override {
        pushed.packets.push_back(item);
        pushed.ids.push_back(id);
    }
    void submit(const QVector<RenderItem *> &items, quint32 id = 0) override {
        for (RenderItem *item : items)
            submit(item, id);
    }
    void submitFrameItem(RenderItem *item) override { submit(item); }
};

// Two triangles 1 m high: mesh 0 opaque, 1 alpha-tested, 2 blended, 3
// transmissive, 4 of two primitives; three nodes of mesh 0 and a mirrored
// one, two of each other, one of them under a moved parent.
QByteArray document(bool animated) {
    const float triangle[9] = {0, 0, 0, 1, 0, 0, 0, 1, 0};
    const float times[2] = {0, 1}, moves[6] = {0, 0, 0, 0, 1, 0};
    QByteArray bytes(reinterpret_cast<const char *>(triangle), sizeof(triangle));
    bytes.append(reinterpret_cast<const char *>(times), sizeof(times));
    bytes.append(reinterpret_cast<const char *>(moves), sizeof(moves));
    QString json = R"({
 "asset": {"version": "2.0"},
 "extensionsUsed": ["KHR_materials_transmission"],
 "scene": 0, "scenes": [{"nodes": [0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10]}],
 "nodes": [
  {"mesh": 0},
  {"mesh": 0, "translation": [10, 0, 0], "scale": [2, 2, 2]},
  {"translation": [0, 5, 0], "children": [11]},
  {"mesh": 0, "translation": [0, 0, 7], "scale": [-1, 1, 1]},
  {"mesh": 1}, {"mesh": 1, "translation": [1, 0, 0]},
  {"mesh": 2}, {"mesh": 2, "translation": [1, 0, 0]},
  {"mesh": 3}, {"mesh": 3, "translation": [1, 0, 0]},
  {"mesh": 4},
  {"mesh": 0, "translation": [0, 0, 3]}
 ],
 "materials": [
  {}, {"alphaMode": "MASK"}, {"alphaMode": "BLEND"},
  {"extensions": {"KHR_materials_transmission": {"transmissionFactor": 0.9}}}
 ],
 "meshes": [
  {"primitives": [{"attributes": {"POSITION": 0}, "material": 0}]},
  {"primitives": [{"attributes": {"POSITION": 0}, "material": 1}]},
  {"primitives": [{"attributes": {"POSITION": 0}, "material": 2}]},
  {"primitives": [{"attributes": {"POSITION": 0}, "material": 3}]},
  {"primitives": [{"attributes": {"POSITION": 0}, "material": 0}, {"attributes": {"POSITION": 0}, "material": 1}]}
 ],
 "accessors": [
  {"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3", "min": [0, 0, 0], "max": [1, 1, 0]},
  {"bufferView": 1, "componentType": 5126, "count": 2, "type": "SCALAR", "min": [0], "max": [1]},
  {"bufferView": 2, "componentType": 5126, "count": 2, "type": "VEC3"}
 ],
 "bufferViews": [
  {"buffer": 0, "byteOffset": 0, "byteLength": 36}, {"buffer": 0, "byteOffset": 36, "byteLength": 8},
  {"buffer": 0, "byteOffset": 44, "byteLength": 24}
 ],ANIMATION
 "buffers": [{"uri": "data:application/octet-stream;base64,BYTES", "byteLength": 68}]
})";
    json.replace("ANIMATION", animated ? R"(
 "animations": [{"channels": [{"sampler": 0, "target": {"node": 1, "path": "translation"}}],
                 "samplers": [{"input": 1, "output": 2}]}],)" : "");
    json.replace("BYTES", QString::fromLatin1(bytes.toBase64()));
    return json.toUtf8();
}

void shapes(TokenTest::Suite &test) {
    QTemporaryDir dir;
    const auto load = [&](const QString &name, bool animated) {
        QFile file(dir.filePath(name));
        if (file.open(QIODevice::WriteOnly))
            file.write(document(animated));
        file.close();
        auto shape = std::make_unique<GltfShape>(file.fileName(), name, dir.path());
        shape->load();
        return shape;
    };
    const auto push = [](GltfShape &shape, unsigned int state, bool copies, quint32 id = 0) {
        PacketRecorder recorder;
        recorder.copies = copies;
        shape.pushRenderItem(recorder, id, state);
        return recorder.pushed;
    };
    const auto matrices = [](const Pushed &pushed) {
        std::vector<Matrix> all;
        for (const RenderItem *item : pushed.packets) {
            Matrix m = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
            const int count = item->copies.count();
            for (int k = 0; k < std::max(count, 1); ++k) {
                const float *from = count > 0 ? item->copies.matrices.constData() + k * 16 : item->msMatrix;
                if (from != nullptr)
                    std::copy(from, from + 16, m.begin());
                all.push_back(m);
            }
        }
        std::sort(all.begin(), all.end());
        return all;
    };
    auto shape = load("copies.gltf", false);
    const unsigned int state = shape->newState();
    const Pushed each = push(*shape, state, false);
    const Pushed once = push(*shape, state, true);
    bool plain = each.packets.size() == 12;
    for (const RenderItem *item : each.packets)
        plain = plain && item->copies.count() == 0 && item->msMatrix != nullptr;
    test.check(plain, "a queue without copies gets a packet a node and primitive");
    // Mesh 0: three nodes in one, the mirrored one apart; the alpha-tested
    // pair in one; two blended, two transmissive, mesh 4's two.
    QVector<int> counts;
    bool bounded = true, mirrored = false;
    for (const RenderItem *item : once.packets) {
        counts.push_back(item->copies.count());
        mirrored = mirrored || (item->material.mirrored && item->copies.count() == 0);
        bounded = bounded && (item->copies.count() == 0) == (item->msMatrix != nullptr);
        for (int k = 0; k < item->copies.count(); ++k) {
            const float *sphere = item->copies.spheres.constData() + k * 4;
            float squared = 0.0f;
            for (int i = 0; i < 3; ++i)
                squared += (sphere[i] - item->bounds.center[i]) * (sphere[i] - item->bounds.center[i]);
            bounded = bounded && std::sqrt(squared) + sphere[3] <= item->bounds.radius;
        }
    }
    std::sort(counts.begin(), counts.end());
    test.check(once.packets.size() == 9 && counts == QVector<int>({0, 0, 0, 0, 0, 0, 0, 2, 3}) && mirrored,
               "nodes of one primitive in one packet; mirrored, blended and transmissive ones apart");
    test.check(bounded, "the packet's bounds hold every copy's");
    test.check(matrices(once) == matrices(each), "the copies stand where the nodes do");

    quint32 id = 0;
    const bool made = SelectionIdCodec::tryShapePart(1, 0, id);
    const Pushed picked = push(*shape, state, true, id);
    QVector<quint32> ids = picked.ids;
    std::sort(ids.begin(), ids.end());
    test.check(made && picked.packets.size() == 12 && std::unique(ids.begin(), ids.end()) == ids.end(),
               "picking parts: a packet and an id each");

    shape->disablePart(1);
    int triples = 0, pairs = 0;
    for (const RenderItem *item : push(*shape, state, true).packets) {
        triples += item->copies.count() == 3;
        pairs += item->copies.count() == 2;
    }
    shape->enablePart(1);
    int again = 0;
    for (const RenderItem *item : push(*shape, state, true).packets)
        again += item->copies.count() == 3;
    test.check(triples == 0 && pairs == 2 && again == 1, "a part switched off leaves its copy out");

    auto moving = load("moving.gltf", true);
    const Pushed posed = push(*moving, moving->newState(), true);
    bool single = posed.packets.size() == 12;
    for (const RenderItem *item : posed.packets)
        single = single && item->copies.count() == 0;
    test.check(single, "a shape with animations keeps a packet a node");
}

}

int TsreTests::runShapeCopiesSuite(bool verbose) {
    TokenTest::Suite test{"[tests:shape-copies]", verbose};
    plans(test);
    shapes(test);
    return test.finish();
}
