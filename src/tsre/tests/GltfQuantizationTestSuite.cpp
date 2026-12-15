#include "GltfQuantizationTestSuite.h"
#include "TokenTestSupport.h"
#include <shapeViewer/ShapeHierarchyInfo.h>
#include <tsre/renderer/RenderItem.h>
#include <tsre/renderer/RenderQueue.h>
#include <tsre/shape/GltfShape.h>
#include <meshoptimizer/meshoptimizer.h>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryDir>
#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <vector>

namespace {

// Records the packets a shape submits.
struct PacketRecorder : RenderQueue {
    QVector<RenderItem *> packets;
    using RenderQueue::submit;
    void submit(RenderItem *item, quint32 = 0, SubmitOrder = SUBMIT_GROUPED) override {
        packets.push_back(item);
    }
    void submit(const QVector<RenderItem *> &items, quint32 = 0) override {
        for (RenderItem *item : items)
            packets.push_back(item);
    }
    void submitFrameItem(RenderItem *item) override {
        packets.push_back(item);
    }
};

// A mesh as authored, in metres.
struct Geometry {
    std::vector<float> positions, normals, uvs;
    std::vector<quint32> indices;
    float min[3] = {0.0f, 0.0f, 0.0f};
    float max[3] = {0.0f, 0.0f, 0.0f};
    void bound() {
        for (int c = 0; c < 3; ++c) {
            min[c] = std::numeric_limits<float>::max();
            max[c] = std::numeric_limits<float>::lowest();
        }
        for (size_t i = 0; i < positions.size(); ++i) {
            min[i % 3] = std::min(min[i % 3], positions[i]);
            max[i % 3] = std::max(max[i % 3], positions[i]);
        }
    }
    float extent() const {
        return std::max({max[0] - min[0], max[1] - min[1], max[2] - min[2]});
    }
};

// A door: a quad 2 m wide and 2.375 m high, 0.1 m deeper at one side, its
// normals tilted from its face's (generated normals would point along z).
Geometry door() {
    Geometry g;
    g.positions = {-0.5f, 0.0f, 0.2f, 1.5f, 0.0f, 0.3f, 1.5f, 2.375f, 0.3f, -0.5f, 2.375f, 0.2f};
    for (int i = 0; i < 4; ++i)
        g.normals.insert(g.normals.end(), {0.0f, 0.6f, 0.8f});
    g.uvs = {0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f};
    g.indices = {0, 1, 2, 0, 2, 3};
    g.bound();
    return g;
}

// A lamp's lens: 4 x 4 quads in a square 8 cm wide (32 triangles).
Geometry lens() {
    Geometry g;
    for (int y = 0; y <= 4; ++y)
        for (int x = 0; x <= 4; ++x) {
            g.positions.insert(g.positions.end(), {0.02f * x, 0.02f * y, 0.0f});
            g.normals.insert(g.normals.end(), {0.0f, 0.0f, 1.0f});
            g.uvs.insert(g.uvs.end(), {x / 4.0f, y / 4.0f});
        }
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x) {
            const quint32 a = quint32(y * 5 + x);
            g.indices.insert(g.indices.end(), {a, a + 1, a + 6, a, a + 6, a + 5});
        }
    g.bound();
    return g;
}

// Float32 positions; normalized UNSIGNED_SHORT under a decode leaf scaled
// by the extent (assets-gen); or 14-bit codes, not normalized, the leaf
// scaled by extent / 16383 (gltfpack's default).
enum class Positions { Float, Normalized16, Integer14 };

struct Variant {
    Geometry geometry = door();
    Positions positions = Positions::Float;
    bool byteNormals = false;
    int indexType = 5123;
    bool twoDoors = false;
    bool emissive = false;
    bool boundsInFile = true;
    // Texture coordinates FLOAT, or SHORT / UNSIGNED_SHORT not normalized:
    // the authored values times uvScale.
    int uvType = 5126;
    float uvScale = 1.0f;
    QStringList used, required;
    // Meshopt-compressed views (EXT_meshopt_compression, or KHR with the
    // vertex codec's version 1) decoded into a fallback buffer; indices as
    // INDICES or TRIANGLES; BYTE normals through the octahedral filter; a
    // fallback buffer naming a file that is not there; the first stream
    // declared shorter by `truncate` bytes.
    bool meshopt = false;
    bool khr = false;
    QString indexMode = "INDICES";
    bool octahedralNormals = false;
    bool fallbackUri = false;
    int truncate = 0;
};

float decodeScale(const Variant &v) {
    const float extent = v.geometry.extent();
    return v.positions == Positions::Normalized16 ? extent
            : v.positions == Positions::Integer14 ? extent / 16383.0f : 1.0f;
}

template <typename T>
void append(QByteArray &out, T value) {
    out.append(reinterpret_cast<const char *>(&value), sizeof(value));
}

// The variant as a GLB: a root "train" holding DOOR_A (and DOOR_B), 10 m
// either side; quantized meshes on leaves "__qpos_<door>" under them.
QByteArray glbFile(const Variant &v) {
    const Geometry &g = v.geometry;
    const int count = int(g.positions.size() / 3);
    // The views as written, before they are laid out (plain or meshopt).
    struct RawView {
        QByteArray data;
        int byteStride;
        int elementSize;
        int target;
        QString filter;
    };
    std::vector<RawView> raw;
    QJsonArray accessors;
    auto addView = [&](const QByteArray &data, int stride, int target, int elementSize, const QString &filter = "NONE") {
        raw.push_back({data, stride, elementSize, target, filter});
        return int(raw.size()) - 1;
    };
    auto addAccessor = [&](int view, int componentType, bool normalized, int elements, const char *type,
                           const QJsonArray &min = {}, const QJsonArray &max = {}) {
        QJsonObject a{{"bufferView", view}, {"componentType", componentType}, {"count", elements}, {"type", type}};
        if (normalized)
            a["normalized"] = true;
        if (!min.isEmpty()) {
            a["min"] = min;
            a["max"] = max;
        }
        accessors.append(a);
        return int(accessors.size()) - 1;
    };

    QByteArray positions;
    QJsonArray low, high;
    int positionAccessor = -1;
    if (v.positions == Positions::Float) {
        for (float f : g.positions)
            append(positions, f);
        for (int c = 0; c < 3; ++c) {
            low.append(g.min[c]);
            high.append(g.max[c]);
        }
        positionAccessor = addAccessor(addView(positions, 0, 34962, 12), 5126, false, count, "VEC3",
                                       v.boundsInFile ? low : QJsonArray(), high);
    } else {
        const float range = v.positions == Positions::Normalized16 ? 65535.0f : 16383.0f;
        int codeLow[3] = {65535, 65535, 65535}, codeHigh[3] = {0, 0, 0};
        for (int i = 0; i < count; ++i) {
            for (int c = 0; c < 3; ++c) {
                const int q = int(std::lround((g.positions[size_t(i) * 3 + c] - g.min[c]) / g.extent() * range));
                append(positions, quint16(q));
                codeLow[c] = std::min(codeLow[c], q);
                codeHigh[c] = std::max(codeHigh[c], q);
            }
            append(positions, quint16(0));
        }
        for (int c = 0; c < 3; ++c) {
            low.append(codeLow[c]);
            high.append(codeHigh[c]);
        }
        positionAccessor = addAccessor(addView(positions, 8, 34962, 8), 5123, v.positions == Positions::Normalized16,
                                       count, "VEC3", v.boundsInFile ? low : QJsonArray(), high);
    }

    QByteArray normals;
    int normalAccessor = -1;
    if (v.octahedralNormals) {
        std::vector<float> unit;
        for (int i = 0; i < count; ++i)
            unit.insert(unit.end(), {g.normals[size_t(i) * 3], g.normals[size_t(i) * 3 + 1], g.normals[size_t(i) * 3 + 2], 0.0f});
        normals.resize(count * 4);
        meshopt_encodeFilterOct(normals.data(), size_t(count), 4, 8, unit.data());
        normalAccessor = addAccessor(addView(normals, 4, 34962, 4, "OCTAHEDRAL"), 5120, true, count, "VEC3");
    } else if (v.byteNormals) {
        for (int i = 0; i < count; ++i) {
            for (int c = 0; c < 3; ++c)
                append(normals, qint8(std::lround(g.normals[size_t(i) * 3 + c] * 127.0f)));
            append(normals, qint8(0));
        }
        normalAccessor = addAccessor(addView(normals, 4, 34962, 4), 5120, true, count, "VEC3");
    } else {
        for (float f : g.normals)
            append(normals, f);
        normalAccessor = addAccessor(addView(normals, 0, 34962, 12), 5126, false, count, "VEC3");
    }

    QByteArray uvs;
    for (float f : g.uvs) {
        if (v.uvType == 5122)
            append(uvs, qint16(std::lround(f * v.uvScale)));
        else if (v.uvType == 5123)
            append(uvs, quint16(std::lround(f * v.uvScale)));
        else
            append(uvs, f);
    }
    const int uvAccessor = addAccessor(addView(uvs, 0, 34962, v.uvType == 5126 ? 8 : 4), v.uvType, false, count, "VEC2");

    QByteArray indices;
    for (quint32 i : g.indices) {
        if (v.indexType == 5121)
            append(indices, quint8(i));
        else if (v.indexType == 5125)
            append(indices, quint32(i));
        else
            append(indices, quint16(i));
    }
    const int indexSize = v.indexType == 5121 ? 1 : v.indexType == 5125 ? 4 : 2;
    const int indexAccessor = addAccessor(addView(indices, 0, 34963, indexSize), v.indexType, false,
                                          int(g.indices.size()), "SCALAR");

    QJsonObject primitive{{"attributes", QJsonObject{{"POSITION", positionAccessor}, {"NORMAL", normalAccessor},
                                                     {"TEXCOORD_0", uvAccessor}}},
                          {"indices", indexAccessor}};
    if (v.emissive)
        primitive["material"] = 0;
    const QJsonArray meshes{QJsonObject{{"primitives", QJsonArray{primitive}}}};

    const bool leaves = v.positions != Positions::Float;
    const int doors = v.twoDoors ? 2 : 1;
    QJsonArray nodes, rootChildren;
    for (int d = 0; d < doors; ++d)
        rootChildren.append(1 + d);
    nodes.append(QJsonObject{{"name", "train"}, {"children", rootChildren}});
    for (int d = 0; d < doors; ++d) {
        QJsonObject node{{"name", d == 0 ? "DOOR_A" : "DOOR_B"},
                         {"translation", QJsonArray{d == 0 ? 10.0 : -10.0, 0.0, 0.0}}};
        if (leaves)
            node["children"] = QJsonArray{1 + doors + d};
        else
            node["mesh"] = 0;
        nodes.append(node);
    }
    const double s = decodeScale(v);
    for (int d = 0; leaves && d < doors; ++d)
        nodes.append(QJsonObject{{"name", QString("__qpos_%1").arg(1 + d)}, {"mesh", 0},
                                 {"translation", QJsonArray{g.min[0], g.min[1], g.min[2]}},
                                 {"scale", QJsonArray{s, s, s}}});

    // The views laid out: in the binary chunk, or (meshopt) decoded into
    // buffer 1 from streams in the binary chunk.
    QByteArray bin;
    QJsonArray views;
    qint64 fallbackSize = 0;
    const QString meshoptName = v.khr ? "KHR_meshopt_compression" : "EXT_meshopt_compression";
    meshopt_encodeVertexVersion(v.khr ? 1 : 0);
    for (const RawView &r : raw) {
        while (bin.size() % 4)
            bin.append('\0');
        if (!v.meshopt) {
            QJsonObject view{{"buffer", 0}, {"byteOffset", int(bin.size())}, {"byteLength", int(r.data.size())},
                             {"target", r.target}};
            if (r.byteStride > 0)
                view["byteStride"] = r.byteStride;
            bin.append(r.data);
            views.append(view);
            continue;
        }
        const size_t elements = size_t(r.data.size() / r.elementSize);
        const bool index = r.target == 34963;
        QByteArray stream;
        if (index) {
            const std::vector<unsigned int> values(g.indices.begin(), g.indices.end());
            const bool triangles = v.indexMode == "TRIANGLES";
            stream.resize(qsizetype(triangles ? meshopt_encodeIndexBufferBound(values.size(), size_t(count))
                                              : meshopt_encodeIndexSequenceBound(values.size(), size_t(count))));
            auto *out = reinterpret_cast<unsigned char *>(stream.data());
            stream.resize(qsizetype(triangles ? meshopt_encodeIndexBuffer(out, size_t(stream.size()), values.data(), values.size())
                                              : meshopt_encodeIndexSequence(out, size_t(stream.size()), values.data(), values.size())));
        } else {
            stream.resize(qsizetype(meshopt_encodeVertexBufferBound(elements, size_t(r.elementSize))));
            stream.resize(qsizetype(meshopt_encodeVertexBuffer(reinterpret_cast<unsigned char *>(stream.data()),
                                                               size_t(stream.size()), r.data.constData(), elements,
                                                               size_t(r.elementSize))));
        }
        while (fallbackSize % 4)
            ++fallbackSize;
        QJsonObject compressed{{"buffer", 0}, {"byteOffset", int(bin.size())},
                               {"byteLength", int(stream.size()) - (views.isEmpty() ? v.truncate : 0)},
                               {"byteStride", r.elementSize}, {"count", int(elements)},
                               {"mode", index ? v.indexMode : QString("ATTRIBUTES")}};
        if (r.filter != "NONE")
            compressed["filter"] = r.filter;
        QJsonObject view{{"buffer", 1}, {"byteOffset", int(fallbackSize)}, {"byteLength", int(r.data.size())},
                         {"target", r.target}, {"extensions", QJsonObject{{meshoptName, compressed}}}};
        if (!index)
            view["byteStride"] = r.elementSize;
        bin.append(stream);
        fallbackSize += r.data.size();
        views.append(view);
    }
    while (bin.size() % 4)
        bin.append('\0');
    QJsonArray buffers{QJsonObject{{"byteLength", int(bin.size())}}};
    QStringList used = v.used, required = v.required;
    if (v.meshopt) {
        QJsonObject fallback{{"byteLength", int(fallbackSize)},
                             {"extensions", QJsonObject{{meshoptName, QJsonObject{{"fallback", true}}}}}};
        if (v.fallbackUri)
            fallback["uri"] = "missing-fallback.bin";
        buffers.append(fallback);
        used.append(meshoptName);
        required.append(meshoptName);
    }
    QJsonObject root{{"asset", QJsonObject{{"version", "2.0"}}},
                     {"scene", 0},
                     {"scenes", QJsonArray{QJsonObject{{"nodes", QJsonArray{0}}}}},
                     {"nodes", nodes},
                     {"meshes", meshes},
                     {"accessors", accessors},
                     {"bufferViews", views},
                     {"buffers", buffers}};
    if (v.emissive)
        root["materials"] = QJsonArray{QJsonObject{{"emissiveFactor", QJsonArray{1.0, 0.8, 0.6}}}};
    if (!used.isEmpty())
        root["extensionsUsed"] = QJsonArray::fromStringList(used);
    if (!required.isEmpty())
        root["extensionsRequired"] = QJsonArray::fromStringList(required);

    QByteArray json = QJsonDocument(root).toJson(QJsonDocument::Compact);
    while (json.size() % 4)
        json.append(' ');
    auto word = [](QByteArray &out, quint32 value) {
        for (int i = 0; i < 4; ++i)
            out.append(char((value >> (8 * i)) & 0xff));
    };
    QByteArray out("glTF");
    word(out, 2);
    word(out, quint32(12 + 8 + json.size() + 8 + bin.size()));
    word(out, quint32(json.size()));
    out.append("JSON");
    out.append(json);
    word(out, quint32(bin.size()));
    out.append("BIN", 4);
    out.append(bin);
    return out;
}

struct Loaded {
    std::unique_ptr<GltfShape> shape;
    unsigned int state = 0;
    QString path;
    std::vector<float> triangles;
    std::vector<GltfShape::CpuPrimitive> primitives;
    QVector<RenderItem *> packets;
};

// Writes the variant, loads it as drawn, as triangles and as primitives,
// and records its packets.
Loaded load(const QTemporaryDir &dir, const QString &name, const Variant &variant) {
    Loaded loaded;
    loaded.path = dir.filePath(name);
    QFile file(loaded.path);
    if (file.open(QIODevice::WriteOnly))
        file.write(glbFile(variant));
    file.close();
    loaded.shape = std::make_unique<GltfShape>(loaded.path, name, dir.path());
    loaded.shape->load();
    loaded.state = loaded.shape->newState();
    if (!loaded.shape->isLoaded())
        return loaded;
    GltfShape::readTriangles(loaded.path, dir.path(), loaded.triangles);
    GltfShape::readPrimitives(loaded.path, dir.path(), loaded.primitives);
    PacketRecorder recorder;
    loaded.shape->pushRenderItem(recorder, 0, loaded.state);
    for (RenderItem *item : recorder.packets)
        if (item->mesh.handle.valid())
            loaded.packets.push_back(item);
    return loaded;
}

float maxDifference(const std::vector<float> &a, const std::vector<float> &b) {
    if (a.size() != b.size() || a.empty())
        return std::numeric_limits<float>::infinity();
    float d = 0.0f;
    for (size_t i = 0; i < a.size(); ++i)
        d = std::max(d, std::abs(a[i] - b[i]));
    return d;
}

float boundsDifference(const RenderItem::Bounds &a, const RenderItem::Bounds &b) {
    if (!a.valid() || !b.valid())
        return std::numeric_limits<float>::infinity();
    float d = std::abs(a.radius - b.radius);
    for (int c = 0; c < 3; ++c)
        d = std::max(d, std::abs(a.center[c] - b.center[c]));
    return d;
}

// The largest difference of a vertex attribute (components from offset)
// between two primitives' vertices.
float attributeDifference(const GltfShape::CpuPrimitive &a, const GltfShape::CpuPrimitive &b, int offset,
                          int components) {
    if (!a.vertices || !b.vertices || a.vertices->size() != b.vertices->size() || a.vertices->empty())
        return std::numeric_limits<float>::infinity();
    const std::vector<float> &va = *a.vertices, &vb = *b.vertices;
    float d = 0.0f;
    for (size_t v = 0; v + RenderItem::PBR <= va.size(); v += RenderItem::PBR)
        for (int c = 0; c < components; ++c)
            d = std::max(d, std::abs(va[v + offset + c] - vb[v + offset + c]));
    return d;
}

void transformPoint(const float *m, const float *p, float *out) {
    for (int r = 0; r < 3; ++r)
        out[r] = m[r] * p[0] + m[4 + r] * p[1] + m[8 + r] * p[2] + m[12 + r];
}

void transformDirection(const float *m, const float *d, float *out) {
    for (int r = 0; r < 3; ++r)
        out[r] = m[r] * d[0] + m[4 + r] * d[1] + m[8 + r] * d[2];
}

double triangleArea(const float *a, const float *b, const float *c) {
    const double u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
    const double v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    const double n[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0]};
    return 0.5 * std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
}

// Total area of triangles, nine floats each.
double area(const std::vector<float> &triangles) {
    double sum = 0.0;
    for (size_t i = 0; i + 9 <= triangles.size(); i += 9)
        sum += triangleArea(&triangles[i], &triangles[i + 3], &triangles[i + 6]);
    return sum;
}

// Degrees between two directions (normalized here).
double angle(const float *a, const float *b) {
    const double la = std::sqrt(double(a[0]) * a[0] + double(a[1]) * a[1] + double(a[2]) * a[2]);
    const double lb = std::sqrt(double(b[0]) * b[0] + double(b[1]) * b[1] + double(b[2]) * b[2]);
    if (la <= 0.0 || lb <= 0.0)
        return la == lb ? 0.0 : 180.0;
    const double c = (double(a[0]) * b[0] + double(a[1]) * b[1] + double(a[2]) * b[2]) / (la * lb);
    return std::acos(std::clamp(c, -1.0, 1.0)) * 180.0 / 3.14159265358979323846;
}

float columnScale(const float *m) {
    return m == nullptr ? 1.0f : std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
}

// Triangles of two lists (cornerFloats floats a corner, three corners a
// triangle) that differ beyond tolerance, each allowed to start at another
// of its corners (meshopt's TRIANGLES mode may rotate them); -1 when the
// lists differ in length.
qint64 rotatedDifferences(const std::vector<float> &a, const std::vector<float> &b, int cornerFloats, float tolerance) {
    if (a.size() != b.size())
        return -1;
    const size_t triangle = size_t(3 * cornerFloats);
    qint64 differing = 0;
    for (size_t t = 0; t + triangle <= a.size(); t += triangle) {
        bool match = false;
        for (int r = 0; r < 3 && !match; ++r) {
            bool same = true;
            for (int k = 0; k < 3 && same; ++k)
                for (int c = 0; c < cornerFloats && same; ++c)
                    same = std::abs(a[t + size_t(k * cornerFloats + c)] - b[t + size_t(((k + r) % 3) * cornerFloats + c)])
                            <= tolerance;
            match = same;
        }
        if (!match)
            ++differing;
    }
    return differing;
}

// Placements of two readPrimitives lists that differ (other node, mesh,
// matrix or vertices beyond tolerance, triangles perhaps rotated); -1 when
// the lists differ in length.
qint64 primitiveDifferences(const std::vector<GltfShape::CpuPrimitive> &a, const std::vector<GltfShape::CpuPrimitive> &b,
                            float tolerance) {
    if (a.size() != b.size())
        return -1;
    qint64 differing = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        const GltfShape::CpuPrimitive &x = a[i], &y = b[i];
        const bool same = x.node == y.node && x.owner == y.owner && x.mesh == y.mesh && x.primitive == y.primitive
                && std::equal(x.matrix, x.matrix + 16, y.matrix) && x.vertices && y.vertices
                && rotatedDifferences(*x.vertices, *y.vertices, RenderItem::PBR, tolerance) == 0;
        if (!same)
            ++differing;
    }
    return differing;
}

// A shape loaded as drawn, timed.
struct Drawn {
    std::unique_ptr<GltfShape> shape;
    unsigned int state = 0;
    double ms = 0.0;
    QVector<RenderItem *> packets;
};

Drawn drawnShape(const QString &path) {
    Drawn d;
    QElapsedTimer timer;
    timer.start();
    d.shape = std::make_unique<GltfShape>(path, QFileInfo(path).fileName(), QFileInfo(path).path());
    d.shape->load();
    d.ms = timer.nsecsElapsed() / 1e6;
    if (!d.shape->isLoaded())
        return d;
    d.state = d.shape->newState();
    PacketRecorder recorder;
    d.shape->pushRenderItem(recorder, 0, d.state);
    for (RenderItem *item : recorder.packets)
        if (item->mesh.handle.valid())
            d.packets.push_back(item);
    return d;
}

// Packets of the quantized shape paired with the control's by their
// culling spheres (within tolerance metres); -1 where none.
QVector<int> pairPackets(const QVector<RenderItem *> &control, const QVector<RenderItem *> &quantized,
                         float tolerance) {
    auto cell = [](const float *c, int dx, int dy, int dz) {
        const qint64 x = qint64(std::floor(c[0] * 1000.0f)) + dx, y = qint64(std::floor(c[1] * 1000.0f)) + dy,
                     z = qint64(std::floor(c[2] * 1000.0f)) + dz;
        return (x & 0x1fffff) << 42 | (y & 0x1fffff) << 21 | (z & 0x1fffff);
    };
    QHash<qint64, QVector<int>> grid;
    for (int i = 0; i < control.size(); ++i)
        grid[cell(control[i]->bounds.center, 0, 0, 0)].push_back(i);
    QVector<bool> used(control.size(), false);
    QVector<int> pairs(quantized.size(), -1);
    for (int q = 0; q < quantized.size(); ++q) {
        const RenderItem::Bounds &b = quantized[q]->bounds;
        for (int dx = -1; dx <= 1 && pairs[q] < 0; ++dx)
            for (int dy = -1; dy <= 1 && pairs[q] < 0; ++dy)
                for (int dz = -1; dz <= 1 && pairs[q] < 0; ++dz) {
                    const auto found = grid.constFind(cell(b.center, dx, dy, dz));
                    if (found == grid.constEnd())
                        continue;
                    for (int c : found.value())
                        if (!used[c] && boundsDifference(control[c]->bounds, b) <= tolerance) {
                            used[c] = true;
                            pairs[q] = c;
                            break;
                        }
                }
    }
    return pairs;
}

// A coach from assets-gen's packing folder: reuse/<name>.glb (Float32)
// against quantized-png/<name>.glb (report 71's checks in TSRE).
void compareCoach(TokenTest::Suite &test, const QString &name, const QString &controlPath,
                  const QString &quantizedPath) {
    const QString label = QString("coach %1: ").arg(name);
    const Drawn c = drawnShape(controlPath);
    const Drawn q = drawnShape(quantizedPath);
    test.check(c.shape->isLoaded() && q.shape->isLoaded(), label + "both files load");
    if (!c.shape->isLoaded() || !q.shape->isLoaded())
        return;
    float bounds = 0.0f;
    for (int i = 0; i < 6; ++i)
        bounds = std::max(bounds, std::abs(c.shape->getBound()[i] - q.shape->getBound()[i]));
    test.check(bounds <= 1e-4f, label + QString("the shape's bounds as Float32's (%1 mm)").arg(bounds * 1000.0f));

    // Packets: one per placement, each where Float32 places it, the GPU
    // meshes shared as many times.
    const QVector<int> pairs = pairPackets(c.packets, q.packets, 1e-4f);
    const int unpaired = int(std::count(pairs.begin(), pairs.end(), -1));
    QSet<quint64> cMeshes, qMeshes;
    for (const RenderItem *item : c.packets)
        cMeshes.insert(quint64(item->mesh.handle.index) << 32 | item->mesh.handle.generation);
    for (const RenderItem *item : q.packets)
        qMeshes.insert(quint64(item->mesh.handle.index) << 32 | item->mesh.handle.generation);
    test.check(c.packets.size() == q.packets.size() && unpaired == 0,
               label + QString("%1 packets, each paired with Float32's within 0.1 mm (%2 unpaired)")
                               .arg(q.packets.size()).arg(unpaired));
    test.check(cMeshes.size() == qMeshes.size(),
               label + QString("GPU meshes shared as in Float32 (%1 against %2)").arg(qMeshes.size()).arg(cMeshes.size()));

    // Emitters: as many per packet, at the same places, as strong once the
    // node's scale is applied (within 2 %: an emitter carries its surface's
    // area, which rounding to 0.03 mm changes by up to 1 % on a lamp's lens
    // a few millimetres wide).
    int lights = 0, lightMismatches = 0;
    for (int i = 0; i < q.packets.size(); ++i) {
        if (pairs[i] < 0)
            continue;
        const RenderItem *qi = q.packets[i], *ci = c.packets[pairs[i]];
        lights += qi->lights.size();
        if (qi->lights.size() != ci->lights.size()) {
            ++lightMismatches;
            continue;
        }
        const float qs = columnScale(qi->msMatrix), cs = columnScale(ci->msMatrix);
        for (int l = 0; l < qi->lights.size(); ++l) {
            const RenderItem::Light &a = ci->lights[l], &b = qi->lights[l];
            float pa[3], pb[3];
            transformPoint(ci->msMatrix, a.position, pa);
            transformPoint(qi->msMatrix, b.position, pb);
            float d = 0.0f;
            for (int k = 0; k < 3; ++k)
                d = std::max(d, std::abs(pa[k] - pb[k]));
            const float ia = a.intensity * cs * cs, ib = b.intensity * qs * qs;
            if (d > 2e-4f || std::abs(ia - ib) > 0.02f * ia) {
                ++lightMismatches;
                break;
            }
        }
    }
    test.check(lightMismatches == 0, label + QString("%1 emitters as Float32's (%2 packets differ)").arg(lights).arg(lightMismatches));

    // The hierarchy: the same nodes, their parts where Float32 has them.
    ShapeHierarchyInfo hc, hq;
    c.shape->fillShapeHierarchyInfo(&hc, c.state);
    q.shape->fillShapeHierarchyInfo(&hq, q.state);
    auto parts = [](const ShapeHierarchyInfo &h) {
        std::vector<std::pair<int, int>> list;
        for (const ShapeHierarchyInfo::ShapePart &part : h.parts)
            list.emplace_back(part.matrixId, part.polyCount);
        std::sort(list.begin(), list.end());
        return list;
    };
    test.check(hq.matrices == hc.matrices && hq.hierarchy == hc.hierarchy && parts(hq) == parts(hc),
               label + QString("the hierarchy as Float32's (%1 nodes, %2 parts)").arg(hq.matrices.size()).arg(hq.parts.size()));

    // What decoding made of each placement: positions in the shape's space,
    // normals and texture coordinates, triangle by triangle. Triangles
    // whose corners moved (the fitting repair's diagonals) must cover the
    // same area, within what rounding of their corners can change:
    // perimeter / 2 times the corners' displacement.
    std::vector<GltfShape::CpuPrimitive> cp, qp;
    QElapsedTimer timer;
    timer.start();
    GltfShape::readPrimitives(controlPath, QFileInfo(controlPath).path(), cp);
    GltfShape::readPrimitives(quantizedPath, QFileInfo(quantizedPath).path(), qp);
    QHash<QString, int> byKey;
    auto key = [](const GltfShape::CpuPrimitive &p) { return QString("%1/%2/%3").arg(p.owner).arg(p.mesh).arg(p.primitive); };
    for (int i = 0; i < int(cp.size()); ++i)
        byKey.insert(key(cp[size_t(i)]), i);
    int missing = 0, sizes = 0;
    qint64 triangles = 0, differing = 0, tangentsOff = 0;
    double maxPosition = 0.0, maxNormal = 0.0, maxUv = 0.0;
    double movedArea[2] = {0.0, 0.0}, movedBound = 0.0;
    for (const GltfShape::CpuPrimitive &b : qp) {
        const int found = byKey.value(key(b), -1);
        if (found < 0) {
            ++missing;
            continue;
        }
        const GltfShape::CpuPrimitive &a = cp[size_t(found)];
        const std::vector<float> &va = *a.vertices, &vb = *b.vertices;
        if (va.size() != vb.size()) {
            ++sizes;
            continue;
        }
        const size_t stride = RenderItem::PBR;
        for (size_t t = 0; t + 3 * stride <= va.size(); t += 3 * stride) {
            ++triangles;
            float pa[3][3], pb[3][3];
            double d = 0.0;
            for (int k = 0; k < 3; ++k) {
                transformPoint(a.matrix, &va[t + k * stride], pa[k]);
                transformPoint(b.matrix, &vb[t + k * stride], pb[k]);
                for (int r = 0; r < 3; ++r)
                    d = std::max(d, double(std::abs(pa[k][r] - pb[k][r])));
            }
            if (d > 5e-5) {
                ++differing;
                movedArea[0] += triangleArea(pa[0], pa[1], pa[2]);
                movedArea[1] += triangleArea(pb[0], pb[1], pb[2]);
                double perimeter = 0.0;
                for (int k = 0; k < 3; ++k) {
                    const float *x = pa[k], *y = pa[(k + 1) % 3];
                    perimeter += std::sqrt(double(x[0] - y[0]) * (x[0] - y[0]) + double(x[1] - y[1]) * (x[1] - y[1])
                                           + double(x[2] - y[2]) * (x[2] - y[2]));
                }
                movedBound += 0.5 * perimeter * std::sqrt(3.0) * 5e-5;
                continue;
            }
            maxPosition = std::max(maxPosition, d);
            for (int k = 0; k < 3; ++k) {
                const float *xa = &va[t + k * stride], *xb = &vb[t + k * stride];
                float na[3], nb[3], ta[3], tb[3];
                transformDirection(a.matrix, xa + 3, na);
                transformDirection(b.matrix, xb + 3, nb);
                maxNormal = std::max(maxNormal, angle(na, nb));
                maxUv = std::max({maxUv, double(std::abs(xa[6] - xb[6])), double(std::abs(xa[7] - xb[7]))});
                transformDirection(a.matrix, xa + 9, ta);
                transformDirection(b.matrix, xb + 9, tb);
                if (angle(ta, tb) > 1.0 || xa[12] != xb[12])
                    ++tangentsOff;
            }
        }
    }
    const double readMs = timer.nsecsElapsed() / 1e6;
    test.check(cp.size() == qp.size() && missing == 0 && sizes == 0,
               label + QString("%1 placements paired by node, mesh and primitive (%2 unpaired, %3 of other sizes)")
                               .arg(qp.size()).arg(missing).arg(sizes));
    test.check(triangles > 0 && differing <= triangles / 1000,
               label + QString("%1 triangles where Float32 has them; %2 differ (repaired diagonals)").arg(triangles).arg(differing));
    test.check(maxPosition <= 5e-5, label + QString("positions within %1 mm").arg(maxPosition * 1000.0));
    test.check(maxNormal <= 0.5, label + QString("normals within %1 degrees").arg(maxNormal));
    test.check(maxUv <= 1e-6, label + QString("texture coordinates within %1").arg(maxUv));
    const double movedDifference = std::abs(movedArea[0] - movedArea[1]);
    test.check(movedDifference <= movedBound + 1e-12,
               label + QString("the moved triangles cover %1 m2 against %2 (rounding allows %3)")
                               .arg(movedArea[1], 0, 'g', 6).arg(movedArea[0], 0, 'g', 6).arg(movedBound, 0, 'g', 3));
    qInfo().noquote() << "[tests:gltf-quantization]" << label
                      << QString("load %1 ms Float32, %2 ms quantized; %3 packets, %4 GPU meshes, %5 emitters; "
                                 "generated tangents beyond 1 degree at %6 corners; primitives read in %7 ms")
                                 .arg(c.ms, 0, 'f', 0).arg(q.ms, 0, 'f', 0).arg(q.packets.size()).arg(qMeshes.size())
                                 .arg(lights).arg(tangentsOff).arg(readMs, 0, 'f', 0);
}

// A file against another holding the same decoded data (a coach's
// meshopt-png against its quantized-png): packets, emitters and every
// placement's vertices exactly; the loads' times and what they staged.
void compareExact(TokenTest::Suite &test, const QString &label, const QString &controlPath, const QString &path) {
    const Drawn c = drawnShape(controlPath);
    const Drawn d = drawnShape(path);
    test.check(c.shape->isLoaded() && d.shape->isLoaded(), label + "both files load");
    if (!c.shape->isLoaded() || !d.shape->isLoaded())
        return;
    const QVector<int> pairs = pairPackets(c.packets, d.packets, 0.0f);
    int lightsC = 0, lightsD = 0;
    for (const RenderItem *item : c.packets)
        lightsC += item->lights.size();
    for (const RenderItem *item : d.packets)
        lightsD += item->lights.size();
    test.check(c.packets.size() == d.packets.size() && !pairs.contains(-1) && lightsC == lightsD,
               label + QString("%1 packets and %2 emitters, exactly the control's").arg(d.packets.size()).arg(lightsD));
    std::vector<GltfShape::CpuPrimitive> cp, dp;
    GltfShape::readPrimitives(controlPath, QFileInfo(controlPath).path(), cp);
    GltfShape::readPrimitives(path, QFileInfo(path).path(), dp);
    test.check(!dp.empty() && primitiveDifferences(cp, dp, 0.0f) == 0,
               label + QString("%1 placements' vertices exactly the control's").arg(dp.size()));
    const GltfShape::LoadStats &sc = c.shape->lastLoadStats(), &sd = d.shape->lastLoadStats();
    qInfo().noquote() << "[tests:gltf-quantization]" << label
                      << QString("load %1 ms control, %2 ms; %3 views decoded from %4 to %5 bytes in %6 ms; staged %7 "
                                 "against %8 bytes")
                                 .arg(c.ms, 0, 'f', 0).arg(d.ms, 0, 'f', 0).arg(sd.compressedViews).arg(sd.compressedBytes)
                                 .arg(sd.decodedBytes).arg(sd.decodeMs, 0, 'f', 2).arg(sd.stagingBytes).arg(sc.stagingBytes);
}

// A Khronos sample's variant (gltfpack: quantized, perhaps meshopt-
// compressed with filters) against its plain file: bounds, triangles and
// their area, or (skinned) the corners drawn (gltfpack merges primitives).
void compareSample(TokenTest::Suite &test, const QString &label, const QString &control, const QString &variant) {
    if (!QFileInfo::exists(control) || !QFileInfo::exists(variant)) {
        test.check(false, label + "both files present");
        return;
    }
    const Drawn c = drawnShape(control);
    const Drawn q = drawnShape(variant);
    test.check(c.shape->isLoaded() && q.shape->isLoaded(), label + "both load");
    if (!c.shape->isLoaded() || !q.shape->isLoaded())
        return;
    const float *bc = c.shape->getBound(), *bq = q.shape->getBound();
    float extent = 0.0f, bounds = 0.0f;
    for (int i = 0; i < 6; i += 2)
        extent = std::max(extent, bc[i] - bc[i + 1]);
    for (int i = 0; i < 6; ++i)
        bounds = std::max(bounds, std::abs(bc[i] - bq[i]));
    test.check(bounds <= 2e-3f * extent, label + QString("bounds within %1 of its size").arg(bounds / extent));
    std::vector<float> tc, tq;
    GltfShape::readTriangles(control, QFileInfo(control).path(), tc);
    GltfShape::readTriangles(variant, QFileInfo(variant).path(), tq);
    if (tc.empty() && tq.empty()) {
        qint64 cornersC = 0, cornersQ = 0;
        for (const RenderItem *item : c.packets)
            cornersC += item->mesh.count;
        for (const RenderItem *item : q.packets)
            cornersQ += item->mesh.count;
        test.check(cornersQ > 0 && cornersQ == cornersC,
                   label + QString("%1 corners drawn (skinned, in %2 packets) against %3 (in %4)")
                                   .arg(cornersQ).arg(q.packets.size()).arg(cornersC).arg(c.packets.size()));
        return;
    }
    const double ac = area(tc), aq = area(tq);
    test.check(!tq.empty() && tq.size() <= tc.size() && tq.size() * 1000 >= tc.size() * 995
                       && std::abs(aq - ac) <= 5e-3 * ac,
               label + QString("%1 triangles against %2, area within %3").arg(tq.size() / 9).arg(tc.size() / 9)
                               .arg(std::abs(aq - ac) / ac));
}

// MeshoptCubeTest (KHR_meshopt_compression: every mode and filter). Its
// glTF variant keeps the decoded data in a fallback file: read as a plain
// buffer (the extension taken out of a copy) it must give what decoding
// gives; as it is, its fallback file is not read but decoded into.
void meshoptCube(TokenTest::Suite &test, const QString &models, const QTemporaryDir &dir) {
    const QString decodedPath = models + "/MeshoptCubeTest/glTF-Meshopt/MeshoptCubeTest.gltf";
    const QString fallbackDir = models + "/MeshoptCubeTest/glTF";
    if (!QFileInfo::exists(decodedPath) || !QFileInfo::exists(fallbackDir + "/MeshoptCubeTest.gltf")) {
        test.check(false, "MeshoptCubeTest: glTF-Meshopt and glTF present");
        return;
    }
    const QString copyDir = dir.filePath("MeshoptCubeTest");
    QDir().mkpath(copyDir);
    for (const QString &name : QDir(fallbackDir).entryList(QDir::Files))
        if (name != "MeshoptCubeTest.gltf")
            QFile::copy(fallbackDir + "/" + name, copyDir + "/" + name);
    QFile source(fallbackDir + "/MeshoptCubeTest.gltf");
    QJsonObject root;
    if (source.open(QIODevice::ReadOnly))
        root = QJsonDocument::fromJson(source.readAll()).object();
    auto strip = [](QJsonObject o) {
        QJsonObject extensions = o.value("extensions").toObject();
        extensions.remove("KHR_meshopt_compression");
        if (extensions.isEmpty())
            o.remove("extensions");
        else
            o["extensions"] = extensions;
        return o;
    };
    for (const char *list : {"bufferViews", "buffers"}) {
        QJsonArray items = root.value(list).toArray();
        for (int i = 0; i < items.size(); ++i)
            items[i] = strip(items[i].toObject());
        root[list] = items;
    }
    QStringList used;
    for (const QJsonValue &name : root.value("extensionsUsed").toArray())
        if (name.toString() != "KHR_meshopt_compression")
            used.push_back(name.toString());
    root["extensionsUsed"] = QJsonArray::fromStringList(used);
    const QString plainPath = copyDir + "/MeshoptCubeTest.gltf";
    QFile plain(plainPath);
    if (plain.open(QIODevice::WriteOnly))
        plain.write(QJsonDocument(root).toJson());
    plain.close();

    const Drawn decoded = drawnShape(decodedPath);
    const GltfShape::LoadStats stats = decoded.shape->isLoaded() ? decoded.shape->lastLoadStats() : GltfShape::LoadStats();
    test.check(decoded.shape->isLoaded() && stats.compressedViews == 60,
               QString("MeshoptCubeTest: loads, %1 views decoded (ATTRIBUTES, TRIANGLES, INDICES; octahedral, "
                       "quaternion, exponential and colour filters)").arg(stats.compressedViews));
    std::vector<GltfShape::CpuPrimitive> fromStreams, fromFallback, asItIs;
    GltfShape::readPrimitives(decodedPath, QFileInfo(decodedPath).path(), fromStreams);
    GltfShape::readPrimitives(plainPath, copyDir, fromFallback);
    GltfShape::readPrimitives(fallbackDir + "/MeshoptCubeTest.gltf", fallbackDir, asItIs);
    const qint64 differing = primitiveDifferences(fromFallback, fromStreams, 1e-5f);
    test.check(!fromStreams.empty() && differing == 0,
               QString("MeshoptCubeTest: %1 placements decoded as its fallback data holds them (%2 differ)")
                       .arg(fromStreams.size()).arg(differing));
    test.check(primitiveDifferences(asItIs, fromStreams, 0.0f) == 0,
               "MeshoptCubeTest: its glTF variant decoded into the fallback buffer, as glTF-Meshopt");
}

}

int TsreTests::runGltfQuantizationSuite(const QString &packing, bool verbose) {
    TokenTest::Suite test{"[tests:gltf-quantization]", verbose};
    QTemporaryDir dir;
    const QStringList quantization{"KHR_mesh_quantization"};

    const Loaded control = load(dir, "control.glb", Variant());
    test.check(control.shape->isLoaded() && control.triangles.size() == 18 && control.primitives.size() == 1
                       && control.packets.size() == 1,
               "the Float32 control loads: two triangles, one primitive, one packet");

    struct Case {
        QString name;
        Positions positions;
        bool byteNormals;
        bool boundsInFile;
        float tolerance;
    };
    const Case cases[] = {
        {"normalized UNSIGNED_SHORT positions, BYTE normals", Positions::Normalized16, true, true, 1e-4f},
        {"UNSIGNED_SHORT 14-bit codes, not normalized", Positions::Integer14, true, true, 2e-4f},
        {"normalized positions, accessor without min and max", Positions::Normalized16, false, false, 1e-4f},
    };
    for (const Case &c : cases) {
        Variant v;
        v.positions = c.positions;
        v.byteNormals = c.byteNormals;
        v.boundsInFile = c.boundsInFile;
        v.used = v.required = quantization;
        const Loaded q = load(dir, QString("case%1.glb").arg(&c - cases), v);
        test.check(q.shape->isLoaded(), c.name + ": loads");
        if (!q.shape->isLoaded())
            continue;
        const float *a = control.shape->getBound(), *b = q.shape->getBound();
        float bounds = 0.0f;
        for (int i = 0; i < 6; ++i)
            bounds = std::max(bounds, std::abs(a[i] - b[i]));
        test.check(bounds <= c.tolerance && a[0] > a[1], c.name + ": the shape's bounds as the control's");
        test.check(maxDifference(q.triangles, control.triangles) <= c.tolerance,
                   c.name + ": positions decoded, placed by the leaf");
        const bool onePrimitive = q.primitives.size() == 1;
        test.check(onePrimitive
                           && attributeDifference(q.primitives[0], control.primitives[0], 3, 3)
                                   <= (c.byteNormals ? 0.01f : 1e-6f)
                           && attributeDifference(q.primitives[0], control.primitives[0], 6, 2) == 0.0f,
                   c.name + ": normals and texture coordinates as the control's");
        test.check(onePrimitive && attributeDifference(q.primitives[0], control.primitives[0], 9, 4) <= 0.01f,
                   c.name + ": generated tangents as the control's");
        test.check(q.packets.size() == 1
                           && boundsDifference(q.packets[0]->bounds, control.packets[0]->bounds) <= 4.0f * c.tolerance,
                   c.name + ": the packet's culling sphere as the control's");
    }

    // BYTE normals on Float32 positions: read (main generated them).
    {
        Variant v;
        v.byteNormals = true;
        v.used = v.required = quantization;
        const Loaded q = load(dir, "byte-normals.glb", v);
        const bool read = q.primitives.size() == 1
                && attributeDifference(q.primitives[0], control.primitives[0], 3, 3) <= 0.01f;
        test.check(q.shape->isLoaded() && read, "BYTE normals on Float32 positions: read, not generated");
    }

    // One mesh drawn by two doors through two leaves.
    {
        Variant cv;
        cv.twoDoors = true;
        Variant qv = cv;
        qv.positions = Positions::Normalized16;
        qv.byteNormals = true;
        qv.used = qv.required = quantization;
        const Loaded c2 = load(dir, "two-control.glb", cv);
        const Loaded q2 = load(dir, "two-quantized.glb", qv);
        test.check(q2.packets.size() == 2 && q2.packets[0]->mesh.handle == q2.packets[1]->mesh.handle,
                   "a mesh drawn by two leaves: one GPU mesh");
        auto byX = [](QVector<RenderItem *> packets) {
            std::sort(packets.begin(), packets.end(),
                      [](const RenderItem *a, const RenderItem *b) { return a->bounds.center[0] < b->bounds.center[0]; });
            return packets;
        };
        const QVector<RenderItem *> pc = byX(c2.packets), pq = byX(q2.packets);
        test.check(pc.size() == 2 && pq.size() == 2 && boundsDifference(pc[0]->bounds, pq[0]->bounds) <= 4e-4f
                           && boundsDifference(pc[1]->bounds, pq[1]->bounds) <= 4e-4f,
                   "each placement where its door is (bounds as the control's)");
        test.check(maxDifference(q2.triangles, c2.triangles) <= 1e-4f, "both placements' triangles as the control's");

        ShapeHierarchyInfo hc, hq;
        c2.shape->fillShapeHierarchyInfo(&hc, c2.state);
        q2.shape->fillShapeHierarchyInfo(&hq, q2.state);
        QSet<QString> partNodes;
        for (const ShapeHierarchyInfo::ShapePart &part : hq.parts)
            if (part.matrixId >= 0 && part.matrixId < hq.matrices.size())
                partNodes.insert(hq.matrices[part.matrixId]);
        test.check(hq.matrices == hc.matrices && hq.hierarchy == hc.hierarchy && hq.parts.size() == 2
                           && partNodes == QSet<QString>{"DOOR_A", "DOOR_B"},
                   "the hierarchy lists the doors with their parts, without the decode leaves");
    }

    // Index widths.
    for (const int type : {5121, 5123, 5125}) {
        Variant v;
        v.positions = Positions::Normalized16;
        v.indexType = type;
        v.used = v.required = quantization;
        const Loaded q = load(dir, QString("indices%1.glb").arg(type), v);
        test.check(maxDifference(q.triangles, control.triangles) <= 1e-4f,
                   QString("indices of component type %1").arg(type));
    }

    // Required extensions: a geometry compression TSRE does not decode
    // refuses the file; anything else unknown is drawn without it.
    {
        Variant compressed;
        compressed.positions = Positions::Normalized16;
        compressed.used = compressed.required = QStringList{"KHR_mesh_quantization", "KHR_draco_mesh_compression"};
        const Loaded refused = load(dir, "draco-required.glb", compressed);
        test.check(!refused.shape->isLoaded() && refused.shape->hasLoadFailed(),
                   "a file requiring a geometry compression TSRE does not decode: not loaded");
        Variant required;
        required.positions = Positions::Normalized16;
        required.used = required.required = QStringList{"KHR_mesh_quantization", "EXT_test_unknown"};
        const Loaded drawn = load(dir, "unknown-required.glb", required);
        test.check(drawn.shape->isLoaded() && maxDifference(drawn.triangles, control.triangles) <= 1e-4f,
                   "a file requiring another extension TSRE does not read: drawn without it");
        Variant used;
        used.used = QStringList{"EXT_test_unknown"};
        const Loaded loaded = load(dir, "unknown-used.glb", used);
        test.check(loaded.shape->isLoaded(), "an unknown extension only used: loaded");
    }

    // Texture coordinates by the normalized flag.
    {
        Variant codes;
        codes.uvType = 5122;
        codes.uvScale = 100.0f;
        codes.used = codes.required = quantization;
        const Loaded q = load(dir, "uv-short.glb", codes);
        const std::vector<float> *vertices = q.primitives.size() == 1 ? q.primitives[0].vertices.get() : nullptr;
        test.check(vertices != nullptr && vertices->size() >= size_t(3 * RenderItem::PBR)
                           && (*vertices)[2 * RenderItem::PBR + 6] == 100.0f
                           && (*vertices)[2 * RenderItem::PBR + 7] == 100.0f,
                   "SHORT texture coordinates, not normalized (KHR_mesh_quantization): their values");
        Variant legacy;
        legacy.uvType = 5123;
        legacy.uvScale = 65535.0f;
        const Loaded l = load(dir, "uv-legacy.glb", legacy);
        test.check(l.primitives.size() == 1
                           && attributeDifference(l.primitives[0], control.primitives[0], 6, 2) <= 1e-6f,
                   "UNSIGNED_SHORT texture coordinates without the extension: normalized, as before");
    }

    // An emissive lens 8 cm wide: one light, its cells in metres.
    {
        Variant cv;
        cv.geometry = lens();
        cv.emissive = true;
        Variant qv = cv;
        qv.positions = Positions::Normalized16;
        qv.byteNormals = true;
        qv.used = qv.required = quantization;
        const Loaded lc = load(dir, "lens-control.glb", cv);
        const Loaded lq = load(dir, "lens-quantized.glb", qv);
        bool same = lc.packets.size() == 1 && lq.packets.size() == 1 && lc.packets[0]->lights.size() == 1
                && lq.packets[0]->lights.size() == 1;
        if (same) {
            const RenderItem::Light &a = lc.packets[0]->lights[0], &b = lq.packets[0]->lights[0];
            const float s = decodeScale(qv);
            float pa[3], pb[3];
            transformPoint(lc.packets[0]->msMatrix, a.position, pa);
            transformPoint(lq.packets[0]->msMatrix, b.position, pb);
            for (int c = 0; c < 3; ++c)
                same = same && std::abs(pa[c] - pb[c]) <= 1e-4f;
            // The renderer scales a light's intensity by the node's scale
            // squared and its radius by the scale.
            same = same && std::abs(b.intensity * s * s - a.intensity) <= 1e-3f * a.intensity
                    && std::abs(b.radius * s - a.radius) <= 1e-4f;
        }
        test.check(same, "an emissive lens 8 cm wide: one light, as the control's");
    }

    // Meshopt (step 5): the quantized door compressed, decoded exactly.
    {
        Variant plain;
        plain.positions = Positions::Normalized16;
        plain.byteNormals = true;
        plain.used = plain.required = quantization;
        Variant packed = plain;
        packed.meshopt = true;
        const Loaded p = load(dir, "meshopt-control.glb", plain);
        const Loaded m = load(dir, "meshopt-indices.glb", packed);
        const GltfShape::LoadStats stats = m.shape->isLoaded() ? m.shape->lastLoadStats() : GltfShape::LoadStats();
        test.check(m.shape->isLoaded() && stats.compressedViews == 4 && stats.decodedBytes > 0 && !p.triangles.empty()
                           && m.triangles == p.triangles && primitiveDifferences(m.primitives, p.primitives, 0.0f) == 0,
                   "EXT_meshopt_compression, ATTRIBUTES and INDICES into a fallback buffer: exactly the quantized file");

        Variant triangles = packed;
        triangles.khr = true;
        triangles.indexMode = "TRIANGLES";
        triangles.indexType = 5125;
        triangles.octahedralNormals = true;
        const Loaded t = load(dir, "meshopt-triangles.glb", triangles);
        float normals = std::numeric_limits<float>::infinity();
        if (t.primitives.size() == 1 && t.primitives[0].vertices) {
            const std::vector<float> &v = *t.primitives[0].vertices;
            normals = 0.0f;
            for (size_t i = 0; i + RenderItem::PBR <= v.size(); i += RenderItem::PBR)
                normals = std::max({normals, std::abs(v[i + 3]), std::abs(v[i + 4] - 0.6f), std::abs(v[i + 5] - 0.8f)});
        }
        test.check(t.shape->isLoaded() && rotatedDifferences(t.triangles, p.triangles, 3, 0.0f) == 0 && normals <= 0.02f,
                   QString("KHR_meshopt_compression (vertex codec 1), TRIANGLES of 32-bit indices, octahedral "
                           "normals: the same triangles, normals within %1").arg(normals));

        Variant two = packed;
        two.twoDoors = true;
        const Loaded d = load(dir, "meshopt-two.glb", two);
        test.check(d.packets.size() == 2 && d.packets[0]->mesh.handle == d.packets[1]->mesh.handle,
                   "a compressed mesh drawn by two leaves: one GPU mesh");

        Variant truncated = packed;
        truncated.truncate = 8;
        const Loaded broken = load(dir, "meshopt-truncated.glb", truncated);
        test.check(!broken.shape->isLoaded() && broken.shape->hasLoadFailed(), "a stream cut short: not loaded");

        Variant missing = packed;
        missing.fallbackUri = true;
        const Loaded named = load(dir, "meshopt-fallback-uri.glb", missing);
        test.check(named.shape->isLoaded() && named.triangles == p.triangles,
                   "a fallback buffer naming a file that is not there: not read, decoded into");
    }

    // Khronos' samples, when TSRE_GLTF_SAMPLE_ASSETS is set: quantized
    // (gltfpack), meshopt with filters.
    const QString samples = qEnvironmentVariable("TSRE_GLTF_SAMPLE_ASSETS");
    if (!samples.isEmpty() && QFileInfo::exists(samples + "/Models")) {
        const QString models = samples + "/Models";
        for (const char *model : {"Duck", "Avocado", "Lantern", "AnimatedMorphCube"})
            compareSample(test, QString("sample %1 glTF-Quantized: ").arg(model),
                          QString("%1/%2/glTF/%2.gltf").arg(models, model),
                          QString("%1/%2/glTF-Quantized/%2.gltf").arg(models, model));
        for (const char *model : {"DragonAttenuation", "BrainStem"})
            compareSample(test, QString("sample %1 glTF-Meshopt-EXT: ").arg(model),
                          QString("%1/%2/glTF-Binary/%2.glb").arg(models, model),
                          QString("%1/%2/glTF-Meshopt-EXT/%2.gltf").arg(models, model));
        meshoptCube(test, models, dir);
    }

    // assets-gen's coaches, with --test-cases naming its packing folder.
    if (!packing.isEmpty()) {
        const QDir quantizedDir(packing + "/quantized-png");
        const QStringList files = quantizedDir.entryList({"*.glb"}, QDir::Files, QDir::Name);
        test.check(!files.isEmpty(), "the packing folder holds quantized-png/*.glb");
        for (const QString &file : files) {
            const QString name = QFileInfo(file).completeBaseName();
            compareCoach(test, name, packing + "/reuse/" + file, quantizedDir.filePath(file));
            // Its meshopt version: exactly quantized-png's decoded data.
            const QString meshoptPng = packing + "/meshopt-png/" + file;
            if (QFileInfo::exists(meshoptPng))
                compareExact(test, QString("coach %1 meshopt-png: ").arg(name), quantizedDir.filePath(file), meshoptPng);
            // Its BC7 versions (TSRE_texture_ktx2, not read yet): the same
            // geometry, drawn untextured.
            std::vector<float> png;
            GltfShape::readTriangles(quantizedDir.filePath(file), quantizedDir.path(), png);
            for (const char *folder : {"quantized", "meshopt"}) {
                const QString bc7 = packing + "/" + folder + "/" + file;
                if (!QFileInfo::exists(bc7))
                    continue;
                const Drawn drawn = drawnShape(bc7);
                std::vector<float> packed;
                GltfShape::readTriangles(bc7, QFileInfo(bc7).path(), packed);
                test.check(drawn.shape->isLoaded() && !png.empty() && packed == png,
                           QString("coach %1 %2 (BC7): loads, its triangles those of quantized-png").arg(name, folder));
            }
        }
    }
    return test.finish();
}
