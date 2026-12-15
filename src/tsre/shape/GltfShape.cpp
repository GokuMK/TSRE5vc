/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/fileFunctions/ContentPath.h>
#include <tsre/shape/GltfShape.h>
#include <tsre/shape/Impostor.h>

#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>

#include <shapeViewer/ContentHierarchyInfo.h>
#include <shapeViewer/ShapeHierarchyInfo.h>
#include <shapeViewer/ShapeTextureInfo.h>

#include <tsre/Game.h>
#include <tsre/math3d/GLMatrix.h>
#include <tsre/ogl/GLUU.h>
#include <tsre/renderer/EmissiveEmitters.h>
#include <meshoptimizer/meshoptimizer.h>
#include <tsre/renderer/Mesh.h>
#include <tsre/renderer/RenderItem.h>
#include <tsre/renderer/Renderer.h>
#include <tsre/renderer/SelectionId.h>
#include <tsre/shape/ShapeLoader.h>
#include <tsre/shape/SkeletalAnimation.h>
#include <tsre/texture/TexLib.h>
#include <tsre/texture/Texture.h>

#include <algorithm>
#include <vector>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <functional>
#include <memory>

#ifndef __APPLE__
#include <GL/gl.h>
#else
#include <OpenGL/gl.h>
#endif

namespace {

// Cached packets may still be queued; the renderer deletes them when safe.
void retireRenderItems(QVector<RenderItem*>& items) {
    for (RenderItem* item : items)
        Renderer::retirePacket(item);
    items.clear();
}

static QString normalizePathId(QString pathid) {
    pathid.replace("\\", "/");
    pathid = ContentPath::normalize(pathid);
    return pathid;
}

static QString cleanJoinPath(const QString& baseDir, const QString& uriOrPath) {
    if (uriOrPath.isEmpty()) {
        return normalizePathId(baseDir);
    }
    QString out;
    if (QDir::isAbsolutePath(uriOrPath)) {
        out = uriOrPath;
    } else {
        out = QDir(baseDir).filePath(uriOrPath);
    }
    out = QDir::cleanPath(out);
    return normalizePathId(out);
}

static bool decodeDataUri(const QString& uri, QByteArray& outBytes, QString& outMimeType) {
    if (!uri.startsWith("data:", Qt::CaseInsensitive)) {
        return false;
    }

    const int comma = uri.indexOf(',');
    if (comma < 0) {
        return false;
    }

    const QString meta = uri.mid(5, comma - 5);
    outMimeType = meta.section(';', 0, 0);
    const bool isBase64 = meta.contains(";base64", Qt::CaseInsensitive);
    const QByteArray payload = uri.mid(comma + 1).toLatin1();

    if (isBase64) {
        outBytes = QByteArray::fromBase64(payload);
        return !outBytes.isEmpty();
    }

    outBytes = QByteArray::fromPercentEncoding(payload);
    return !outBytes.isEmpty();
}

static bool readUint32LE(const QByteArray& data, int offset, quint32& out) {
    if (offset < 0 || offset + 4 > data.size()) {
        return false;
    }
    const auto* p = reinterpret_cast<const unsigned char*>(data.constData() + offset);
    out = quint32(p[0]) | (quint32(p[1]) << 8) | (quint32(p[2]) << 16) | (quint32(p[3]) << 24);
    return true;
}

static bool readGlbFile(const QString& path, QByteArray& outJsonChunk, QByteArray& outBinChunk, QString& outError) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        outError = QString("GLB: file not found or unreadable: %1").arg(path);
        return false;
    }

    const QByteArray bytes = file.readAll();
    if (bytes.size() < 12) {
        outError = QString("GLB: file too small: %1").arg(path);
        return false;
    }

    quint32 magic = 0;
    quint32 version = 0;
    quint32 length = 0;
    if (!readUint32LE(bytes, 0, magic) || !readUint32LE(bytes, 4, version) || !readUint32LE(bytes, 8, length)) {
        outError = QString("GLB: failed to read header: %1").arg(path);
        return false;
    }

    if (magic != 0x46546C67u /* 'glTF' */) {
        outError = QString("GLB: invalid magic in: %1").arg(path);
        return false;
    }
    if (version != 2u) {
        outError = QString("GLB: unsupported version %1 in: %2").arg(version).arg(path);
        return false;
    }
    if (length > quint32(bytes.size())) {
        outError = QString("GLB: declared length exceeds file size in: %1").arg(path);
        return false;
    }

    int offset = 12;
    while (offset + 8 <= bytes.size()) {
        quint32 chunkLength = 0;
        quint32 chunkType = 0;
        if (!readUint32LE(bytes, offset, chunkLength) || !readUint32LE(bytes, offset + 4, chunkType)) {
            break;
        }
        offset += 8;
        if (offset + int(chunkLength) > bytes.size()) {
            outError = QString("GLB: chunk exceeds file size in: %1").arg(path);
            return false;
        }

        const QByteArray chunkData = bytes.mid(offset, int(chunkLength));
        if (chunkType == 0x4E4F534Au /* JSON */) {
            outJsonChunk = chunkData;
        } else if (chunkType == 0x004E4942u /* BIN\\0 */) {
            outBinChunk = chunkData;
        }

        offset += int(chunkLength);
    }

    if (outJsonChunk.isEmpty()) {
        outError = QString("GLB: missing JSON chunk: %1").arg(path);
        return false;
    }

    return true;
}

static int componentCountForType(const QString& type) {
    if (type == "SCALAR") return 1;
    if (type == "VEC2") return 2;
    if (type == "VEC3") return 3;
    if (type == "VEC4") return 4;
    if (type == "MAT2") return 4;
    if (type == "MAT3") return 9;
    if (type == "MAT4") return 16;
    return 0;
}

static int componentByteSize(int componentType) {
    switch (componentType) {
        case 5120: return 1; // BYTE
        case 5121: return 1; // UNSIGNED_BYTE
        case 5122: return 2; // SHORT
        case 5123: return 2; // UNSIGNED_SHORT
        case 5125: return 4; // UNSIGNED_INT
        case 5126: return 4; // FLOAT
        default: return 0;
    }
}

static float readComponentAsFloat(const char* p, int componentType, bool normalized) {
    if (p == nullptr) {
        return 0.0f;
    }

    switch (componentType) {
        case 5126: { // FLOAT
            float v = 0.0f;
            std::memcpy(&v, p, sizeof(float));
            return v;
        }
        case 5121: { // UNSIGNED_BYTE
            const uint8_t v = *reinterpret_cast<const uint8_t*>(p);
            return normalized ? float(v) / 255.0f : float(v);
        }
        case 5123: { // UNSIGNED_SHORT
            uint16_t v = 0;
            std::memcpy(&v, p, sizeof(uint16_t));
            return normalized ? float(v) / 65535.0f : float(v);
        }
        case 5120: { // BYTE
            const int8_t v = *reinterpret_cast<const int8_t*>(p);
            if (!normalized) return float(v);
            const float f = float(v) / 127.0f;
            return f < -1.0f ? -1.0f : f;
        }
        case 5122: { // SHORT
            int16_t v = 0;
            std::memcpy(&v, p, sizeof(int16_t));
            if (!normalized) return float(v);
            const float f = float(v) / 32767.0f;
            return f < -1.0f ? -1.0f : f;
        }
        case 5125: { // UNSIGNED_INT
            uint32_t v = 0;
            std::memcpy(&v, p, sizeof(uint32_t));
            return float(v);
        }
        default:
            return 0.0f;
    }
}

static unsigned int readComponentAsUInt(const char* p, int componentType) {
    if (p == nullptr) {
        return 0;
    }

    switch (componentType) {
        case 5121: { // UNSIGNED_BYTE
            return unsigned(*reinterpret_cast<const uint8_t*>(p));
        }
        case 5123: { // UNSIGNED_SHORT
            uint16_t v = 0;
            std::memcpy(&v, p, sizeof(uint16_t));
            return unsigned(v);
        }
        case 5125: { // UNSIGNED_INT
            uint32_t v = 0;
            std::memcpy(&v, p, sizeof(uint32_t));
            return unsigned(v);
        }
        default:
            return 0;
    }
}

// The component types a position may have: FLOAT, and with
// KHR_mesh_quantization BYTE, UNSIGNED_BYTE, SHORT and UNSIGNED_SHORT,
// normalized or not (task shapes 23).
static bool positionComponentType(int componentType) {
    return componentType == 5126 || componentType == 5120 || componentType == 5121
            || componentType == 5122 || componentType == 5123;
}

// Those of a normal or a tangent: FLOAT, or normalized BYTE or SHORT
// (KHR_mesh_quantization).
static bool directionComponentType(int componentType) {
    return componentType == 5126 || componentType == 5120 || componentType == 5122;
}

// An accessor's min or max value decoded as its data is: glTF gives integer
// accessors' bounds in their component type (a quantized position's codes).
static float decodeBoundValue(float value, int componentType, bool normalized) {
    if (!normalized)
        return value;
    switch (componentType) {
        case 5121: return value / 255.0f;
        case 5123: return value / 65535.0f;
        case 5120: return std::max(value / 127.0f, -1.0f);
        case 5122: return std::max(value / 32767.0f, -1.0f);
        default: return value;
    }
}

// A direction decoded from integers (a quantized normal or tangent) made a
// unit vector again; a zero one stays.
static void normalizeDirection(float *v) {
    const float length = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (length > 1e-12f)
        for (int c = 0; c < 3; ++c)
            v[c] /= length;
}

// A decode leaf (task shapes 23): assets-gen's KHR_mesh_quantization packer
// moves a quantized mesh onto an added child "__qpos_<its parent's index>",
// with no children, whose transform decodes the mesh. The parent is the
// part the file means: a leaf is listed as its parent, never on its own.
static bool decodeLeaf(const QString &name, int parent, bool hasChildren, bool drawsMesh) {
    static const QString prefix = QStringLiteral("__qpos_");
    if (parent < 0 || hasChildren || !drawsMesh || !name.startsWith(prefix))
        return false;
    bool ok = false;
    const int index = QStringView(name).mid(prefix.size()).toInt(&ok);
    return ok && index == parent;
}

struct AccessorView {
    const char* data = nullptr;
    int stride = 0;
    int componentCount = 0;
    int componentType = 0;
    bool normalized = false;
    int count = 0;
};

// Up to `components` values of a vertex; false past the accessor's end.
// Integers are read by the accessor's normalized flag, or always normalized
// with forceNormalized: colours and weights, which glTF allows only so, and
// texture coordinates and directions of files without KHR_mesh_quantization
// (as TSRE read them before task shapes 23).
static bool readAttribute(const AccessorView &view, unsigned int index, int components, float *out,
                          bool forceNormalized) {
    if (view.count <= 0 || index >= unsigned(view.count))
        return false;
    const char *p = view.data + size_t(index) * size_t(view.stride);
    const int size = componentByteSize(view.componentType);
    const bool normalized = view.normalized || (forceNormalized && view.componentType != 5126);
    for (int c = 0; c < components && c < view.componentCount; ++c)
        out[c] = readComponentAsFloat(p + c * size, view.componentType, normalized);
    return true;
}

struct GltfBuffer {
    QByteArray data;
    qint64 byteLength = 0;
    // A meshopt fallback buffer (task shapes 23): filled by decoding the
    // views compressed into it; its own file, if any, is not read.
    bool fallback = false;
};

struct GltfBufferView {
    int buffer = 0;
    int byteOffset = 0;
    int byteLength = 0;
    int byteStride = 0;
    // EXT_ or KHR_meshopt_compression (task shapes 23): the compressed
    // stream this view is decoded from, in buffer meshoptBuffer (-1: none).
    int meshoptBuffer = -1;
    qint64 meshoptOffset = 0;
    qint64 meshoptLength = 0;
    int meshoptStride = 0;
    int meshoptCount = 0;
    QString meshoptMode;
    QString meshoptFilter;
};

struct GltfAccessor {
    int bufferView = -1;
    int byteOffset = 0;
    int componentType = 0;
    int count = 0;
    QString type;
    bool normalized = false;
    bool hasSparse = false;
    QVector<float> min;
    QVector<float> max;
};

struct GltfImage {
    QString uri;
    int bufferView = -1;
    QString mimeType;
};

struct GltfTexture {
    int source = -1;
    int sampler = -1;
};

// Wrap modes of a texture sampler, as GL enums (10497 repeats).
struct GltfSampler {
    int wrapS = 10497;
    int wrapT = 10497;
};

// A material's reference to a texture: index and texture coordinate set.
struct GltfTextureRef {
    int index = -1;
    int texCoord = 0;
    // KHR_texture_transform as rows of a 2 x 3 matrix.
    float transform[6] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
};

struct GltfMaterial {
    QString name;
    GltfTextureRef baseColorTexture;
    float baseColorFactor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float metallicFactor = 1.0f;
    float roughnessFactor = 1.0f;
    GltfTextureRef metallicRoughnessTexture;
    GltfTextureRef normalTexture;
    float normalScale = 1.0f;
    GltfTextureRef occlusionTexture;
    float occlusionStrength = 1.0f;
    GltfTextureRef emissiveTexture;
    float emissiveFactor[3] = {0.0f, 0.0f, 0.0f};
    QString alphaMode = "OPAQUE";
    float alphaCutoff = 0.5f;
    bool doubleSided = false;
    // KHR_materials_unlit.
    bool unlit = false;
    // KHR_materials_clearcoat.
    float clearcoatFactor = 0.0f;
    float clearcoatRoughnessFactor = 0.0f;
    GltfTextureRef clearcoatTexture;
    GltfTextureRef clearcoatRoughnessTexture;
    GltfTextureRef clearcoatNormalTexture;
    float clearcoatNormalScale = 1.0f;
    // KHR_materials_specular and KHR_materials_ior.
    float specularFactor = 1.0f;
    GltfTextureRef specularTexture;
    float specularColorFactor[3] = {1.0f, 1.0f, 1.0f};
    GltfTextureRef specularColorTexture;
    float ior = 1.5f;
    // KHR_materials_transmission and KHR_materials_volume.
    float transmissionFactor = 0.0f;
    GltfTextureRef transmissionTexture;
    float thicknessFactor = 0.0f;
    GltfTextureRef thicknessTexture;
    float attenuationDistance = 0.0f;
    float attenuationColor[3] = {1.0f, 1.0f, 1.0f};
    // KHR_materials_diffuse_transmission: the amount (alpha of its
    // texture) and the colour (sRGB colour of its texture).
    float diffuseTransmissionFactor = 0.0f;
    GltfTextureRef diffuseTransmissionTexture;
    float diffuseTransmissionColorFactor[3] = {1.0f, 1.0f, 1.0f};
    GltfTextureRef diffuseTransmissionColorTexture;
};

struct GltfPrimitive {
    int position = -1;
    int normal = -1;
    int texcoord0 = -1;
    int texcoord1 = -1;
    int tangent = -1;
    int color0 = -1;
    // Skinning (task humans 02): the first set of joints and weights; a
    // second set (JOINTS_1) is noted and left out.
    int joints0 = -1;
    int weights0 = -1;
    int joints1 = -1;
    int indices = -1;
    int material = -1;
    int mode = 4; // TRIANGLES
};

struct GltfMesh {
    QString name;
    QVector<GltfPrimitive> primitives;
};

// A KHR_lights_punctual light: point or spot (directional lights are
// skipped), intensity in candela, range 0 for none.
struct GltfLight {
    // Open Rails' OPENRAILS_light_name (extras) when given, else its name;
    // the name an ENG light binds it by: the extra only (task shapes 14).
    QString name;
    QString bindName;
    // extras.TSRE_on false: off until something switches it on.
    bool on = true;
    // What it is on a road car: by its bindName, else its glTF name.
    ShapeLights::CarRole carRole = ShapeLights::CarRole::None;
    // extras.TSRE_viewDistance (m; 0 none): farther from the camera it
    // lights nothing (task shapes 16).
    float viewDistance = 0.0f;
    // extras.TSRE_shadows ("Scene", "Own", "None"), TSRE_ambient
    // [fraction, range] and TSRE_ambientColor [r, g, b], as an .sd light's
    // Shadows, Ambient and AmbientColor3F (task renderer 46 C).
    ShapeLights::Light::Shadows shadows = ShapeLights::Light::Shadows::Default;
    float ambient = 0.0f;
    float ambientRange = 0.0f;
    bool ambientColored = false;
    float ambientColor[3] = {1.0f, 1.0f, 1.0f};
    bool spot = false;
    bool supported = true;
    float color[3] = {1.0f, 1.0f, 1.0f};
    float intensity = 1.0f;
    float range = 0.0f;
    float innerCone = 0.0f;
    float outerCone = 0.785398f;
};

struct GltfNode {
    QString name;
    int mesh = -1;
    // The skin its mesh is skinned by (task humans 02).
    int skin = -1;
    // KHR_lights_punctual light index.
    int light = -1;
    QVector<int> children;
    QVector<float> matrix;
    QVector<float> translation;
    QVector<float> rotation;
    QVector<float> scale;
    // MSFT_lod: the nodes standing in for this one at lower detail, and
    // extras.MSFT_screencoverage, the least screen coverage of each level.
    QVector<int> lodIds;
    QVector<float> screenCoverage;
};

// A skin (task humans 02): its joints (nodes) and their inverse bind
// matrices (an accessor of MAT4 floats; identity when absent).
struct GltfSkin {
    QString name;
    QVector<int> joints;
    int inverseBindMatrices = -1;
};

// An animation (task humans 02): channels moving nodes' translation,
// rotation or scale by samplers' keys. Morph target weights are left out.
struct GltfAnimationSampler {
    int input = -1;
    int output = -1;
    QString interpolation = "LINEAR";
};
struct GltfAnimationChannel {
    int sampler = -1;
    int node = -1;
    QString path;
};
struct GltfAnimation {
    QString name;
    QVector<GltfAnimationSampler> samplers;
    QVector<GltfAnimationChannel> channels;
    // extras.TSRE_use, extras.TSRE_weight: what a person plays it for (idle,
    // walk, named: by name only) and how often among them (task humans 05);
    // extras.TSRE_brisk: how often among the brisk walks (0 not one).
    QString use;
    float weight = 1.0f;
    float brisk = 0.0f;
};

struct GltfScene {
    QVector<int> nodes;
    // extras.TSRE_distanceLevelExtension: how far the last level is drawn on
    // (task shapes 16).
    QString distanceLevelExtension;
    // extras.TSRE_lightSchedule: when its lights are on (task renderer 46).
    QString lightSchedule;
    // extras.TSRE_walk: its role in walk areas (task humans 04).
    QString walk;
};

struct GltfModel {
    QVector<GltfBuffer> buffers;
    QVector<GltfBufferView> bufferViews;
    QVector<GltfAccessor> accessors;
    QVector<GltfImage> images;
    QVector<GltfTexture> textures;
    QVector<GltfSampler> samplers;
    QVector<GltfMaterial> materials;
    QVector<GltfMesh> meshes;
    QVector<GltfNode> nodes;
    QVector<GltfScene> scenes;
    QVector<GltfLight> lights;
    QVector<GltfSkin> skins;
    QVector<GltfAnimation> animations;
    int defaultScene = 0;
    QStringList extensionsUsed;
    QStringList extensionsRequired;
};

static bool makeAccessorView(const GltfModel& model, int accessorIndex, AccessorView& out, QString& outError) {
    if (accessorIndex < 0 || accessorIndex >= model.accessors.size()) {
        outError = QString("Accessor index out of range: %1").arg(accessorIndex);
        return false;
    }

    const GltfAccessor& accessor = model.accessors[accessorIndex];
    if (accessor.hasSparse) {
        outError = QString("Accessor uses sparse encoding (unsupported)");
        return false;
    }

    if (accessor.bufferView < 0 || accessor.bufferView >= model.bufferViews.size()) {
        outError = QString("Accessor missing/invalid bufferView (unsupported)");
        return false;
    }

    const GltfBufferView& view = model.bufferViews[accessor.bufferView];
    if (view.buffer < 0 || view.buffer >= model.buffers.size()) {
        outError = QString("BufferView has invalid buffer index");
        return false;
    }

    const GltfBuffer& buffer = model.buffers[view.buffer];
    const int compCount = componentCountForType(accessor.type);
    const int compSize = componentByteSize(accessor.componentType);
    if (compCount <= 0 || compSize <= 0) {
        outError = QString("Accessor has unsupported type/componentType");
        return false;
    }

    const int stride = view.byteStride > 0 ? view.byteStride : compCount * compSize;
    const int baseOffset = view.byteOffset + accessor.byteOffset;
    if (baseOffset < 0 || baseOffset >= buffer.data.size()) {
        outError = QString("Accessor data offset out of buffer range");
        return false;
    }

    const qint64 lastByte = qint64(baseOffset) + qint64(accessor.count - 1) * qint64(stride) + qint64(compCount * compSize);
    if (lastByte > buffer.data.size()) {
        outError = QString("Accessor data exceeds buffer size");
        return false;
    }

    out.data = buffer.data.constData() + baseOffset;
    out.stride = stride;
    out.componentCount = compCount;
    out.componentType = accessor.componentType;
    out.normalized = accessor.normalized;
    out.count = accessor.count;
    return true;
}

static QVector<float> jsonFloatArray(const QJsonArray& arr) {
    QVector<float> out;
    out.reserve(arr.size());
    for (const QJsonValue& v : arr) {
        out.push_back(float(v.toDouble()));
    }
    return out;
}

static QVector<int> jsonIntArray(const QJsonArray& arr) {
    QVector<int> out;
    out.reserve(arr.size());
    for (const QJsonValue& v : arr) {
        out.push_back(v.toInt());
    }
    return out;
}

static void buildNodeLocalMatrix(const GltfNode& node, float out[16]) {
    if (node.matrix.size() == 16) {
        for (int i = 0; i < 16; i++) {
            out[i] = node.matrix[i];
        }
        return;
    }

    float t[3] = {0.0f, 0.0f, 0.0f};
    float q[4] = {0.0f, 0.0f, 0.0f, 1.0f}; // x,y,z,w
    float s[3] = {1.0f, 1.0f, 1.0f};

    if (node.translation.size() == 3) {
        t[0] = node.translation[0];
        t[1] = node.translation[1];
        t[2] = node.translation[2];
    }
    if (node.rotation.size() == 4) {
        q[0] = node.rotation[0];
        q[1] = node.rotation[1];
        q[2] = node.rotation[2];
        q[3] = node.rotation[3];
    }
    if (node.scale.size() == 3) {
        s[0] = node.scale[0];
        s[1] = node.scale[1];
        s[2] = node.scale[2];
    }

    Mat4::fromRotationTranslation(out, q, t);
    // Apply scale (T * R * S): scale the basis vectors (first 3 columns).
    out[0] *= s[0]; out[1] *= s[0]; out[2] *= s[0];
    out[4] *= s[1]; out[5] *= s[1]; out[6] *= s[1];
    out[8] *= s[2]; out[9] *= s[2]; out[10] *= s[2];
}

// A node world matrix with a negative determinant turns its meshes inside
// out: their triangles wind clockwise (glTF 2.0, Instantiation).
static bool turnsInsideOut(const float* m) {
    const float det = m[0] * (m[5] * m[10] - m[6] * m[9])
            - m[4] * (m[1] * m[10] - m[2] * m[9])
            + m[8] * (m[1] * m[6] - m[2] * m[5]);
    return det < 0.0f;
}

static void computeSceneWorldMatrices(const GltfModel& model, const QVector<int>& roots, QVector<float*>& outWorld) {
    const int nodeCount = model.nodes.size();
    outWorld.resize(nodeCount);
    QVector<char> visited;
    visited.fill(0, nodeCount);

    for (int i = 0; i < nodeCount; i++) {
        outWorld[i] = new float[16];
        Mat4::identity(outWorld[i]);
    }

    std::function<void(int, const float*)> dfs = [&](int nodeIndex, const float* parentWorld) {
        if (nodeIndex < 0 || nodeIndex >= nodeCount) {
            return;
        }
        if (visited[nodeIndex]) {
            return;
        }

        visited[nodeIndex] = 1;

        float local[16];
        buildNodeLocalMatrix(model.nodes[nodeIndex], local);

        if (parentWorld == nullptr) {
            std::memcpy(outWorld[nodeIndex], local, sizeof(float) * 16);
        } else {
            Mat4::multiply(outWorld[nodeIndex], const_cast<float*>(parentWorld), local);
        }

        for (int child : model.nodes[nodeIndex].children) {
            dfs(child, outWorld[nodeIndex]);
        }
    };

    for (int root : roots) {
        dfs(root, nullptr);
    }

    for (int i = 0; i < nodeCount; i++) {
        if (visited[i]) continue;
        dfs(i, nullptr);
    }
}

// MSFT_lod: which nodes are drawn, at which levels of detail. A node with
// the extension is level 0 of its group; the nodes it names (ids) stand in
// for it, under its parent, at levels 1, 2... Nodes in no group draw at every
// level. A group naming invalid nodes (out of range, itself, nodes of the
// scene or of another group, or with a cycle) is drawn at level 0 only, as by
// a client unaware of the extension; the nodes it names outside the scene are
// not drawn. Other nodes outside the scene draw as before.
struct LodLayout {
    QVector<int> level;     // -1: every level
    QVector<int> lastLevel; // the last level of the node's group
    QVector<int> parent;    // in the drawn hierarchy
    QVector<char> drawn;
    QVector<int> order;     // the drawn nodes, parents first
    int levels = 0;         // 0 without a valid group
    QVector<float> coverage;
};

// Open Rails' screen coverages for a group without MSFT_screencoverage.
static const float DefaultScreenCoverage[] = {0.2f, 0.05f, 0.001f};

static LodLayout layoutLods(const GltfModel &model, const QVector<int> &roots,
                            const QVector<int> &nodeParents, const QString &pathid) {
    const int count = model.nodes.size();
    LodLayout layout;
    layout.level.fill(-1, count);
    layout.lastLevel.fill(0, count);
    layout.parent.fill(-1, count);
    layout.drawn.fill(0, count);
    auto valid = [count](int node) { return node >= 0 && node < count; };
    auto mark = [&](QVector<char> &flags, int start) {
        QVector<int> stack{start};
        while (!stack.isEmpty()) {
            const int node = stack.takeLast();
            if (!valid(node) || flags[node])
                continue;
            flags[node] = 1;
            for (int child : model.nodes[node].children)
                stack.push_back(child);
        }
    };
    // The nodes groups name, with all below them.
    QVector<char> named(count, 0);
    for (const GltfNode &node : model.nodes)
        for (int id : node.lodIds)
            mark(named, id);
    // The ordinary hierarchy: the scene, then parentless nodes outside it.
    QVector<int> starts = roots;
    for (int i = 0; i < count; ++i)
        if (nodeParents.value(i, -1) < 0 && !named[i] && !starts.contains(i))
            starts.push_back(i);
    QVector<char> ordinary(count, 0);
    for (int start : starts)
        mark(ordinary, start);

    const bool lodUsed = model.extensionsUsed.contains("MSFT_lod");
    QVector<char> claimed(count, 0);
    // Why a group's references are invalid; empty when they are not.
    auto problem = [&](int group) -> QString {
        QVector<char> seen(count, 0);
        for (int id : model.nodes[group].lodIds) {
            if (!valid(id))
                return QString("names node %1, out of range").arg(id);
            QVector<int> stack{id};
            while (!stack.isEmpty()) {
                const int node = stack.takeLast();
                if (!valid(node))
                    continue;
                if (node == group)
                    return QString("names itself (node %1)").arg(id);
                if (ordinary[node])
                    return QString("names node %1 of the scene").arg(node);
                if (claimed[node])
                    return QString("names node %1 of another group").arg(node);
                if (seen[node])
                    return QString("reaches node %1 twice (a cycle)").arg(node);
                seen[node] = 1;
                for (int child : model.nodes[node].children)
                    stack.push_back(child);
            }
        }
        return {};
    };

    struct Visit {
        int node, parent, level, lastLevel;
    };
    QVector<Visit> stack;
    for (int i = starts.size() - 1; i >= 0; --i)
        stack.push_back({starts[i], -1, -1, 0});
    while (!stack.isEmpty()) {
        const Visit visit = stack.takeLast();
        if (!valid(visit.node) || layout.drawn[visit.node])
            continue;
        layout.drawn[visit.node] = 1;
        layout.order.push_back(visit.node);
        layout.level[visit.node] = visit.level;
        layout.lastLevel[visit.node] = visit.lastLevel;
        layout.parent[visit.node] = visit.parent;
        int childLevel = visit.level;
        int childLast = visit.lastLevel;
        const GltfNode &node = model.nodes[visit.node];
        if (!node.lodIds.isEmpty()) {
            const QString invalid = !lodUsed ? QString("MSFT_lod is not in extensionsUsed")
                    : visit.level >= 0 ? QString("is inside a level of another group")
                                       : problem(visit.node);
            if (invalid.isEmpty()) {
                const int last = node.lodIds.size();
                layout.level[visit.node] = childLevel = 0;
                layout.lastLevel[visit.node] = childLast = last;
                for (int j = last - 1; j >= 0; --j) {
                    mark(claimed, node.lodIds[j]);
                    stack.push_back({node.lodIds[j], visit.parent, j + 1, last});
                }
                if (layout.levels == 0) {
                    // The first group's coverages decide (Open Rails reads
                    // the scene's root), Open Rails' defaults where missing;
                    // above 0, which marks levels chosen by distance.
                    for (int i = 0; i <= last; ++i) {
                        const float fallback = i < 3 ? DefaultScreenCoverage[i] : 0.0f;
                        layout.coverage.push_back(std::max(node.screenCoverage.value(i, fallback), 1e-6f));
                    }
                }
                layout.levels = std::max(layout.levels, last + 1);
                while (layout.coverage.size() < layout.levels)
                    layout.coverage.push_back(1e-6f);
            } else {
                qWarning() << "glTF:" << pathid << "MSFT_lod of node" << visit.node << invalid
                           << "- drawn at full detail only";
            }
        }
        for (int c = node.children.size() - 1; c >= 0; --c)
            stack.push_back({node.children[c], visit.node, childLevel, childLast});
    }
    return layout;
}

// The external levels of a glTF shape, numbered as Open Rails numbers them:
// beside the entry "tree.gltf" (or "tree_LOD00.gltf", the same level 0) the
// files "tree_lod01.gltf", "tree_lod02.gltf"... with two digits, of the
// entry's format (.glb ones too, a TSRE extension). Their names are not
// referenced, so by TSRE's file name rules the part TSRE adds is lowercase
// (as an .sd beside its .s): the entry's stem as referenced, "_lod" and the
// number, and its extension in lowercase; no other spelling is looked for.
// Consecutive from 1: a missing number ends them. None for an entry that is
// itself a lower level ("tree_LOD01.gltf").
static QStringList externalLevelFiles(const QString &entry) {
    // The entry's own name is referenced: its suffix in any spelling.
    static const QRegularExpression levelSuffix("_LOD(\\d\\d)$", QRegularExpression::CaseInsensitiveOption);
    const QFileInfo info(ContentPath::normalize(entry));
    QString base = info.completeBaseName();
    const QRegularExpressionMatch own = levelSuffix.match(base);
    if (own.hasMatch()) {
        if (own.captured(1).toInt() != 0)
            return {};
        base.chop(own.capturedLength());
    }
    auto level = [&](int number) {
        return ContentPath::join(info.path(), QString("%1_lod%2.%3").arg(base)
                                 .arg(number, 2, 10, QLatin1Char('0')).arg(info.suffix().toLower()));
    };
    QStringList files;
    for (int number = 1; number < 100 && ContentPath::readable(level(number)); ++number)
        files.push_back(level(number));
    if (files.size() < 99 && ContentPath::readable(level(files.size() + 2)))
        qWarning() << "glTF:" << entry << "external level" << files.size() + 1
                   << "is missing: the levels after it are not loaded";
    return files;
}

static bool parseJsonFile(const QString& path, QByteArray& outBytes, QString& outError) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        outError = QString("glTF: file not found or unreadable: %1").arg(path);
        return false;
    }
    outBytes = file.readAll();
    if (outBytes.isEmpty()) {
        outError = QString("glTF: empty file: %1").arg(path);
        return false;
    }
    return true;
}

static bool parseGltfJson(const QByteArray& jsonBytes, QJsonObject& outRoot, QString& outError) {
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(jsonBytes, &err);
    if (err.error != QJsonParseError::NoError) {
        outError = QString("glTF JSON parse error at %1: %2").arg(err.offset).arg(err.errorString());
        return false;
    }
    if (!doc.isObject()) {
        outError = QString("glTF JSON root is not an object");
        return false;
    }
    outRoot = doc.object();
    return true;
}

static void parseModelFromRoot(const QJsonObject& root, GltfModel& model) {
    model.defaultScene = root.value("scene").toInt(0);
    for (const QJsonValue &name : root.value("extensionsUsed").toArray())
        model.extensionsUsed.push_back(name.toString());
    for (const QJsonValue &name : root.value("extensionsRequired").toArray())
        model.extensionsRequired.push_back(name.toString());

    const QJsonArray buffers = root.value("buffers").toArray();
    model.buffers.resize(buffers.size());
    for (int i = 0; i < buffers.size(); i++) {
        const QJsonObject o = buffers[i].toObject();
        model.buffers[i].byteLength = o.value("byteLength").toInteger(0);
        const QJsonObject extensions = o.value("extensions").toObject();
        for (const char *name : {"EXT_meshopt_compression", "KHR_meshopt_compression"})
            if (extensions.value(name).toObject().value("fallback").toBool(false))
                model.buffers[i].fallback = true;
    }

    const QJsonArray bufferViews = root.value("bufferViews").toArray();
    model.bufferViews.resize(bufferViews.size());
    for (int i = 0; i < bufferViews.size(); i++) {
        const QJsonObject o = bufferViews[i].toObject();
        model.bufferViews[i].buffer = o.value("buffer").toInt(0);
        model.bufferViews[i].byteOffset = o.value("byteOffset").toInt(0);
        model.bufferViews[i].byteLength = o.value("byteLength").toInt(0);
        model.bufferViews[i].byteStride = o.value("byteStride").toInt(0);
        const QJsonObject extensions = o.value("extensions").toObject();
        QJsonObject meshopt = extensions.value("EXT_meshopt_compression").toObject();
        if (meshopt.isEmpty())
            meshopt = extensions.value("KHR_meshopt_compression").toObject();
        if (!meshopt.isEmpty()) {
            GltfBufferView &view = model.bufferViews[i];
            view.meshoptBuffer = meshopt.value("buffer").toInt(-1);
            view.meshoptOffset = meshopt.value("byteOffset").toInteger(0);
            view.meshoptLength = meshopt.value("byteLength").toInteger(0);
            view.meshoptStride = meshopt.value("byteStride").toInt(0);
            view.meshoptCount = meshopt.value("count").toInt(0);
            view.meshoptMode = meshopt.value("mode").toString();
            view.meshoptFilter = meshopt.value("filter").toString("NONE");
        }
    }

    const QJsonArray accessors = root.value("accessors").toArray();
    model.accessors.resize(accessors.size());
    for (int i = 0; i < accessors.size(); i++) {
        const QJsonObject o = accessors[i].toObject();
        model.accessors[i].bufferView = o.value("bufferView").toInt(-1);
        model.accessors[i].byteOffset = o.value("byteOffset").toInt(0);
        model.accessors[i].componentType = o.value("componentType").toInt(0);
        model.accessors[i].count = o.value("count").toInt(0);
        model.accessors[i].type = o.value("type").toString();
        model.accessors[i].normalized = o.value("normalized").toBool(false);
        model.accessors[i].hasSparse = o.contains("sparse");
        if (o.contains("min")) {
            model.accessors[i].min = jsonFloatArray(o.value("min").toArray());
        }
        if (o.contains("max")) {
            model.accessors[i].max = jsonFloatArray(o.value("max").toArray());
        }
    }

    const QJsonArray images = root.value("images").toArray();
    model.images.resize(images.size());
    for (int i = 0; i < images.size(); i++) {
        const QJsonObject o = images[i].toObject();
        model.images[i].uri = o.value("uri").toString();
        model.images[i].bufferView = o.value("bufferView").toInt(-1);
        model.images[i].mimeType = o.value("mimeType").toString();
    }

    const QJsonArray textures = root.value("textures").toArray();
    model.textures.resize(textures.size());
    for (int i = 0; i < textures.size(); i++) {
        const QJsonObject o = textures[i].toObject();
        model.textures[i].source = o.value("source").toInt(-1);
        model.textures[i].sampler = o.value("sampler").toInt(-1);
    }

    const QJsonArray samplers = root.value("samplers").toArray();
    model.samplers.resize(samplers.size());
    for (int i = 0; i < samplers.size(); i++) {
        const QJsonObject o = samplers[i].toObject();
        model.samplers[i].wrapS = o.value("wrapS").toInt(10497);
        model.samplers[i].wrapT = o.value("wrapT").toInt(10497);
    }

    const QJsonArray materials = root.value("materials").toArray();
    model.materials.resize(materials.size());
    for (int i = 0; i < materials.size(); i++) {
        const QJsonObject o = materials[i].toObject();
        model.materials[i].name = o.value("name").toString();
        model.materials[i].alphaMode = o.value("alphaMode").toString("OPAQUE");
        model.materials[i].alphaCutoff = float(o.value("alphaCutoff").toDouble(0.5));
        model.materials[i].doubleSided = o.value("doubleSided").toBool(false);

        const QJsonObject pbr = o.value("pbrMetallicRoughness").toObject();
        if (pbr.contains("baseColorFactor")) {
            const QVector<float> factor = jsonFloatArray(pbr.value("baseColorFactor").toArray());
            if (factor.size() >= 4) {
                model.materials[i].baseColorFactor[0] = factor[0];
                model.materials[i].baseColorFactor[1] = factor[1];
                model.materials[i].baseColorFactor[2] = factor[2];
                model.materials[i].baseColorFactor[3] = factor[3];
            }
        }
        auto textureRef = [](const QJsonObject &info) {
            GltfTextureRef ref;
            ref.index = info.value("index").toInt(-1);
            ref.texCoord = info.value("texCoord").toInt(0);
            const QJsonObject transform = info.value("extensions").toObject()
                    .value("KHR_texture_transform").toObject();
            if (!transform.isEmpty()) {
                // Offset * rotation * scale, as the extension defines it.
                const QVector<float> offset = jsonFloatArray(transform.value("offset").toArray());
                const QVector<float> scale = jsonFloatArray(transform.value("scale").toArray());
                const float rotation = float(transform.value("rotation").toDouble(0.0));
                const float ox = offset.size() >= 2 ? offset[0] : 0.0f;
                const float oy = offset.size() >= 2 ? offset[1] : 0.0f;
                const float sx = scale.size() >= 2 ? scale[0] : 1.0f;
                const float sy = scale.size() >= 2 ? scale[1] : 1.0f;
                const float c = std::cos(rotation), s = std::sin(rotation);
                // Positive rotation turns the texture image clockwise, as in
                // TextureTransformTest.
                const float rows[6] = {c * sx, s * sy, ox, -s * sx, c * sy, oy};
                std::copy(rows, rows + 6, ref.transform);
                ref.texCoord = transform.value("texCoord").toInt(ref.texCoord);
            }
            return ref;
        };
        GltfMaterial &material = model.materials[i];
        material.baseColorTexture = textureRef(pbr.value("baseColorTexture").toObject());
        material.metallicFactor = float(pbr.value("metallicFactor").toDouble(1.0));
        material.roughnessFactor = float(pbr.value("roughnessFactor").toDouble(1.0));
        material.metallicRoughnessTexture = textureRef(pbr.value("metallicRoughnessTexture").toObject());
        const QJsonObject normal = o.value("normalTexture").toObject();
        material.normalTexture = textureRef(normal);
        material.normalScale = float(normal.value("scale").toDouble(1.0));
        const QJsonObject occlusion = o.value("occlusionTexture").toObject();
        material.occlusionTexture = textureRef(occlusion);
        material.occlusionStrength = float(occlusion.value("strength").toDouble(1.0));
        material.emissiveTexture = textureRef(o.value("emissiveTexture").toObject());
        const QVector<float> emissive = jsonFloatArray(o.value("emissiveFactor").toArray());
        const QJsonObject extensions = o.value("extensions").toObject();
        const float emissiveStrength = float(extensions.value("KHR_materials_emissive_strength")
                .toObject().value("emissiveStrength").toDouble(1.0));
        for (int c = 0; c < 3 && c < emissive.size(); ++c)
            material.emissiveFactor[c] = emissive[c] * emissiveStrength;
        material.unlit = extensions.contains("KHR_materials_unlit");
        const QJsonObject clearcoat = extensions.value("KHR_materials_clearcoat").toObject();
        material.clearcoatFactor = float(clearcoat.value("clearcoatFactor").toDouble(0.0));
        material.clearcoatRoughnessFactor = float(clearcoat.value("clearcoatRoughnessFactor").toDouble(0.0));
        material.clearcoatTexture = textureRef(clearcoat.value("clearcoatTexture").toObject());
        material.clearcoatRoughnessTexture = textureRef(clearcoat.value("clearcoatRoughnessTexture").toObject());
        const QJsonObject clearcoatNormal = clearcoat.value("clearcoatNormalTexture").toObject();
        material.clearcoatNormalTexture = textureRef(clearcoatNormal);
        material.clearcoatNormalScale = float(clearcoatNormal.value("scale").toDouble(1.0));
        const QJsonObject specular = extensions.value("KHR_materials_specular").toObject();
        material.specularFactor = float(specular.value("specularFactor").toDouble(1.0));
        material.specularTexture = textureRef(specular.value("specularTexture").toObject());
        const QVector<float> specularColor =
                jsonFloatArray(specular.value("specularColorFactor").toArray());
        for (int c = 0; c < 3 && c < specularColor.size(); ++c)
            material.specularColorFactor[c] = specularColor[c];
        material.specularColorTexture = textureRef(specular.value("specularColorTexture").toObject());
        material.ior = float(extensions.value("KHR_materials_ior").toObject()
                             .value("ior").toDouble(1.5));
        const QJsonObject transmission = extensions.value("KHR_materials_transmission").toObject();
        material.transmissionFactor = float(transmission.value("transmissionFactor").toDouble(0.0));
        material.transmissionTexture = textureRef(transmission.value("transmissionTexture").toObject());
        const QJsonObject diffuse = extensions.value("KHR_materials_diffuse_transmission").toObject();
        material.diffuseTransmissionFactor = float(diffuse.value("diffuseTransmissionFactor").toDouble(0.0));
        material.diffuseTransmissionTexture = textureRef(diffuse.value("diffuseTransmissionTexture").toObject());
        const QVector<float> diffuseColor = jsonFloatArray(diffuse.value("diffuseTransmissionColorFactor").toArray());
        for (int c = 0; c < 3 && c < diffuseColor.size(); ++c)
            material.diffuseTransmissionColorFactor[c] = diffuseColor[c];
        material.diffuseTransmissionColorTexture = textureRef(diffuse.value("diffuseTransmissionColorTexture").toObject());
        const QJsonObject volume = extensions.value("KHR_materials_volume").toObject();
        material.thicknessFactor = float(volume.value("thicknessFactor").toDouble(0.0));
        material.thicknessTexture = textureRef(volume.value("thicknessTexture").toObject());
        // Absent means light is never absorbed.
        material.attenuationDistance = float(volume.value("attenuationDistance").toDouble(0.0));
        const QVector<float> attenuation = jsonFloatArray(volume.value("attenuationColor").toArray());
        for (int c = 0; c < 3 && c < attenuation.size(); ++c)
            material.attenuationColor[c] = attenuation[c];
    }

    const QJsonArray meshes = root.value("meshes").toArray();
    model.meshes.resize(meshes.size());
    for (int i = 0; i < meshes.size(); i++) {
        const QJsonObject o = meshes[i].toObject();
        model.meshes[i].name = o.value("name").toString();

        const QJsonArray prims = o.value("primitives").toArray();
        for (int p = 0; p < prims.size(); p++) {
            const QJsonObject po = prims[p].toObject();
            GltfPrimitive prim;
            prim.indices = po.value("indices").toInt(-1);
            prim.material = po.value("material").toInt(-1);
            prim.mode = po.value("mode").toInt(4);

            const QJsonObject attrs = po.value("attributes").toObject();
            prim.position = attrs.value("POSITION").toInt(-1);
            prim.normal = attrs.value("NORMAL").toInt(-1);
            prim.texcoord0 = attrs.value("TEXCOORD_0").toInt(-1);
            prim.texcoord1 = attrs.value("TEXCOORD_1").toInt(-1);
            prim.tangent = attrs.value("TANGENT").toInt(-1);
            prim.color0 = attrs.value("COLOR_0").toInt(-1);
            prim.joints0 = attrs.value("JOINTS_0").toInt(-1);
            prim.weights0 = attrs.value("WEIGHTS_0").toInt(-1);
            prim.joints1 = attrs.value("JOINTS_1").toInt(-1);

            model.meshes[i].primitives.push_back(prim);
        }
    }

    const QJsonArray nodes = root.value("nodes").toArray();
    model.nodes.resize(nodes.size());
    for (int i = 0; i < nodes.size(); i++) {
        const QJsonObject o = nodes[i].toObject();
        model.nodes[i].name = o.value("name").toString();
        model.nodes[i].mesh = o.value("mesh").toInt(-1);
        model.nodes[i].skin = o.value("skin").toInt(-1);
        model.nodes[i].light = o.value("extensions").toObject().value("KHR_lights_punctual")
                .toObject().value("light").toInt(-1);
        model.nodes[i].children = jsonIntArray(o.value("children").toArray());
        if (o.contains("matrix")) model.nodes[i].matrix = jsonFloatArray(o.value("matrix").toArray());
        if (o.contains("translation")) model.nodes[i].translation = jsonFloatArray(o.value("translation").toArray());
        if (o.contains("rotation")) model.nodes[i].rotation = jsonFloatArray(o.value("rotation").toArray());
        if (o.contains("scale")) model.nodes[i].scale = jsonFloatArray(o.value("scale").toArray());
        model.nodes[i].lodIds = jsonIntArray(o.value("extensions").toObject().value("MSFT_lod")
                .toObject().value("ids").toArray());
        model.nodes[i].screenCoverage = jsonFloatArray(o.value("extras").toObject()
                .value("MSFT_screencoverage").toArray());
    }

    const QJsonArray lights = root.value("extensions").toObject().value("KHR_lights_punctual")
            .toObject().value("lights").toArray();
    model.lights.resize(lights.size());
    for (int i = 0; i < lights.size(); i++) {
        const QJsonObject o = lights[i].toObject();
        GltfLight &light = model.lights[i];
        const QString type = o.value("type").toString();
        const QJsonObject extras = o.value("extras").toObject();
        light.bindName = extras.value("OPENRAILS_light_name").toString();
        light.name = light.bindName.isEmpty() ? o.value("name").toString() : light.bindName;
        light.on = extras.value("TSRE_on").toBool(true);
        // A road car's light by either name (task traffic 01).
        light.carRole = ShapeLights::carRole(light.bindName);
        if (light.carRole == ShapeLights::CarRole::None)
            light.carRole = ShapeLights::carRole(o.value("name").toString());
        light.viewDistance = std::max(0.0f, float(extras.value("TSRE_viewDistance").toDouble(0.0)));
        ShapeLights::readShadows(extras.value("TSRE_shadows").toString(), light.shadows);
        const QVector<float> ambient = jsonFloatArray(extras.value("TSRE_ambient").toArray());
        if (ambient.size() >= 2 && ambient[0] > 0.0f && ambient[1] > 0.0f) {
            light.ambient = ambient[0];
            light.ambientRange = ambient[1];
        }
        const QVector<float> ambientColor = jsonFloatArray(extras.value("TSRE_ambientColor").toArray());
        light.ambientColored = ambientColor.size() >= 3;
        for (int c = 0; c < 3 && c < ambientColor.size(); ++c)
            light.ambientColor[c] = std::max(0.0f, ambientColor[c]);
        light.spot = type == "spot";
        light.supported = type == "point" || type == "spot";
        const QVector<float> color = jsonFloatArray(o.value("color").toArray());
        for (int c = 0; c < 3 && c < color.size(); ++c)
            light.color[c] = color[c];
        light.intensity = float(o.value("intensity").toDouble(1.0));
        light.range = float(o.value("range").toDouble(0.0));
        const QJsonObject spot = o.value("spot").toObject();
        light.innerCone = float(spot.value("innerConeAngle").toDouble(0.0));
        light.outerCone = float(spot.value("outerConeAngle").toDouble(M_PI / 4.0));
    }

    const QJsonArray skins = root.value("skins").toArray();
    model.skins.resize(skins.size());
    for (int i = 0; i < skins.size(); i++) {
        const QJsonObject o = skins[i].toObject();
        model.skins[i].name = o.value("name").toString();
        model.skins[i].joints = jsonIntArray(o.value("joints").toArray());
        model.skins[i].inverseBindMatrices = o.value("inverseBindMatrices").toInt(-1);
    }

    const QJsonArray animations = root.value("animations").toArray();
    model.animations.resize(animations.size());
    for (int i = 0; i < animations.size(); i++) {
        const QJsonObject o = animations[i].toObject();
        GltfAnimation &animation = model.animations[i];
        animation.name = o.value("name").toString();
        const QJsonObject extras = o.value("extras").toObject();
        animation.use = extras.value("TSRE_use").toString();
        animation.weight = std::max(0.0f, float(extras.value("TSRE_weight").toDouble(1.0)));
        animation.brisk = std::max(0.0f, float(extras.value("TSRE_brisk").toDouble(0.0)));
        for (const QJsonValue &value : o.value("samplers").toArray()) {
            const QJsonObject so = value.toObject();
            GltfAnimationSampler sampler;
            sampler.input = so.value("input").toInt(-1);
            sampler.output = so.value("output").toInt(-1);
            sampler.interpolation = so.value("interpolation").toString("LINEAR");
            animation.samplers.push_back(sampler);
        }
        for (const QJsonValue &value : o.value("channels").toArray()) {
            const QJsonObject co = value.toObject();
            GltfAnimationChannel channel;
            channel.sampler = co.value("sampler").toInt(-1);
            const QJsonObject target = co.value("target").toObject();
            channel.node = target.value("node").toInt(-1);
            channel.path = target.value("path").toString();
            animation.channels.push_back(channel);
        }
    }

    const QJsonArray scenes = root.value("scenes").toArray();
    model.scenes.resize(scenes.size());
    for (int i = 0; i < scenes.size(); i++) {
        const QJsonObject o = scenes[i].toObject();
        model.scenes[i].nodes = jsonIntArray(o.value("nodes").toArray());
        model.scenes[i].distanceLevelExtension = o.value("extras").toObject().value("TSRE_distanceLevelExtension").toString();
        model.scenes[i].lightSchedule = o.value("extras").toObject().value("TSRE_lightSchedule").toString();
        model.scenes[i].walk = o.value("extras").toObject().value("TSRE_walk").toString();
    }
}

static bool accessorMinMaxVec3(const GltfModel& model, int accessorIndex, float outMin[3], float outMax[3], QString& outError) {
    if (accessorIndex < 0 || accessorIndex >= model.accessors.size()) {
        outError = QString("Invalid accessor index for POSITION");
        return false;
    }
    const GltfAccessor& accessor = model.accessors[accessorIndex];
    if (componentCountForType(accessor.type) != 3 || accessor.count <= 0) {
        outError = QString("POSITION accessor must be VEC3 with count > 0");
        return false;
    }
    if (!positionComponentType(accessor.componentType)) {
        outError = QString("POSITION accessor must be FLOAT, or BYTE or SHORT, signed or unsigned "
                           "(KHR_mesh_quantization), not component type %1").arg(accessor.componentType);
        return false;
    }

    // Integer bounds are codes: decoded as the data is (task shapes 23).
    if (accessor.min.size() >= 3 && accessor.max.size() >= 3) {
        for (int c = 0; c < 3; ++c) {
            outMin[c] = decodeBoundValue(accessor.min[c], accessor.componentType, accessor.normalized);
            outMax[c] = decodeBoundValue(accessor.max[c], accessor.componentType, accessor.normalized);
        }
        return true;
    }

    AccessorView view;
    if (!makeAccessorView(model, accessorIndex, view, outError)) {
        return false;
    }

    outMin[0] = outMin[1] = outMin[2] = 1e30f;
    outMax[0] = outMax[1] = outMax[2] = -1e30f;

    for (int i = 0; i < view.count; i++) {
        float p[3] = {0.0f, 0.0f, 0.0f};
        readAttribute(view, unsigned(i), 3, p, false);
        for (int c = 0; c < 3; ++c) {
            outMin[c] = std::min(outMin[c], p[c]);
            outMax[c] = std::max(outMax[c], p[c]);
        }
    }

    return true;
}

static QVector<unsigned int> readIndices(const GltfModel& model, int accessorIndex, QString& outError) {
    QVector<unsigned int> out;
    if (accessorIndex < 0) {
        return out;
    }

    AccessorView view;
    if (!makeAccessorView(model, accessorIndex, view, outError)) {
        return out;
    }

    if (view.componentCount != 1) {
        outError = QString("Indices accessor must be SCALAR");
        return out;
    }

    if (view.componentType != 5121 && view.componentType != 5123 && view.componentType != 5125) {
        outError = QString("Indices accessor has unsupported componentType");
        return out;
    }

    out.resize(view.count);
    for (int i = 0; i < view.count; i++) {
        out[i] = readComponentAsUInt(view.data + i * view.stride, view.componentType);
    }
    return out;
}

// A node's rest transform as translation, rotation and scale; a matrix is
// decomposed (a negative determinant becomes a negative x scale).
static void restOf(const GltfNode &node, SkeletalAnimation::Node &out) {
    if (node.matrix.size() != 16) {
        for (int c = 0; c < 3 && c < node.translation.size(); ++c)
            out.translation[c] = node.translation[c];
        for (int c = 0; c < 4 && c < node.rotation.size(); ++c)
            out.rotation[c] = node.rotation[c];
        for (int c = 0; c < 3 && c < node.scale.size(); ++c)
            out.scale[c] = node.scale[c];
        return;
    }
    const float *m = node.matrix.constData();
    float columns[3][3];
    for (int c = 0; c < 3; ++c) {
        const float length = std::sqrt(m[c * 4] * m[c * 4] + m[c * 4 + 1] * m[c * 4 + 1] + m[c * 4 + 2] * m[c * 4 + 2]);
        out.scale[c] = length;
        for (int r = 0; r < 3; ++r)
            columns[c][r] = length > 0.0f ? m[c * 4 + r] / length : (r == c ? 1.0f : 0.0f);
    }
    if (turnsInsideOut(m)) {
        out.scale[0] = -out.scale[0];
        for (int r = 0; r < 3; ++r)
            columns[0][r] = -columns[0][r];
    }
    for (int c = 0; c < 3; ++c)
        out.translation[c] = m[12 + c];
    // The rotation matrix (columns) as a quaternion.
    const float m00 = columns[0][0], m11 = columns[1][1], m22 = columns[2][2];
    const float trace = m00 + m11 + m22;
    float q[4];
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q[3] = 0.25f * s;
        q[0] = (columns[1][2] - columns[2][1]) / s;
        q[1] = (columns[2][0] - columns[0][2]) / s;
        q[2] = (columns[0][1] - columns[1][0]) / s;
    } else if (m00 > m11 && m00 > m22) {
        const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q[3] = (columns[1][2] - columns[2][1]) / s;
        q[0] = 0.25f * s;
        q[1] = (columns[1][0] + columns[0][1]) / s;
        q[2] = (columns[2][0] + columns[0][2]) / s;
    } else if (m11 > m22) {
        const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q[3] = (columns[2][0] - columns[0][2]) / s;
        q[0] = (columns[1][0] + columns[0][1]) / s;
        q[1] = 0.25f * s;
        q[2] = (columns[2][1] + columns[1][2]) / s;
    } else {
        const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q[3] = (columns[0][1] - columns[1][0]) / s;
        q[0] = (columns[2][0] + columns[0][2]) / s;
        q[1] = (columns[2][1] + columns[1][2]) / s;
        q[2] = 0.25f * s;
    }
    std::copy(q, q + 4, out.rotation);
}

// Where an affine matrix (column major) takes a point to the origin: its
// inverse's translation, -R^-1 t (a joint's bind position from its inverse
// bind matrix).
static void affineInverseOrigin(const float *m, float out[3]) {
    const float a = m[0], b = m[4], c = m[8], d = m[1], e = m[5], f = m[9], g = m[2], h = m[6], i = m[10];
    const float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (std::abs(det) < 1e-20f) {
        out[0] = out[1] = out[2] = 0.0f;
        return;
    }
    // The inverse of the 3x3 (rows a b c / d e f / g h i), by cofactors.
    const float inv[9] = {(e * i - f * h) / det, (c * h - b * i) / det, (b * f - c * e) / det,
                          (f * g - d * i) / det, (a * i - c * g) / det, (c * d - a * f) / det,
                          (d * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d) / det};
    const float t[3] = {m[12], m[13], m[14]};
    for (int r = 0; r < 3; ++r)
        out[r] = -(inv[r * 3] * t[0] + inv[r * 3 + 1] * t[1] + inv[r * 3 + 2] * t[2]);
}

// An accessor's values as floats, `components` a key (integers normalized,
// as glTF allows for rotations); false when it cannot be read.
static bool readFloats(const GltfModel &model, int accessor, int components, std::vector<float> &out,
                       QString &error) {
    AccessorView view;
    if (!makeAccessorView(model, accessor, view, error))
        return false;
    if (view.componentCount != components) {
        error = QString("accessor %1 has %2 components, %3 wanted").arg(accessor).arg(view.componentCount).arg(components);
        return false;
    }
    const int size = componentByteSize(view.componentType);
    const bool normalized = view.normalized || view.componentType != 5126;
    out.resize(size_t(view.count) * size_t(components));
    for (int i = 0; i < view.count; ++i) {
        const char *p = view.data + i * view.stride;
        for (int c = 0; c < components; ++c)
            out[size_t(i) * size_t(components) + size_t(c)] = readComponentAsFloat(p + c * size, view.componentType, normalized);
    }
    return true;
}

// The file's skeleton and clips (task humans 02), when it has animations or
// skins; null otherwise. `parents`: each node's parent in the drawn
// hierarchy (MSFT_lod's stand-ins under their group's parent).
static std::shared_ptr<SkeletalAnimation> buildRig(const GltfModel &model, const QVector<int> &parents,
                                                  const QString &pathid) {
    if (model.animations.isEmpty() && model.skins.isEmpty())
        return nullptr;
    QVector<SkeletalAnimation::Node> nodes(model.nodes.size());
    for (int i = 0; i < model.nodes.size(); ++i) {
        nodes[i].name = model.nodes[i].name;
        nodes[i].parent = i < parents.size() ? parents[i] : -1;
        restOf(model.nodes[i], nodes[i]);
    }
    QVector<SkeletalAnimation::ClipSource> clips;
    for (int a = 0; a < model.animations.size(); ++a) {
        const GltfAnimation &animation = model.animations[a];
        SkeletalAnimation::ClipSource clip;
        clip.name = animation.name.isEmpty() ? QString("animation %1").arg(a) : animation.name;
        clip.use = animation.use;
        clip.weight = animation.weight;
        clip.brisk = animation.brisk;
        for (const GltfAnimationChannel &source : animation.channels) {
            using Channel = SkeletalAnimation::Channel;
            Channel channel;
            if (source.path == "translation")
                channel.path = Channel::Path::Translation;
            else if (source.path == "rotation")
                channel.path = Channel::Path::Rotation;
            else if (source.path == "scale")
                channel.path = Channel::Path::Scale;
            else {
                if (source.path == "weights")
                    qWarning() << "glTF:" << pathid << "clip" << clip.name << "morph target weights are not played";
                continue;
            }
            if (source.sampler < 0 || source.sampler >= animation.samplers.size()) {
                qWarning() << "glTF:" << pathid << "clip" << clip.name << "a channel's sampler does not exist";
                continue;
            }
            const GltfAnimationSampler &sampler = animation.samplers[source.sampler];
            channel.node = source.node;
            channel.interpolation = sampler.interpolation == "STEP" ? Channel::Interpolation::Step
                    : sampler.interpolation == "CUBICSPLINE" ? Channel::Interpolation::CubicSpline
                    : Channel::Interpolation::Linear;
            QString error;
            const int components = channel.path == Channel::Path::Rotation ? 4 : 3;
            if (!readFloats(model, sampler.input, 1, channel.times, error)
                    || !readFloats(model, sampler.output, components, channel.values, error)) {
                qWarning() << "glTF:" << pathid << "clip" << clip.name << "keys not read:" << error;
                continue;
            }
            clip.channels.push_back(std::move(channel));
        }
        clips.push_back(std::move(clip));
    }
    QVector<SkeletalAnimation::Skin> skins;
    for (int s = 0; s < model.skins.size(); ++s) {
        SkeletalAnimation::Skin skin;
        skin.joints = model.skins[s].joints;
        if (model.skins[s].inverseBindMatrices >= 0) {
            QString error;
            std::vector<float> matrices;
            if (readFloats(model, model.skins[s].inverseBindMatrices, 16, matrices, error)
                    && matrices.size() >= size_t(skin.joints.size()) * 16)
                skin.inverseBind = std::move(matrices);
            else
                qWarning() << "glTF:" << pathid << "skin" << s << "inverse bind matrices not read, identity:" << error;
        }
        // Absent: identity, as the glTF specification says.
        if (skin.inverseBind.empty()) {
            skin.inverseBind.assign(size_t(skin.joints.size()) * 16, 0.0f);
            for (int k = 0; k < skin.joints.size(); ++k)
                for (int d = 0; d < 4; ++d)
                    skin.inverseBind[size_t(k) * 16 + size_t(d) * 5] = 1.0f;
        }
        skins.push_back(std::move(skin));
    }
    auto rig = std::make_shared<SkeletalAnimation>();
    QString error;
    QStringList warnings;
    if (!rig->build(nodes, clips, skins, error, warnings)) {
        qWarning() << "glTF:" << pathid << "not animated:" << error;
        return nullptr;
    }
    for (const QString &warning : warnings)
        qWarning() << "glTF:" << pathid << warning;
    return rig;
}

} // namespace

GltfShape::GltfShape(QString pathid, QString name, QString texPath) {
    this->pathid = normalizePathId(pathid);
    this->name = name;
    this->texPath = normalizePathId(texPath);
    this->isinit = 1;
    this->loaded = 0;
    state.push_back(State());
}

GltfShape::~GltfShape() {
    ShapeLoader::cancel(this);
    for (PendingTexture &texture : pendingTextures)
        delete texture.embedded;
    cleanupRenderItems();
    cleanupGpu();
    cleanupNodeMatrices();
}

bool GltfShape::getBoxPoints(QVector<float>& points) {
    if (!isLoaded()) {
        return false;
    }

    for (int i = 0; i < 2; i++) {
        for (int j = 4; j < 6; j++) {
            points.push_back(bound[i]);
            points.push_back(bound[2]);
            points.push_back(bound[j]);
            points.push_back(bound[i]);
            points.push_back(bound[3]);
            points.push_back(bound[j]);
        }
    }

    for (int i = 0; i < 2; i++) {
        for (int j = 2; j < 4; j++) {
            points.push_back(bound[i]);
            points.push_back(bound[j]);
            points.push_back(bound[4]);
            points.push_back(bound[i]);
            points.push_back(bound[j]);
            points.push_back(bound[5]);
        }
    }

    for (int i = 4; i < 6; i++) {
        for (int j = 2; j < 4; j++) {
            points.push_back(bound[0]);
            points.push_back(bound[j]);
            points.push_back(bound[i]);
            points.push_back(bound[1]);
            points.push_back(bound[j]);
            points.push_back(bound[i]);
        }
    }

    return true;
}

void GltfShape::load() {
    if (!parseAndBuild()) {
        loaded = 2;
        return;
    }
    loaded = 1;
    requiresUpdate = true;
}

ComplexShape *GltfShape::detachedCopy() const {
    auto *copy = new GltfShape(pathid, name, texPath);
    copy->deferTextures = true;
    copy->keepSkinned = keepSkinned;
    return copy;
}

bool GltfShape::cpuTriangleParts(const QString &path, const QString &texPath, std::vector<TrianglePart> &parts) {
    parts.clear();
    GltfShape shape(path, QFileInfo(path).fileName(), texPath);
    shape.deferTextures = true;
    shape.cpuTriangles = true;
    shape.discoverLevels = false;
    if (!shape.parseAndBuild())
        return false;
    parts = std::move(shape.cpuParts);
    // Trees and bushes (task renderer 37): a file with an impostor.
    if (ContentPath::readable(Impostor::besideShape(path)))
        for (TrianglePart &part : parts)
            part.vegetation = true;
    return true;
}

bool GltfShape::readTriangles(const QString &path, const QString &texPath, std::vector<float> &triangles,
                              QString *walk) {
    GltfShape shape(path, QFileInfo(path).fileName(), texPath);
    shape.deferTextures = true;
    shape.cpuTriangles = true;
    // The file alone: level 0 is in it.
    shape.discoverLevels = false;
    if (!shape.parseAndBuild())
        return false;
    triangles = std::move(shape.cpuTriangleData);
    if (walk != nullptr)
        *walk = shape.walkRole;
    return true;
}

bool GltfShape::readPrimitives(const QString &path, const QString &texPath, std::vector<CpuPrimitive> &primitives) {
    primitives.clear();
    GltfShape shape(path, QFileInfo(path).fileName(), texPath);
    shape.deferTextures = true;
    shape.cpuTriangles = true;
    shape.cpuVertices = true;
    shape.discoverLevels = false;
    if (!shape.parseAndBuild())
        return false;
    primitives = std::move(shape.cpuPrimitiveData);
    return true;
}

bool GltfShape::setLoadOptions(const ShapeLoadOptions &options) {
    keepSkinned = options.value(QString::fromLatin1(ShapeLoadOption::SkinnedTriangles)).toBool();
    return true;
}

void GltfShape::loadDetached() {
    loaded = parseAndBuild() ? 1 : 2;
}

void GltfShape::adopt(ComplexShape &copy) {
    auto *o = dynamic_cast<GltfShape *>(&copy);
    if (o == nullptr || loaded != 0)
        return;
    if (o->loaded != 1) {
        loaded = 2;
        return;
    }
    QVector<int> ids;
    ids.reserve(o->pendingTextures.size());
    for (PendingTexture &texture : o->pendingTextures) {
        ids.push_back(texture.embedded != nullptr ? TexLib::addTex(texture.embedded)
                                                  : TexLib::addTex(texture.path));
        texture.embedded = nullptr;
    }
    auto resolve = [&ids](int &id) {
        if (id < PendingTextureBase)
            return false;
        const int index = id - PendingTextureBase;
        id = index < ids.size() ? ids[index] : -1;
        return true;
    };
    for (MeshGpu *mesh : o->meshes)
        for (MeshPrimitiveGpu *prim : mesh->primitives) {
            if (resolve(prim->material.texId))
                prim->material.hasTexture = prim->material.texId >= 0;
            for (int &texture : prim->material.pbr.textures)
                resolve(texture);
        }
    cleanupRenderItems();
    cleanupGpu();
    cleanupNodeMatrices();
    std::swap(meshes, o->meshes);
    std::swap(drawUnits, o->drawUnits);
    std::swap(nodeWorldMatrices, o->nodeWorldMatrices);
    std::swap(rig, o->rig);
    std::swap(bakeSource, o->bakeSource);
    std::swap(nodeNames, o->nodeNames);
    std::swap(nodeParents, o->nodeParents);
    std::swap(loadStats, o->loadStats);
    std::swap(shapeLights, o->shapeLights);
    std::swap(extension, o->extension);
    std::swap(lodLevels, o->lodLevels);
    std::swap(lodCoverage, o->lodCoverage);
    std::swap(impostorLevel, o->impostorLevel);
    std::swap(impostorDirections, o->impostorDirections);
    std::swap(size, o->size);
    std::swap(bound, o->bound);
    loaded = 1;
    requiresUpdate = true;
}

int GltfShape::addTexture(const QString &path, Texture *embedded) {
    if (!deferTextures)
        return embedded != nullptr ? TexLib::addTex(embedded) : TexLib::addTex(path);
    pendingTextures.push_back({path, embedded});
    return PendingTextureBase + int(pendingTextures.size()) - 1;
}

void GltfShape::reload() {
    ShapeLoader::cancel(this);
    // Its texture files that failed to load are tried again (TexLib
    // remembers a failure until a reload).
    for (MeshGpu *mesh : meshes)
        for (MeshPrimitiveGpu *prim : mesh->primitives) {
            if (prim->material.texId >= 0)
                TexLib::retryIfFailed(prim->material.texId);
            for (int texture : prim->material.pbr.textures)
                if (texture >= 0)
                    TexLib::retryIfFailed(texture);
        }
    invalidateRenderState(true);
    cleanupGpu();
    cleanupNodeMatrices();
    loaded = 0;
    forgetReports(getPathId());
}

unsigned int GltfShape::newState() {
    state.push_back(State());
    return state.size() - 1;
}

// A state's animation (task humans 02): what it plays, its pose, and its
// copies of each level's packets pointing at the pose (made again when the
// shared set is).
struct GltfShape::StateAnimation {
    std::shared_ptr<SkeletalAnimation::Pose> pose;
    std::vector<SkeletalAnimation::Play> plays;
    bool dirty = true;
    struct Pool {
        QVector<RenderItem *> items;
        // The shared set's build these copy (renderItemsBuilt).
        unsigned int built = 0;
    };
    QHash<unsigned int, Pool> pools;
};

int GltfShape::clipCount() const {
    return loaded == 1 && rig ? rig->clipCount() : 0;
}

QString GltfShape::clipName(int clip) const {
    return loaded == 1 && rig ? rig->clipName(clip) : QString();
}

QString GltfShape::clipUse(int clip) const {
    return loaded == 1 && rig ? rig->clipUse(clip) : QString();
}

float GltfShape::clipWeight(int clip) const {
    return loaded == 1 && rig ? rig->clipWeight(clip) : 1.0f;
}

float GltfShape::clipBrisk(int clip) const {
    return loaded == 1 && rig ? rig->clipBrisk(clip) : 0.0f;
}

float GltfShape::clipDuration(int clip) const {
    return loaded == 1 && rig ? rig->clipDuration(clip) : 0.0f;
}

GltfShape::StateAnimation &GltfShape::animationOf(unsigned int stateId) {
    std::shared_ptr<StateAnimation> &animation = state[stateId].animation;
    if (!animation)
        animation = std::make_shared<StateAnimation>();
    return *animation;
}

void GltfShape::setClips(unsigned int stateId, const ClipPlay *plays, int count) {
    if (stateId >= (unsigned int)state.size())
        return;
    StateAnimation &a = animationOf(stateId);
    a.plays.clear();
    for (int i = 0; i < count; ++i)
        a.plays.push_back({plays[i].clip, plays[i].time, plays[i].weight});
    a.dirty = true;
}

void GltfShape::updatePose(unsigned int stateId) {
    if (!rig || loaded != 1 || stateId >= (unsigned int)state.size())
        return;
    StateAnimation &a = animationOf(stateId);
    if (!a.pose)
        a.pose = rig->newPose();
    rig->evaluate(*a.pose, a.plays.data(), int(a.plays.size()));
    a.dirty = false;
}

int GltfShape::addClipsFrom(const GltfShape &other, const QString &suffix) {
    if (!rig || !other.rig || loaded != 1)
        return 0;
    QStringList warnings;
    const int added = rig->addClips(*other.rig, suffix, warnings);
    for (const QString &warning : warnings)
        qWarning() << "glTF:" << pathid << "clips from" << other.getPathId() << warning;
    return added;
}

const float *GltfShape::poseNodeMatrix(unsigned int stateId, int node) const {
    if (!rig || stateId >= (unsigned int)state.size() || !state[stateId].animation || !state[stateId].animation->pose)
        return nullptr;
    return rig->nodeMatrix(*state[stateId].animation->pose, node);
}

const float *GltfShape::poseJointRows(unsigned int stateId, int skin) const {
    if (!rig || stateId >= (unsigned int)state.size() || !state[stateId].animation || !state[stateId].animation->pose)
        return nullptr;
    return rig->jointRows(*state[stateId].animation->pose, skin);
}

void GltfShape::releaseAnimation(State &s) {
    if (!s.animation)
        return;
    for (auto it = s.animation->pools.begin(); it != s.animation->pools.end(); ++it)
        retireRenderItems(it.value().items);
    s.animation.reset();
}

void GltfShape::releaseState(unsigned int stateId) {
    drawnLights.resetState(stateId);
    if (stateId < (unsigned int)state.size())
        releaseAnimation(state[stateId]);
}

QVector<RenderItem *> &GltfShape::statePackets(unsigned int stateId, unsigned int key,
                                              const QVector<RenderItem *> &shared) {
    StateAnimation &a = animationOf(stateId);
    if (a.dirty || !a.pose)
        updatePose(stateId);
    StateAnimation::Pool &pool = a.pools[key];
    const unsigned int built = renderItemsBuilt.value(key);
    if (pool.built != built || pool.items.size() != shared.size()) {
        retireRenderItems(pool.items);
        pool.built = built;
        for (RenderItem *item : shared)
            pool.items.push_back(new RenderItem(*item));
    }
    static float identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const QVector<int> units = renderItemUnits.value(key);
    for (int k = 0; k < pool.items.size() && k < units.size(); ++k) {
        RenderItem *own = pool.items[k];
        const DrawUnit &unit = drawUnits[units[k]];
        const MeshPrimitiveGpu *prim = meshes[unit.meshIndex]->primitives[unit.primitiveIndex];
        const bool skinned = unit.skin >= 0 && unit.skin < rig->skinCount()
                && rig->jointCount(unit.skin) <= RenderItem::Skin::MaxJoints;
        if (skinned) {
            // In the skeleton's space: its joints move it.
            own->msMatrix = identity;
            own->material.mirrored = false;
            own->skin.rows = rig->jointRows(*a.pose, unit.skin);
            own->skin.joints = rig->jointCount(unit.skin);
            // Around its joints as posed, widened by the farthest any vertex
            // lies from a joint moving it.
            const QVector<int> &joints = rig->skin(unit.skin).joints;
            float low[3] = {1e30f, 1e30f, 1e30f}, high[3] = {-1e30f, -1e30f, -1e30f};
            for (int joint : joints) {
                const float *m = rig->nodeMatrix(*a.pose, joint);
                if (m == nullptr)
                    continue;
                for (int c = 0; c < 3; ++c) {
                    low[c] = std::min(low[c], m[12 + c]);
                    high[c] = std::max(high[c], m[12 + c]);
                }
            }
            if (low[0] <= high[0]) {
                float center[3], radius = 0.0f;
                for (int c = 0; c < 3; ++c) {
                    center[c] = 0.5f * (low[c] + high[c]);
                    radius += (high[c] - center[c]) * (high[c] - center[c]);
                }
                own->setBounds(center, std::sqrt(radius) + prim->skinMargins.value(unit.skin), nullptr);
            }
        } else {
            const float *m = rig->nodeMatrix(*a.pose, unit.nodeIndex);
            // The pose's matrix; the renderer only reads it.
            own->msMatrix = m != nullptr ? const_cast<float *>(m) : nodeWorldMatrices[unit.nodeIndex];
            own->material.mirrored = turnsInsideOut(own->msMatrix);
            own->skin = RenderItem::Skin();
            own->setBounds(prim->boundCenter, prim->boundRadius, own->msMatrix);
        }
    }
    return pool.items;
}

void GltfShape::setAnimated(unsigned int stateId, bool animated) {
    if(stateId >= (unsigned int)state.size())
        return;
    state[stateId].animated = animated;
}

void GltfShape::setCurrentDistanceLevel(unsigned int stateId, int level) {
    if (stateId >= (unsigned int)state.size())
        return;
    state[stateId].level = level >= 0 && level < lodLevels ? level : 0;
}

int GltfShape::distanceLevelCount() const {
    return loaded == 1 && lodLevels > 1 ? lodLevels : 0;
}

float GltfShape::distanceLevelCoverage(int level) const {
    return level >= 0 && level < lodCoverage.size() ? lodCoverage[level] : 0.0f;
}

void GltfShape::setCameraDirection(unsigned int stateId, const float direction[3]) {
    if (impostorLevel < 0 || stateId >= (unsigned int)state.size())
        return;
    // The frame captured nearest to the view; the first of equals.
    int best = 0;
    float bestDot = -2.0f;
    for (int i = 0; i * 3 + 2 < impostorDirections.size(); ++i) {
        const float *d = impostorDirections.constData() + i * 3;
        const float dot = d[0] * direction[0] + d[1] * direction[1] + d[2] * direction[2];
        if (dot > bestDot) {
            bestDot = dot;
            best = i;
        }
    }
    state[stateId].frame = best;
}

int GltfShape::shadowFloorLevel() const {
    return loaded == 1 && impostorLevel > 0 ? impostorLevel - 1 : -1;
}

void GltfShape::setShadowDistanceLevel(unsigned int stateId, int level) {
    if (stateId >= (unsigned int)state.size())
        return;
    // A mesh level: under the impostor, which faces the camera, where the
    // shape has one; any where it has none (people, whose impostors the
    // crowd bakes on its own: humans roadmap, 2026-11-13).
    const int meshLevels = impostorLevel >= 0 ? impostorLevel : lodLevels;
    state[stateId].shadowLevel = level >= 0 && level < meshLevels ? level : -1;
}

void GltfShape::updateSim(float deltaTime, unsigned int stateId) {
    (void)deltaTime;
    (void)stateId;
}

void GltfShape::pushRenderItem(RenderQueue &queue) {
    pushRenderItem(queue, 0, 0);
}

void GltfShape::pushRenderItem(RenderQueue &queue, quint32 selectionId, unsigned int stateId) {
    if (isinit != 1 || loaded == 2) {
        return;
    }
    if (stateId >= (unsigned int)state.size()) {
        return;
    }

    if (loaded == 0) {
        const ShapeLoader::Request request = ShapeLoader::request(this);
        if (request == ShapeLoader::Request::Wait) {
            queue.noteShapeWaiting();
            return;
        }
        if (request == ShapeLoader::Request::LoadHere) {
            loaded = 2;
            load();
            return;
        }
        if (loaded != 1)
            return;
    }

    if (selectionId == 0 && texturesSyncedFrame != Renderer::frameNumber()) {
        texturesSyncedFrame = Renderer::frameNumber();
        syncTextureAddresses();
        textureStateHash = getTextureStateHash();
    }

    // A packet set per level of detail, shared by the states drawing it.
    const int level = lodLevels > 1 ? std::clamp(state[stateId].level, 0, lodLevels - 1) : 0;
    // At the impostor's level, one per frame: only the frame facing the
    // camera, no mesh.
    const bool impostorView = level == impostorLevel;
    const int frame = impostorView ? std::clamp(state[stateId].frame, 0, int(impostorDirections.size() / 3) - 1) : -1;
    // A coarser level cast into the shadow maps (task renderer 37) instead
    // of the view's, which then casts none.
    const int shadow = selectionId == 0 && queue.shadowCastingEnabled() ? state[stateId].shadowLevel : -1;
    const bool shadowStandIn = shadow >= 0 && shadow != level;
    // One level's packets at a time: taking another's may grow the table.
    if (shadowStandIn)
        queue.setShadowCasting(false);
    {
        // A shape with a skeleton (task humans 02): the state's posed copies.
        const bool parts = SelectionIdCodec::isKind(selectionId, SelectionIdCodec::Kind::ShapePart);
        const QVector<RenderItem *> &shared =
                levelPackets(level, frame, selectionId == 0, !rig && !parts && queue.drawsCopies());
        const QVector<RenderItem *> &packets = rig ? statePackets(stateId, levelKey(level, frame), shared) : shared;
        if (parts) {
            // Picking primitives (task shapes 13): each packet is one.
            for (int k = 0; k < packets.size(); ++k)
                queue.submit(packets[k], SelectionIdCodec::forShapePart(selectionId, k));
        } else if (!packets.isEmpty())
            queue.submit(packets, selectionId);
    }
    // Its lights, per state (task shapes 14): an ENG light may switch them.
    if (!SelectionIdCodec::isKind(selectionId, SelectionIdCodec::Kind::ShapePart))
        drawnLights.push(queue, *this, stateId, selectionId);
    if (shadowStandIn) {
        queue.setShadowCasting(true);
        queue.setShadowOnly(true);
        const QVector<RenderItem *> &shared = levelPackets(shadow, -1, true, !rig && queue.drawsCopies());
        const QVector<RenderItem *> &packets = rig ? statePackets(stateId, levelKey(shadow, -1), shared) : shared;
        if (!packets.isEmpty())
            queue.submit(packets);
        queue.setShadowOnly(false);
    }
}

QVector<RenderItem *> &GltfShape::levelPackets(int level, int frame, bool checkTextures, bool copies) {
    const bool impostorView = frame >= 0;
    const unsigned int key = levelKey(level, frame) | (copies ? CopiesKey : 0u);
    if (checkTextures) {
        // Only a built set whose textures changed: a level not built yet
        // must not drop the sets of the others (levels alternate between
        // objects).
        const auto built = renderItemsTextureHash.constFind(key);
        if (built != renderItemsTextureHash.constEnd() && built.value() != textureStateHash) {
            requiresUpdate = true;
        }
    }

    QVector<RenderItem *> &items = renderItems[key];
    if (items.size() == 0 || requiresUpdate) {
        const bool globalInvalidateRequested = requiresUpdate;
        requiresUpdate = false;
        renderItemsTextureHash.remove(key);
        retireRenderItems(items);
        QVector<int> &units = renderItemUnits[key];
        units.clear();
        ++renderItemsBuilt[key];
        // With copies, the packet of each primitive drawn so far, unmirrored
        // and mirrored apart.
        QHash<quint64, RenderItem *> drawn;
        QVector<RenderItem *> repeated;

        for (int u = 0; u < drawUnits.size(); u++) {
            const DrawUnit& unit = drawUnits[u];
            if (!unit.enabled || !unit.drawnAt(level)) continue;
            if (impostorView ? unit.frame != frame : unit.frame >= 0) continue;
            if (unit.nodeIndex < 0 || unit.nodeIndex >= nodeWorldMatrices.size()) continue;
            if (unit.meshIndex < 0 || unit.meshIndex >= meshes.size()) continue;

            MeshGpu* mesh = meshes[unit.meshIndex];
            if (mesh == nullptr) continue;
            if (unit.primitiveIndex < 0 || unit.primitiveIndex >= mesh->primitives.size()) continue;

            MeshPrimitiveGpu* prim = mesh->primitives[unit.primitiveIndex];
            if (prim == nullptr) continue;
            if (!prim->mesh.valid()) continue;

            // Another node of a primitive already drawn: its copy. Blended
            // and transmissive parts sort back to front on their own, and a
            // copy needs its bounds.
            const bool mirrored = turnsInsideOut(nodeWorldMatrices[unit.nodeIndex]);
            const quint64 drawnKey = (quint64(unit.meshIndex) << 32) | (quint64(unit.primitiveIndex) << 1)
                    | (mirrored ? 1u : 0u);
            const bool mayRepeat = copies && !prim->skinned && prim->boundRadius >= 0.0f
                    && prim->material.surface != RenderItem::SURFACE_BLENDED
                    && prim->material.pbr.transmission <= 0.0f;
            if (RenderItem *first = mayRepeat ? drawn.value(drawnKey) : nullptr) {
                if (first->copies.count() == 0) {
                    first->addCopy(first->msMatrix, prim->boundCenter, prim->boundRadius);
                    first->msMatrix = nullptr;
                    repeated.push_back(first);
                }
                first->addCopy(nodeWorldMatrices[unit.nodeIndex], prim->boundCenter, prim->boundRadius);
                continue;
            }

            RenderItem* r = new RenderItem();
            if (mayRepeat)
                drawn.insert(drawnKey, r);
            r->msMatrix = nodeWorldMatrices[unit.nodeIndex];
            r->mesh.handle = prim->mesh;
            if (prim->indexed) {
                Meshes::setIndexedRange(r->mesh, prim->indexType, 0, unsigned(prim->indexCount));
            } else {
                r->mesh.first = 0;
                r->mesh.count = prim->vertCount;
            }
            r->mesh.primitive = RenderItem::PRIMITIVE_TRIANGLES;
            // Skinned primitives carry joints and weights (task humans 02).
            r->mesh.layout = prim->skinned ? RenderItem::PBR_SKINNED : RenderItem::PBR;
            r->shared = true;
            r->material.lit = 1;
            r->material.brightness = 1.0f;
            r->material.surface = prim->material.surface;
            r->material.doubleSided = prim->material.doubleSided;
            // Per node: one mesh can be drawn mirrored and not.
            r->material.mirrored = mirrored;
            // Trees: shapes with an impostor (task renderer 37).
            r->material.vegetation = impostorLevel >= 0;
            r->pbr = prim->material.pbr;
            r->pbr.enabled = true;
            // Node world matrices are fixed at load, so the bounds hold.
            r->setBounds(prim->boundCenter, prim->boundRadius, r->msMatrix);
            r->lights = prim->lights;

            r->setSelectionId(0);
            if (!prim->material.hasTexture || prim->material.texId < 0) {
                // The PBR program applies the base colour factor itself.
                r->disableTextures(1.0f, 1.0f, 1.0f, 1.0f);
            } else if (prim->material.texAddr >= 0 && TexLib::disabledTextures.value(prim->material.texAddr, 0) != 1) {
                r->enableTextures((unsigned int)prim->material.texAddr);
            } else {
                r->disableTextures(1.0f, 0.0f, 1.0f, 1.0f);
            }

            items.push_back(r);
            units.push_back(u);
        }
        for (RenderItem *r : repeated)
            r->boundCopies();

        if (globalInvalidateRequested) {
            for (auto it = renderItems.begin(); it != renderItems.end(); ++it) {
                if (it.key() == key) continue;
                retireRenderItems(it.value());
                renderItemsTextureHash.remove(it.key());
            }
        }
        renderItemsTextureHash[key] = getTextureStateHash();
    }
    return items;
}

void GltfShape::invalidateRenderState(bool invalidateMatrixCache) {
    (void)invalidateMatrixCache;
    requiresUpdate = true;
    texturesSyncedFrame = ~quint64(0);
    cleanupRenderItems();
}

void GltfShape::enablePart(unsigned int uid, unsigned int stateId) {
    (void)stateId;
    if (uid >= (unsigned int)drawUnits.size()) {
        return;
    }
    drawUnits[(int)uid].enabled = true;
    invalidateRenderState(false);
}

void GltfShape::disablePart(unsigned int uid, unsigned int stateId) {
    (void)stateId;
    if (uid >= (unsigned int)drawUnits.size()) {
        return;
    }
    drawUnits[(int)uid].enabled = false;
    invalidateRenderState(false);
}

void GltfShape::fillShapeTextureInfo(QHash<int, ShapeTextureInfo*>& list, unsigned int stateId) {
    (void)stateId;
    if (!isLoaded()) return;

    QSet<int> uniqueTexIds;
    for (const MeshGpu* mesh : meshes) {
        if (mesh == nullptr) continue;
        for (const MeshPrimitiveGpu* prim : mesh->primitives) {
            if (prim == nullptr) continue;
            if (!prim->material.hasTexture) continue;
            if (prim->material.texId < 0) continue;
            uniqueTexIds.insert(prim->material.texId);
        }
    }

    for (int texId : uniqueTexIds) {
        ShapeTextureInfo* tInfo = new ShapeTextureInfo();
        tInfo->shapeName = name;
        tInfo->textureId = texId;

        auto it = TexLib::mtex.find(texId);
        Texture* ttex = (it == TexLib::mtex.end()) ? nullptr : it->second;

        if (ttex == nullptr) {
            tInfo->textureName = QString("tex:%1").arg(texId);
            tInfo->loaded = "MISSING";
            list[texId] = tInfo;
            continue;
        }

        tInfo->textureName = ttex->pathid;

        if (!ttex->loaded && !ttex->missing && !ttex->error) {
            tInfo->loading = true;
            list[texId] = tInfo;
            continue;
        }
        if (ttex->missing) {
            tInfo->loaded = "MISSING";
            list[texId] = tInfo;
            continue;
        }
        if (ttex->error) {
            tInfo->loaded = "ERROR";
            list[texId] = tInfo;
            continue;
        }

        if (!ttex->glLoaded) {
            tInfo->loading = true;
            list[texId] = tInfo;
            continue;
        }

        tInfo->loaded = "YES";
        tInfo->resolution = QString::number(ttex->width) + "x" + QString::number(ttex->height);
        if (ttex->gpuIsCompressed()) {
            tInfo->format = "GPU compressed";
        } else {
            tInfo->format = (ttex->bytesPerPixel == 4) ? "RGBA" : "RGB";
        }

        list[texId] = tInfo;
    }
}

void GltfShape::fillShapeHierarchyInfo(ShapeHierarchyInfo* info, unsigned int stateId) {
    if (info == nullptr) return;
    if (!isLoaded()) return;
    // The parts of the level shown.
    const int level = stateId < (unsigned int)state.size() && lodLevels > 1
            ? std::clamp(state[stateId].level, 0, lodLevels - 1) : 0;

    info->hierarchy.clear();
    info->matrices.clear();
    info->parts.clear();

    // Decode leaves (task shapes 23) are not listed: their primitives show
    // under the node they decode for. rows: each node's row, -1 for a leaf.
    const int nodeCount = int(nodeNames.size());
    QVector<char> hasChildren(nodeCount, 0), drawsMesh(nodeCount, 0);
    for (int p : nodeParents)
        if (p >= 0 && p < nodeCount)
            hasChildren[p] = 1;
    for (const DrawUnit &unit : drawUnits)
        if (unit.nodeIndex >= 0 && unit.nodeIndex < nodeCount)
            drawsMesh[unit.nodeIndex] = 1;
    QVector<int> rows(nodeCount, -1);
    QVector<int> owner(nodeCount, -1);
    int listed = 0;
    for (int i = 0; i < nodeCount; ++i) {
        const int parent = nodeParents.value(i, -1);
        const bool leaf = decodeLeaf(nodeNames[i], parent, hasChildren[i], drawsMesh[i]);
        owner[i] = leaf ? parent : i;
        if (!leaf)
            rows[i] = listed++;
    }
    info->hierarchy.reserve(listed);
    info->matrices.reserve(listed);
    for (int i = 0; i < nodeCount; ++i) {
        if (rows[i] < 0)
            continue;
        const int parent = nodeParents.value(i, -1);
        info->hierarchy.push_back(parent >= 0 && parent < nodeCount ? rows[parent] : -1);
        info->matrices.push_back(nodeNames[i]);
    }

    for (int u = 0; u < drawUnits.size(); u++) {
        const DrawUnit& unit = drawUnits[u];
        if (unit.nodeIndex < 0 || !unit.drawnAt(level)) continue;
        if (unit.meshIndex < 0 || unit.meshIndex >= meshes.size()) continue;
        MeshGpu* mesh = meshes[unit.meshIndex];
        if (mesh == nullptr) continue;
        if (unit.primitiveIndex < 0 || unit.primitiveIndex >= mesh->primitives.size()) continue;
        MeshPrimitiveGpu* prim = mesh->primitives[unit.primitiveIndex];
        if (prim == nullptr) continue;

        if (unit.nodeIndex >= nodeCount || rows.value(owner[unit.nodeIndex], -1) < 0) continue;
        ShapeHierarchyInfo::ShapePart part;
        part.matrixId = rows[owner[unit.nodeIndex]];
        part.uid = (unsigned int)u;
        part.enabled = unit.enabled;
        part.polyCount = prim->drawCount() / 3;
        if (prim->material.hasTexture && prim->material.texId >= 0) {
            auto it = TexLib::mtex.find(prim->material.texId);
            Texture* t = (it == TexLib::mtex.end()) ? nullptr : it->second;
            if (t != nullptr) {
                part.textureName = t->pathid;
            }
        }
        info->parts.push_back(part);
    }
}

void GltfShape::fillContentHierarchyInfo(QVector<ContentHierarchyInfo*>& list, int parent) {
    if (!isLoaded()) return;

    ContentHierarchyInfo* info = new ContentHierarchyInfo();
    info->parent = parent;
    info->name = name.isEmpty() ? QFileInfo(pathid).fileName() : name;
    info->distanceLevelId = -1;
    info->shape = this;
    info->type = "shape";
    list.push_back(info);
    parent = list.size() - 1;

    // Its levels of detail (MSFT_lod), to show each.
    for (int i = 0; i < lodLevels && lodLevels > 1; ++i) {
        ContentHierarchyInfo *level = new ContentHierarchyInfo();
        level->parent = parent;
        level->name = i == impostorLevel ? QString("LOD %1: impostor").arg(i)
                                         : QString("LOD %1: screen coverage %2").arg(i).arg(lodCoverage.value(i));
        level->distanceLevelId = i;
        level->shape = this;
        level->type = "shape";
        list.push_back(level);
    }
}

void GltfShape::cleanupGpu() {
    for (MeshGpu* mesh : meshes) {
        if (mesh == nullptr) continue;
        for (MeshPrimitiveGpu* prim : mesh->primitives) {
            if (prim == nullptr) continue;
            Meshes::release(prim->mesh);
            delete prim;
        }
        mesh->primitives.clear();
        delete mesh;
    }

    meshes.clear();
    drawUnits.clear();
    lodLevels = 0;
    lodCoverage.clear();
    impostorLevel = -1;
    impostorDirections.clear();
}

void GltfShape::cleanupNodeMatrices() {
    for (float* m : nodeWorldMatrices) {
        delete[] m;
    }
    nodeWorldMatrices.clear();
    nodeNames.clear();
    nodeParents.clear();
}

void GltfShape::cleanupRenderItems() {
    for (auto it = renderItems.begin(); it != renderItems.end(); ++it)
        retireRenderItems(it.value());
    renderItems.clear();
    renderItemsTextureHash.clear();
    renderItemUnits.clear();
    // The states' posed copies and poses go with them (the skeleton may
    // change); what they play stays.
    for (State &s : state) {
        if (!s.animation)
            continue;
        for (auto it = s.animation->pools.begin(); it != s.animation->pools.end(); ++it)
            retireRenderItems(it.value().items);
        s.animation->pools.clear();
        s.animation->pose.reset();
        s.animation->dirty = true;
    }
}

bool GltfShape::parseAndBuild() {
    cleanupRenderItems();
    cleanupGpu();
    cleanupNodeMatrices();
    if (!parseFile())
        return false;
    if (discoverLevels) {
        loadExternalLevels();
        loadImpostor();
    }
    return true;
}

void GltfShape::loadImpostor() {
    const QString file = Impostor::besideShape(pathid);
    if (!ContentPath::readable(file))
        return;
    Impostor impostor;
    QString error;
    if (!Impostor::read(file, impostor, error)) {
        qWarning() << "glTF:" << pathid << "impostor" << file << error << "- not used";
        return;
    }
    // Its textures by file name, as the route's textures; without a texture
    // folder, TEXTURES beside SHAPES.
    const QString folder = !texPath.isEmpty() ? texPath
            : ContentPath::join(ContentPath::parentDirectory(QFileInfo(pathid).path()), "TEXTURES");
    auto texture = [&](const QString &name) {
        return name.isEmpty() ? -1 : addTexture(ContentPath::join(folder, name), nullptr);
    };
    MaterialRuntime material;
    material.debugName = "impostor";
    material.texId = texture(impostor.colorTexture);
    material.hasTexture = material.texId >= 0;
    material.alphaAttr = -impostor.alphaCutoff;
    material.surface = RenderItem::SURFACE_ALPHA_TEST;
    material.doubleSided = true;
    RenderItem::Pbr &pbr = material.pbr;
    pbr.metallic = 0.0f;
    pbr.roughness = impostor.roughness;
    pbr.specular = impostor.specular;
    pbr.alphaCutoff = impostor.alphaCutoff;
    pbr.textures[RenderItem::Pbr::MAP_NORMAL] = texture(impostor.normalTexture);
    if (!impostor.backlightTexture.isEmpty()) {
        // As the meshes' binding: colour in RGB, amount in A.
        const int backlight = texture(impostor.backlightTexture);
        pbr.textures[RenderItem::Pbr::MAP_DIFFUSE_TRANSMISSION] = backlight;
        pbr.textures[RenderItem::Pbr::MAP_DIFFUSE_TRANSMISSION_COLOR] = backlight;
        pbr.diffuseTransmission = impostor.backlightStrength;
    }

    // A quad per frame in its capture plane: right R, up U and facing D, the
    // tangent frame decoding the normal map in the capture's basis.
    MeshGpu *mesh = new MeshGpu();
    const int stride = RenderItem::PBR;
    for (const Impostor::Frame &frame : impostor.frames) {
        float right[3], up[3];
        frame.axes(right, up);
        const float *e = frame.extent;
        const float *uv = frame.uv;
        // Bottom left, bottom right, top right, top left (v down).
        const float corners[4][4] = {{e[0], e[2], uv[0], uv[3]}, {e[1], e[2], uv[2], uv[3]},
                                     {e[1], e[3], uv[2], uv[1]}, {e[0], e[3], uv[0], uv[1]}};
        const int order[6] = {0, 1, 2, 0, 2, 3};
        std::vector<float> vertices(size_t(6) * stride, 0.0f);
        for (int v = 0; v < 6; ++v) {
            const float *c = corners[order[v]];
            float *vertex = &vertices[size_t(v) * stride];
            for (int i = 0; i < 3; ++i) {
                vertex[i] = impostor.pivot[i] + right[i] * c[0] + up[i] * c[1];
                vertex[3 + i] = frame.direction[i];
                vertex[9 + i] = right[i];
            }
            vertex[6] = c[2];
            vertex[7] = c[3];
            vertex[8] = material.alphaAttr;
            vertex[12] = 1.0f;
            for (int i = 15; i < 19; ++i)
                vertex[i] = 1.0f;
        }
        MeshPrimitiveGpu *prim = new MeshPrimitiveGpu();
        prim->material = material;
        prim->vertCount = 6;
        float low[3], high[3];
        for (int i = 0; i < 3; ++i) {
            low[i] = std::min({vertices[i], vertices[stride + i], vertices[2 * stride + i], vertices[5 * stride + i]});
            high[i] = std::max({vertices[i], vertices[stride + i], vertices[2 * stride + i], vertices[5 * stride + i]});
            prim->boundCenter[i] = 0.5f * (low[i] + high[i]);
        }
        prim->boundRadius = 0.5f * std::sqrt((high[0] - low[0]) * (high[0] - low[0])
                                             + (high[1] - low[1]) * (high[1] - low[1])
                                             + (high[2] - low[2]) * (high[2] - low[2]));
        MeshData meshData;
        meshData.layout = RenderItem::PBR;
        meshData.vertices = std::move(vertices);
        prim->mesh = Meshes::create(std::move(meshData));
        mesh->primitives.push_back(prim);
    }
    const int meshIndex = meshes.size();
    meshes.push_back(mesh);
    const int node = nodeWorldMatrices.size();
    float *identity = new float[16];
    Mat4::identity(identity);
    nodeWorldMatrices.push_back(identity);
    nodeNames.push_back("impostor");
    nodeParents.push_back(-1);

    // After the last mesh level, from where it ends; or in its place.
    const int meshLevels = std::max(lodLevels, 1);
    if (impostor.replaceLast && meshLevels > 1) {
        impostorLevel = meshLevels - 1;
    } else {
        impostorLevel = meshLevels;
        lodLevels = meshLevels + 1;
        // Without levels, the mesh ends at its own MSFT_screencoverage, else
        // at Open Rails' last default.
        if (lodCoverage.isEmpty())
            lodCoverage.push_back(std::max(rootCoverage.value(0, DefaultScreenCoverage[2]), 1e-6f));
        lodCoverage.push_back(1e-6f);
    }
    impostorDirections.clear();
    for (int i = 0; i < impostor.frames.size(); ++i) {
        DrawUnit unit;
        unit.nodeIndex = node;
        unit.meshIndex = meshIndex;
        unit.primitiveIndex = i;
        unit.level = impostorLevel;
        unit.lastLevel = impostorLevel;
        unit.frame = i;
        drawUnits.push_back(unit);
        for (float c : impostor.frames[i].direction)
            impostorDirections.push_back(c);
    }
}

void GltfShape::loadExternalLevels() {
    const QStringList files = externalLevelFiles(pathid);
    if (files.isEmpty())
        return;
    if (lodLevels > 1) {
        qWarning() << "glTF:" << pathid << "has levels of its own (MSFT_lod): its external levels are not loaded";
        return;
    }
    std::vector<std::unique_ptr<GltfShape>> levels;
    for (const QString &file : files) {
        auto level = std::make_unique<GltfShape>(file, QFileInfo(file).fileName(), texPath);
        level->deferTextures = deferTextures;
        level->discoverLevels = false;
        if (!level->parseFile() || level->drawUnits.isEmpty()) {
            qWarning() << "glTF:" << pathid << "external level" << int(levels.size()) + 1 << file
                       << "does not load: the levels end before it";
            break;
        }
        levels.push_back(std::move(level));
    }
    if (levels.empty())
        return;
    const int last = int(levels.size());
    for (DrawUnit &unit : drawUnits) {
        unit.level = 0;
        unit.lastLevel = last;
    }
    for (int i = 0; i < last; ++i)
        appendLevel(*levels[i], i + 1, last);
    lodLevels = last + 1;
    // The entry's coverages decide (its scene root's MSFT_screencoverage,
    // with or without MSFT_lod), Open Rails' defaults where missing.
    lodCoverage.clear();
    for (int i = 0; i <= last; ++i)
        lodCoverage.push_back(std::max(rootCoverage.value(i, i < 3 ? DefaultScreenCoverage[i] : 0.0f), 1e-6f));
}

void GltfShape::appendLevel(GltfShape &level, int index, int lastLevel) {
    const int nodeBase = nodeWorldMatrices.size();
    const int meshBase = meshes.size();
    // Textures waiting for the main thread (a worker's load) are numbered
    // in the list they join.
    const int textureBase = pendingTextures.size();
    auto shift = [textureBase](int &id) {
        if (id >= PendingTextureBase)
            id += textureBase;
    };
    for (MeshGpu *mesh : level.meshes)
        for (MeshPrimitiveGpu *prim : mesh->primitives) {
            shift(prim->material.texId);
            for (int &texture : prim->material.pbr.textures)
                shift(texture);
        }
    pendingTextures += level.pendingTextures;
    level.pendingTextures.clear();
    meshes += level.meshes;
    level.meshes.clear();
    nodeWorldMatrices += level.nodeWorldMatrices;
    level.nodeWorldMatrices.clear();
    for (const QString &name : level.nodeNames)
        nodeNames.push_back(QString("LOD %1: %2").arg(index).arg(name));
    for (int parent : level.nodeParents)
        nodeParents.push_back(parent < 0 ? -1 : parent + nodeBase);
    // Its own level 0; lights stay those of the entry.
    for (DrawUnit unit : level.drawUnits) {
        if (!unit.drawnAt(0))
            continue;
        unit.nodeIndex += nodeBase;
        unit.meshIndex += meshBase;
        unit.level = index;
        unit.lastLevel = lastLevel;
        drawUnits.push_back(unit);
    }
}

// Decodes the meshopt-compressed buffer views into their buffers, each view
// once (task shapes 23); a buffer without data (a fallback) is allocated at
// its declared size. False, with a warning, when a view's ranges, mode,
// filter or stream are wrong.
static bool decodeMeshoptViews(GltfModel &model, const QString &pathid, GltfShape::LoadStats &stats) {
    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < model.bufferViews.size(); ++i) {
        const GltfBufferView &view = model.bufferViews[i];
        if (view.meshoptBuffer < 0)
            continue;
        auto fail = [&](const QString &why) {
            qWarning().noquote() << "glTF:" << pathid << "meshopt buffer view" << i << why << "- not loaded";
            return false;
        };
        if (view.meshoptBuffer >= model.buffers.size() || view.buffer < 0 || view.buffer >= model.buffers.size())
            return fail("names no buffer");
        const qint64 stride = view.meshoptStride, count = view.meshoptCount;
        const QString &mode = view.meshoptMode, &filter = view.meshoptFilter;
        const bool attributes = mode == "ATTRIBUTES", triangles = mode == "TRIANGLES", indices = mode == "INDICES";
        if (!attributes && !triangles && !indices)
            return fail("has mode " + mode);
        if (attributes ? stride <= 0 || stride > 256 || stride % 4 != 0 : stride != 2 && stride != 4)
            return fail(QString("has byteStride %1 for %2").arg(stride).arg(mode));
        if (count <= 0 || (triangles && count % 3 != 0) || count * stride != view.byteLength)
            return fail(QString("has count %1 x byteStride %2, not its byteLength %3").arg(count).arg(stride)
                                .arg(view.byteLength));
        const bool filterFits = filter == "NONE"
                || (attributes
                    && ((filter == "OCTAHEDRAL" && (stride == 4 || stride == 8)) || (filter == "QUATERNION" && stride == 8)
                        || filter == "EXPONENTIAL" || (filter == "COLOR" && (stride == 4 || stride == 8))));
        if (!filterFits)
            return fail(QString("has filter %1 for %2 of byteStride %3").arg(filter, mode).arg(stride));
        GltfBuffer &target = model.buffers[view.buffer];
        if (target.data.isEmpty()) {
            if (target.byteLength <= 0)
                return fail("writes into a buffer without byteLength");
            target.data = QByteArray(qsizetype(target.byteLength), '\0');
            stats.decodedBytes += target.byteLength;
        }
        if (view.byteOffset < 0 || qint64(view.byteOffset) + view.byteLength > target.data.size())
            return fail("writes past its buffer");
        unsigned char *destination = reinterpret_cast<unsigned char *>(target.data.data()) + view.byteOffset;
        const QByteArray &source = model.buffers[view.meshoptBuffer].data;
        if (view.meshoptOffset < 0 || view.meshoptLength <= 0 || view.meshoptOffset + view.meshoptLength > source.size())
            return fail("reads past its compressed buffer");
        const unsigned char *stream = reinterpret_cast<const unsigned char *>(source.constData()) + view.meshoptOffset;
        const size_t length = size_t(view.meshoptLength);
        const int result = attributes ? meshopt_decodeVertexBuffer(destination, size_t(count), size_t(stride), stream, length)
                : triangles           ? meshopt_decodeIndexBuffer(destination, size_t(count), size_t(stride), stream, length)
                                      : meshopt_decodeIndexSequence(destination, size_t(count), size_t(stride), stream, length);
        if (result != 0)
            return fail(QString("does not decode (meshoptimizer: %1)").arg(result));
        if (filter == "OCTAHEDRAL")
            meshopt_decodeFilterOct(destination, size_t(count), size_t(stride));
        else if (filter == "QUATERNION")
            meshopt_decodeFilterQuat(destination, size_t(count), size_t(stride));
        else if (filter == "EXPONENTIAL")
            meshopt_decodeFilterExp(destination, size_t(count), size_t(stride));
        else if (filter == "COLOR")
            meshopt_decodeFilterColor(destination, size_t(count), size_t(stride));
        ++stats.compressedViews;
        stats.compressedBytes += view.meshoptLength;
    }
    stats.decodeMs = timer.nsecsElapsed() / 1e6;
    return true;
}

bool GltfShape::parseFile() {
    loadStats = LoadStats();
    const QString ext = pathid.section('.', -1, -1).toLower();
    const QString assetDir = QFileInfo(pathid).absolutePath();

    QByteArray jsonBytes;
    QByteArray binBytes;
    QString error;

    if (ext == "glb") {
        if (!readGlbFile(pathid, jsonBytes, binBytes, error)) {
            qDebug() << error;
            return false;
        }
    } else {
        if (!parseJsonFile(pathid, jsonBytes, error)) {
            qDebug() << error;
            return false;
        }
    }

    QJsonObject root;
    if (!parseGltfJson(jsonBytes, root, error)) {
        qDebug() << "glTF:" << pathid << ":" << error;
        return false;
    }

    GltfModel model;
    parseModelFromRoot(root, model);

    // Required extensions TSRE does not read (task shapes 23). A geometry
    // compression it cannot decode leaves nothing to draw: not loaded. Any
    // other is drawn as before, without what it adds (TSRE_texture_ktx2's
    // BC7 textures: untextured), with a warning.
    static const QSet<QString> readable = {
        "KHR_lights_punctual", "KHR_materials_clearcoat", "KHR_materials_diffuse_transmission",
        "KHR_materials_emissive_strength", "KHR_materials_ior", "KHR_materials_specular",
        "KHR_materials_transmission", "KHR_materials_unlit", "KHR_materials_volume",
        "KHR_mesh_quantization", "KHR_texture_transform", "MSFT_lod", "EXT_meshopt_compression",
        "KHR_meshopt_compression"};
    static const QSet<QString> geometry = {"KHR_draco_mesh_compression"};
    QStringList unreadable, undecodable;
    for (const QString &name : model.extensionsRequired)
        if (geometry.contains(name))
            undecodable.push_back(name);
        else if (!readable.contains(name))
            unreadable.push_back(name);
    if (!undecodable.isEmpty()) {
        qWarning() << "glTF:" << pathid << "requires" << undecodable.join(", ")
                   << "which TSRE does not decode: not loaded";
        return false;
    }
    if (!unreadable.isEmpty())
        qWarning() << "glTF:" << pathid << "requires" << unreadable.join(", ")
                   << "which TSRE does not read: drawn without it";

    // Load buffers (binary payloads).
    const QJsonArray jsonBuffers = root.value("buffers").toArray();
    for (int i = 0; i < jsonBuffers.size(); i++) {
        const QJsonObject bo = jsonBuffers[i].toObject();
        const QString uri = bo.value("uri").toString();
        if (i < model.buffers.size() && model.buffers[i].fallback)
            continue;

        if (uri.isEmpty()) {
            if (ext == "glb" && i == 0) {
                model.buffers[i].data = binBytes;
                continue;
            }
            qDebug() << "glTF:" << pathid << "buffer missing uri (unsupported) idx:" << i;
            return false;
        }

        QByteArray bytes;
        QString mime;
        if (decodeDataUri(uri, bytes, mime)) {
            model.buffers[i].data = bytes;
            continue;
        }

        const QString bufferPath = cleanJoinPath(assetDir, uri);
        QFile f(bufferPath);
        if (!f.open(QIODevice::ReadOnly)) {
            qDebug() << "glTF:" << pathid << "buffer file not found:" << bufferPath;
            return false;
        }
        model.buffers[i].data = f.readAll();
        if (model.buffers[i].data.isEmpty()) {
            qDebug() << "glTF:" << pathid << "buffer empty:" << bufferPath;
            return false;
        }
    }

    if (!decodeMeshoptViews(model, pathid, loadStats))
        return false;
    loadStats.stagingBytes = jsonBytes.size();
    for (const GltfBuffer &buffer : model.buffers)
        loadStats.stagingBytes += buffer.data.size();

    // Node names + parents (for viewer hierarchy).
    nodeNames.clear();
    nodeParents.clear();
    nodeNames.reserve(model.nodes.size());
    nodeParents.fill(-1, model.nodes.size());
    for (int i = 0; i < model.nodes.size(); i++) {
        QString n = model.nodes[i].name;
        if (n.isEmpty()) {
            n = QString("Node %1").arg(i);
        }
        nodeNames.push_back(n);
    }
    for (int i = 0; i < model.nodes.size(); i++) {
        for (int child : model.nodes[i].children) {
            if (child < 0 || child >= model.nodes.size()) continue;
            if (nodeParents[child] < 0) {
                nodeParents[child] = i;
            }
        }
    }

    // Determine scene roots.
    QVector<int> roots;
    if (!model.scenes.isEmpty() && model.defaultScene >= 0 && model.defaultScene < model.scenes.size()) {
        roots = model.scenes[model.defaultScene].nodes;
    } else if (!model.nodes.isEmpty()) {
        roots.push_back(0);
    }

    rootCoverage = !roots.isEmpty() && roots[0] >= 0 && roots[0] < model.nodes.size()
            ? model.nodes[roots[0]].screenCoverage : QVector<float>();

    // Compute world matrices (shape-local).
    computeSceneWorldMatrices(model, roots, nodeWorldMatrices);
    // Levels of detail (MSFT_lod): the nodes standing in for others take
    // their place, under the same parent.
    const LodLayout lods = layoutLods(model, roots, nodeParents, pathid);
    for (int node : lods.order) {
        float local[16];
        buildNodeLocalMatrix(model.nodes[node], local);
        if (lods.parent[node] < 0)
            std::memcpy(nodeWorldMatrices[node], local, sizeof(local));
        else
            Mat4::multiply(nodeWorldMatrices[node], nodeWorldMatrices[lods.parent[node]], local);
    }
    lodLevels = lods.levels;
    lodCoverage = lods.coverage;

    // The skeleton and clips (task humans 02): every node a joint, in the
    // drawn hierarchy (MSFT_lod's stand-ins under their group's parent), so
    // its rest pose is the node matrices above.
    {
        QVector<int> rigParents = nodeParents;
        for (int node : lods.order)
            rigParents[node] = lods.parent[node];
        rig = buildRig(model, rigParents, pathid);
    }
    // The skins each mesh is drawn with (one mesh may serve many skins,
    // its joint indices into each skin's list).
    QVector<QVector<int>> meshSkins(model.meshes.size());
    for (const GltfNode &node : model.nodes)
        if (node.mesh >= 0 && node.mesh < meshSkins.size() && node.skin >= 0 && node.skin < model.skins.size()
                && !meshSkins[node.mesh].contains(node.skin))
            meshSkins[node.mesh].push_back(node.skin);
    // Its joints' bind positions (the inverse bind matrices' inverses),
    // for the skinned primitives' margins.
    QVector<QVector<float>> bindPositions(model.skins.size());
    if (rig) {
        for (int s = 0; s < rig->skinCount() && s < bindPositions.size(); ++s) {
            const SkeletalAnimation::Skin &skin = rig->skin(s);
            for (int k = 0; k < skin.joints.size(); ++k) {
                float position[3];
                affineInverseOrigin(skin.inverseBind.data() + size_t(k) * 16, position);
                bindPositions[s] << position[0] << position[1] << position[2];
            }
        }
    }
    bool warnedJoints1 = false;

    // Texture caching per glTF texture index.
    QVector<int> textureToTexLibId;
    textureToTexLibId.fill(-999, model.textures.size());

    auto texRoot = [&]() -> QString {
        if (!this->texPath.isEmpty()) {
            return this->texPath;
        }
        return normalizePathId(assetDir);
    };

    auto registerEmbeddedImage = [&](const QByteArray& encodedBytes, const QString& mimeType, const QString& debugName) -> int {
        QCryptographicHash hash(QCryptographicHash::Sha256);
        hash.addData(encodedBytes);
        const QByteArray hex = hash.result().toHex();
        const QString key = QString("gltfimg:sha256:%1:len:%2:mime:%3")
                                    .arg(QString::fromLatin1(hex))
                                    .arg(encodedBytes.size())
                                    .arg(mimeType.isEmpty() ? "unknown" : mimeType);

        Texture* texture = new Texture(key);
        texture->editable = true;

        QString decodeError;
        if (!TexLib::decodeFromBytes(texture, encodedBytes, &decodeError)) {
            texture->error = true;
            qDebug() << "glTF:" << pathid << "embedded image decode failed:" << debugName << decodeError;
        }
        if (texture->error || texture->missing) {
            texture->loaded = false;
        }

        return addTexture(QString(), texture);
    };

    auto resolveTextureIndexToTexLibId = [&](int textureIndex) -> int {
        // Triangles only (readTriangles): no textures.
        if (cpuTriangles)
            return -1;
        if (textureIndex < 0 || textureIndex >= model.textures.size()) {
            return -1;
        }
        if (textureToTexLibId[textureIndex] != -999) {
            return textureToTexLibId[textureIndex];
        }

        const int imageIndex = model.textures[textureIndex].source;
        if (imageIndex < 0 || imageIndex >= model.images.size()) {
            textureToTexLibId[textureIndex] = -1;
            return -1;
        }

        const GltfImage& img = model.images[imageIndex];
        const QString debugName = QString("texture[%1] image[%2]").arg(textureIndex).arg(imageIndex);

        if (!img.uri.isEmpty()) {
            QByteArray bytes;
            QString mime;
            if (decodeDataUri(img.uri, bytes, mime)) {
                textureToTexLibId[textureIndex] = registerEmbeddedImage(bytes, mime, debugName);
                return textureToTexLibId[textureIndex];
            }

            const QString resolved = cleanJoinPath(texRoot(), img.uri);
            textureToTexLibId[textureIndex] = addTexture(resolved, nullptr);
            return textureToTexLibId[textureIndex];
        }

        if (img.bufferView >= 0 && img.bufferView < model.bufferViews.size()) {
            const GltfBufferView& bv = model.bufferViews[img.bufferView];
            if (bv.buffer < 0 || bv.buffer >= model.buffers.size()) {
                qDebug() << "glTF:" << pathid << "invalid image buffer index" << debugName;
                textureToTexLibId[textureIndex] = -1;
                return -1;
            }
            const GltfBuffer& buf = model.buffers[bv.buffer];
            if (bv.byteOffset < 0 || bv.byteLength <= 0 || bv.byteOffset + bv.byteLength > buf.data.size()) {
                qDebug() << "glTF:" << pathid << "invalid image bufferView range" << debugName;
                textureToTexLibId[textureIndex] = -1;
                return -1;
            }
            const char* ptr = buf.data.constData() + bv.byteOffset;
            const QByteArray slice = QByteArray::fromRawData(ptr, bv.byteLength);
            textureToTexLibId[textureIndex] = registerEmbeddedImage(slice, img.mimeType, debugName);
            return textureToTexLibId[textureIndex];
        }

        qDebug() << "glTF:" << pathid << "image has no uri/bufferView (unsupported)" << debugName;
        textureToTexLibId[textureIndex] = -1;
        return -1;
    };

    // Emissive maps decoded once, to place the light of emissive surfaces.
    // A sample per triangle needs no detail: large maps are reduced.
    QHash<int, QImage> emissiveImages;
    auto emissiveImage = [&](int textureIndex) -> const QImage * {
        if (textureIndex < 0 || textureIndex >= model.textures.size())
            return nullptr;
        auto found = emissiveImages.find(textureIndex);
        if (found == emissiveImages.end()) {
            QImage image;
            const int imageIndex = model.textures[textureIndex].source;
            if (imageIndex >= 0 && imageIndex < model.images.size()) {
                const GltfImage &img = model.images[imageIndex];
                QByteArray bytes;
                QString mime;
                if (!img.uri.isEmpty()) {
                    if (decodeDataUri(img.uri, bytes, mime))
                        image = QImage::fromData(bytes);
                    else
                        image = QImage(cleanJoinPath(texRoot(), img.uri));
                } else if (img.bufferView >= 0 && img.bufferView < model.bufferViews.size()) {
                    const GltfBufferView &bv = model.bufferViews[img.bufferView];
                    if (bv.buffer >= 0 && bv.buffer < model.buffers.size() && bv.byteOffset >= 0
                            && bv.byteLength > 0
                            && bv.byteOffset + bv.byteLength <= model.buffers[bv.buffer].data.size())
                        image = QImage::fromData(QByteArray::fromRawData(
                                model.buffers[bv.buffer].data.constData() + bv.byteOffset, bv.byteLength));
                }
            }
            if (!image.isNull() && (image.width() > 512 || image.height() > 512))
                image = image.scaled(512, 512, Qt::KeepAspectRatio, Qt::FastTransformation);
            found = emissiveImages.insert(textureIndex, image.isNull() ? image
                                          : image.convertToFormat(QImage::Format_RGB32));
        }
        return found->isNull() ? nullptr : &found.value();
    };

    // Skinned primitives kept for an impostor's bake (task humans 03), by
    // mesh and primitive, until the levels say which to keep; where their
    // images are. Triangles only (readTriangles): positions, likewise.
    QHash<qint64, SkinnedSource::Primitive> keptSkinned;
    // A source vertex's place among its primitive's vertices (-1 none
    // yet), reset after each primitive.
    std::vector<int> sourceSlots;
    QHash<qint64, std::vector<float>> keptPositions;
    // readPrimitives: their vertices, a triangle list in mesh space.
    QHash<qint64, std::vector<float>> keptVertices;
    auto imageOf = [&](int textureIndex) {
        SkinnedSource::Image image;
        if (textureIndex < 0 || textureIndex >= model.textures.size())
            return image;
        const int imageIndex = model.textures[textureIndex].source;
        if (imageIndex < 0 || imageIndex >= model.images.size())
            return image;
        const GltfImage &img = model.images[imageIndex];
        if (!img.uri.isEmpty()) {
            QByteArray bytes;
            QString mime;
            if (decodeDataUri(img.uri, bytes, mime))
                image.bytes = bytes;
            else
                image.path = cleanJoinPath(texRoot(), img.uri);
        } else if (img.bufferView >= 0 && img.bufferView < model.bufferViews.size()) {
            const GltfBufferView &bv = model.bufferViews[img.bufferView];
            if (bv.buffer >= 0 && bv.buffer < model.buffers.size() && bv.byteOffset >= 0 && bv.byteLength > 0
                    && bv.byteOffset + bv.byteLength <= model.buffers[bv.buffer].data.size())
                image.bytes = QByteArray(model.buffers[bv.buffer].data.constData() + bv.byteOffset, bv.byteLength);
        }
        return image;
    };

    // Build meshes; the renderer uploads them before they are first drawn.

    GLUU* gluu = GLUU::get();
    const float defaultAlphaTest = gluu != nullptr ? gluu->alphaTest : 0.3f;

    // KHR_mesh_quantization (task shapes 23): integer texture coordinates
    // and directions by their accessors' normalized flag; in other files as
    // before, integers normalized. Positions always by the flag.
    const bool legacyNormalized = !model.extensionsUsed.contains("KHR_mesh_quantization");
    bool warnedNormals = false, warnedTangents = false;
    // Metres per unit of each mesh's space: the scale of the first node
    // drawing it (a quantized mesh's decoding scale), so that its emissive
    // cells are measured in metres (task shapes 23).
    QVector<float> meshUnits(model.meshes.size(), 0.0f);
    for (int ni = 0; ni < model.nodes.size() && ni < nodeWorldMatrices.size(); ++ni) {
        const int m = model.nodes[ni].mesh;
        if (m < 0 || m >= meshUnits.size() || meshUnits[m] > 0.0f || !lods.drawn[ni] || nodeWorldMatrices[ni] == nullptr)
            continue;
        const float *w = nodeWorldMatrices[ni];
        meshUnits[m] = std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
    }

    meshes.reserve(model.meshes.size());
    for (int mi = 0; mi < model.meshes.size(); mi++) {
        MeshGpu* mesh = new MeshGpu();
        meshes.push_back(mesh);

        // Compute mesh local bounds from POSITION accessors.
        float meshMin[3] = {1e30f, 1e30f, 1e30f};
        float meshMax[3] = {-1e30f, -1e30f, -1e30f};
        bool meshHasBounds = false;

        for (const GltfPrimitive& prim : model.meshes[mi].primitives) {
            if (prim.position < 0) continue;
            float aMin[3], aMax[3];
            QString boundsError;
            if (!accessorMinMaxVec3(model, prim.position, aMin, aMax, boundsError)) {
                qDebug() << "glTF:" << pathid << "mesh" << mi << "bounds failed:" << boundsError;
                continue;
            }
            meshHasBounds = true;
            for (int k = 0; k < 3; k++) {
                if (aMin[k] < meshMin[k]) meshMin[k] = aMin[k];
                if (aMax[k] > meshMax[k]) meshMax[k] = aMax[k];
            }
        }

        if (meshHasBounds) {
            mesh->hasBounds = true;
            mesh->min[0] = meshMin[0]; mesh->min[1] = meshMin[1]; mesh->min[2] = meshMin[2];
            mesh->max[0] = meshMax[0]; mesh->max[1] = meshMax[1]; mesh->max[2] = meshMax[2];
        }

        for (int pi = 0; pi < model.meshes[mi].primitives.size(); pi++) {
            const GltfPrimitive& prim = model.meshes[mi].primitives[pi];
            if (prim.mode != 4) {
                qDebug() << "glTF:" << pathid << "mesh" << mi << "primitive" << pi << "unsupported mode" << prim.mode;
                continue;
            }
            if (prim.position < 0) {
                qDebug() << "glTF:" << pathid << "mesh" << mi << "primitive" << pi << "missing POSITION";
                continue;
            }

            AccessorView posView;
            QString viewErr;
            if (!makeAccessorView(model, prim.position, posView, viewErr)) {
                qDebug() << "glTF:" << pathid << "POSITION view error:" << viewErr;
                continue;
            }
            if (!positionComponentType(posView.componentType) || posView.componentCount != 3) {
                qDebug() << "glTF:" << pathid << "POSITION must be VEC3 of FLOAT, or of BYTE or SHORT"
                         << "(KHR_mesh_quantization), not component type" << posView.componentType;
                continue;
            }

            AccessorView normView;
            const bool hasNormals = prim.normal >= 0 && makeAccessorView(model, prim.normal, normView, viewErr)
                    && directionComponentType(normView.componentType) && normView.componentCount == 3;
            if (prim.normal >= 0 && !hasNormals && !warnedNormals) {
                warnedNormals = true;
                qWarning() << "glTF:" << pathid << "mesh" << mi << "NORMAL not readable (component type"
                           << model.accessors.value(prim.normal).componentType << "): normals generated";
            }
            AccessorView uvView;
            const bool hasUV = prim.texcoord0 >= 0 && makeAccessorView(model, prim.texcoord0, uvView, viewErr) && uvView.componentCount == 2;

            QVector<unsigned int> indices;
            if (prim.indices >= 0) {
                indices = readIndices(model, prim.indices, viewErr);
                if (!viewErr.isEmpty() && indices.isEmpty()) {
                    qDebug() << "glTF:" << pathid << "indices error:" << viewErr;
                    continue;
                }
            }

            const int vertexSourceCount = posView.count;
            const int cornerCount = !indices.isEmpty() ? indices.size() : vertexSourceCount;
            if (cornerCount <= 0) {
                continue;
            }
            if (cornerCount % 3 != 0) {
                qDebug() << "glTF:" << pathid << "primitive vertex count not divisible by 3 (TRIANGLES):" << cornerCount;
            }
            // Indexed (task renderer 56): each source vertex the primitive
            // uses once, in the order first used (primitives may share an
            // accessor), the indices into them; an index past the
            // accessor's end one vertex of defaults, as it was read before.
            std::vector<quint32> drawIndices;
            std::vector<unsigned int> sourceOf;
            if (!indices.isEmpty()) {
                if (sourceSlots.size() < size_t(vertexSourceCount) + 1)
                    sourceSlots.resize(size_t(vertexSourceCount) + 1, -1);
                drawIndices.reserve(size_t(indices.size()));
                for (unsigned int index : indices) {
                    const size_t key = index < unsigned(vertexSourceCount) ? size_t(index) : size_t(vertexSourceCount);
                    int &slot = sourceSlots[key];
                    if (slot < 0) {
                        slot = int(sourceOf.size());
                        sourceOf.push_back(index);
                    }
                    drawIndices.push_back(quint32(slot));
                }
                for (unsigned int index : sourceOf)
                    sourceSlots[index < unsigned(vertexSourceCount) ? size_t(index) : size_t(vertexSourceCount)] = -1;
            }
            const bool indexedDraw = !drawIndices.empty();
            const int outVertCount = indexedDraw ? int(sourceOf.size()) : vertexSourceCount;

            // Material mapping
            MaterialRuntime mat;
            if (prim.material >= 0 && prim.material < model.materials.size()) {
                const GltfMaterial& srcMat = model.materials[prim.material];
                mat.debugName = srcMat.name;
                mat.color[0] = srcMat.baseColorFactor[0];
                mat.color[1] = srcMat.baseColorFactor[1];
                mat.color[2] = srcMat.baseColorFactor[2];
                mat.color[3] = srcMat.baseColorFactor[3];
                mat.doubleSided = srcMat.doubleSided;

                const QString alphaMode = srcMat.alphaMode.toUpper();
                if (alphaMode == "OPAQUE") {
                    mat.alphaAttr = 1.0f;
                    mat.surface = RenderItem::SURFACE_OPAQUE;
                } else if (alphaMode == "MASK") {
                    float cutoff = srcMat.alphaCutoff;
                    if (cutoff < 0.0f) cutoff = 0.0f;
                    if (cutoff > 1.0f) cutoff = 1.0f;
                    mat.alphaAttr = -cutoff;
                    mat.surface = RenderItem::SURFACE_ALPHA_TEST;
                    mat.pbr.alphaCutoff = cutoff;
                } else if (alphaMode == "BLEND") {
                    mat.alphaAttr = -defaultAlphaTest;
                    mat.surface = RenderItem::SURFACE_BLENDED;
                    mat.pbr.blend = true;
                } else {
                    mat.alphaAttr = 1.0f;
                    mat.surface = RenderItem::SURFACE_OPAQUE;
                }

                if (srcMat.baseColorTexture.index >= 0) {
                    mat.texId = resolveTextureIndexToTexLibId(srcMat.baseColorTexture.index);
                    mat.hasTexture = mat.texId >= 0;
                }
                RenderItem::Pbr &pbr = mat.pbr;
                pbr.unlit = srcMat.unlit;
                std::copy(srcMat.baseColorFactor, srcMat.baseColorFactor + 4, pbr.baseColor);
                pbr.metallic = srcMat.metallicFactor;
                pbr.roughness = srcMat.roughnessFactor;
                std::copy(srcMat.emissiveFactor, srcMat.emissiveFactor + 3, pbr.emissive);
                pbr.normalScale = srcMat.normalScale;
                pbr.occlusionStrength = srcMat.occlusionStrength;
                pbr.clearcoat = srcMat.clearcoatFactor;
                pbr.clearcoatRoughness = srcMat.clearcoatRoughnessFactor;
                pbr.clearcoatNormalScale = srcMat.clearcoatNormalScale;
                pbr.specular = srcMat.specularFactor;
                std::copy(srcMat.specularColorFactor, srcMat.specularColorFactor + 3,
                          pbr.specularColor);
                pbr.ior = srcMat.ior;
                pbr.transmission = srcMat.transmissionFactor;
                pbr.thickness = srcMat.thicknessFactor;
                pbr.attenuationDistance = srcMat.attenuationDistance;
                std::copy(srcMat.attenuationColor, srcMat.attenuationColor + 3,
                          pbr.attenuationColor);
                pbr.diffuseTransmission = srcMat.diffuseTransmissionFactor;
                std::copy(srcMat.diffuseTransmissionColorFactor, srcMat.diffuseTransmissionColorFactor + 3,
                          pbr.diffuseTransmissionColor);
                const GltfTextureRef *maps[RenderItem::Pbr::MAP_COUNT] = {
                    &srcMat.baseColorTexture, &srcMat.metallicRoughnessTexture,
                    &srcMat.normalTexture, &srcMat.occlusionTexture, &srcMat.emissiveTexture,
                    &srcMat.clearcoatTexture, &srcMat.clearcoatRoughnessTexture,
                    &srcMat.clearcoatNormalTexture, &srcMat.specularTexture,
                    &srcMat.specularColorTexture, &srcMat.transmissionTexture,
                    &srcMat.thicknessTexture, &srcMat.diffuseTransmissionTexture,
                    &srcMat.diffuseTransmissionColorTexture};
                for (int map = 0; map < RenderItem::Pbr::MAP_COUNT; ++map) {
                    pbr.texCoords[map] = maps[map]->texCoord == 1 ? 1 : 0;
                    std::copy(maps[map]->transform, maps[map]->transform + 6,
                              pbr.uvTransforms[map].rows);
                    const int textureIndex = maps[map]->index;
                    if (textureIndex >= 0 && textureIndex < model.textures.size()) {
                        const int samplerIndex = model.textures[textureIndex].sampler;
                        if (samplerIndex >= 0 && samplerIndex < model.samplers.size()) {
                            const GltfSampler &sampler = model.samplers[samplerIndex];
                            pbr.wrap[map][0] = sampler.wrapS == 10497 ? 0 : (unsigned short)sampler.wrapS;
                            pbr.wrap[map][1] = sampler.wrapT == 10497 ? 0 : (unsigned short)sampler.wrapT;
                        }
                    }
                    if (map != RenderItem::Pbr::MAP_BASE_COLOR && maps[map]->index >= 0)
                        pbr.textures[map] = resolveTextureIndexToTexLibId(maps[map]->index);
                }
            } else {
                mat.alphaAttr = 1.0f;
                mat.color[0] = mat.color[1] = mat.color[2] = 1.0f;
                mat.color[3] = 1.0f;
            }

            // Skinned (task humans 02): joints and weights for the skins
            // its mesh is drawn with; four influences, a second set left
            // out. A joint index past the smallest of them weighs nothing.
            const QVector<int> skinsOfMesh = rig && mi < meshSkins.size() ? meshSkins[mi] : QVector<int>();
            int skinJoints = 0;
            for (int s : skinsOfMesh)
                if (s < rig->skinCount())
                    skinJoints = skinJoints == 0 ? rig->jointCount(s) : std::min(skinJoints, rig->jointCount(s));
            AccessorView jointView, weightView;
            const bool skinned = skinJoints > 0
                    && prim.joints0 >= 0 && prim.weights0 >= 0
                    && makeAccessorView(model, prim.joints0, jointView, viewErr) && jointView.componentCount == 4
                    && makeAccessorView(model, prim.weights0, weightView, viewErr) && weightView.componentCount == 4;
            if (skinned && prim.joints1 >= 0 && !warnedJoints1) {
                warnedJoints1 = true;
                qWarning() << "glTF:" << pathid << "more than four joints a vertex: JOINTS_1 left out";
            }
            for (int s : skinsOfMesh)
                if (skinned && s < rig->skinCount() && rig->jointCount(s) > RenderItem::Skin::MaxJoints)
                    qWarning() << "glTF:" << pathid << "skin" << s << "has" << rig->jointCount(s) << "joints, over"
                               << RenderItem::Skin::MaxJoints << ": drawn unanimated";

            // Generate normals if missing.
            QVector<float> generatedNormals;
            if (!hasNormals) {
                generatedNormals.fill(0.0f, vertexSourceCount * 3);

                auto readPos = [&](unsigned int idx, float outPos[3]) {
                    if (!readAttribute(posView, idx, 3, outPos, false))
                        outPos[0] = outPos[1] = outPos[2] = 0.0f;
                };

                auto addNorm = [&](unsigned int idx, float nx, float ny, float nz) {
                    if ((int)idx < 0 || (int)idx >= vertexSourceCount) return;
                    generatedNormals[int(idx) * 3 + 0] += nx;
                    generatedNormals[int(idx) * 3 + 1] += ny;
                    generatedNormals[int(idx) * 3 + 2] += nz;
                };

                auto processTriangle = [&](unsigned int i0, unsigned int i1, unsigned int i2) {
                    float p0[3], p1[3], p2[3];
                    readPos(i0, p0);
                    readPos(i1, p1);
                    readPos(i2, p2);
                    const float e1[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
                    const float e2[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
                    const float nx = e1[1] * e2[2] - e1[2] * e2[1];
                    const float ny = e1[2] * e2[0] - e1[0] * e2[2];
                    const float nz = e1[0] * e2[1] - e1[1] * e2[0];
                    addNorm(i0, nx, ny, nz);
                    addNorm(i1, nx, ny, nz);
                    addNorm(i2, nx, ny, nz);
                };

                if (!indices.isEmpty()) {
                    for (int i = 0; i + 2 < indices.size(); i += 3) {
                        processTriangle(indices[i], indices[i + 1], indices[i + 2]);
                    }
                } else {
                    for (int i = 0; i + 2 < vertexSourceCount; i += 3) {
                        processTriangle(unsigned(i), unsigned(i + 1), unsigned(i + 2));
                    }
                }

                for (int i = 0; i < vertexSourceCount; i++) {
                    float nx = generatedNormals[i * 3 + 0];
                    float ny = generatedNormals[i * 3 + 1];
                    float nz = generatedNormals[i * 3 + 2];
                    const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
                    if (len > 1e-6f) {
                        nx /= len;
                        ny /= len;
                        nz /= len;
                    } else {
                        nx = 0.0f;
                        ny = 1.0f;
                        nz = 0.0f;
                    }
                    generatedNormals[i * 3 + 0] = nx;
                    generatedNormals[i * 3 + 1] = ny;
                    generatedNormals[i * 3 + 2] = nz;
                }
            }

            AccessorView uv1View;
            const bool hasUV1 = prim.texcoord1 >= 0 && makeAccessorView(model, prim.texcoord1, uv1View, viewErr)
                    && uv1View.componentCount == 2;
            AccessorView tangentView;
            const bool hasTangents = prim.tangent >= 0 && makeAccessorView(model, prim.tangent, tangentView, viewErr)
                    && directionComponentType(tangentView.componentType) && tangentView.componentCount == 4;
            if (prim.tangent >= 0 && !hasTangents && !warnedTangents) {
                warnedTangents = true;
                qWarning() << "glTF:" << pathid << "mesh" << mi << "TANGENT not readable (component type"
                           << model.accessors.value(prim.tangent).componentType << "): tangents generated";
            }
            AccessorView colorView;
            const bool hasColors = prim.color0 >= 0 && makeAccessorView(model, prim.color0, colorView, viewErr)
                    && (colorView.componentCount == 3 || colorView.componentCount == 4);

            // Colours and weights: integers normalized. Positions by the
            // accessor's flag, texture coordinates by it in quantized files.
            auto readVector = [](const AccessorView &view, unsigned int index, int components, float *out) {
                return readAttribute(view, index, components, out, true);
            };
            auto readPosition = [](const AccessorView &view, unsigned int index, float *out) {
                return readAttribute(view, index, 3, out, false);
            };
            auto readCoordinates = [legacyNormalized](const AccessorView &view, unsigned int index, float *out) {
                return readAttribute(view, index, 2, out, legacyNormalized);
            };
            auto sourceNormal = [&](unsigned int index, float *out) {
                out[0] = 0.0f; out[1] = 1.0f; out[2] = 0.0f;
                if (hasNormals) {
                    readAttribute(normView, index, 3, out, legacyNormalized);
                    if (normView.componentType != 5126)
                        normalizeDirection(out);
                } else if ((int)index >= 0 && (int)index < vertexSourceCount)
                    std::copy(&generatedNormals[int(index) * 3], &generatedNormals[int(index) * 3] + 3, out);
            };

            // Tangents for normal maps: from the file, or accumulated per source
            // vertex from the triangles' texture coordinate gradients.
            QVector<float> generatedTangents;
            if (!hasTangents && hasUV) {
                QVector<float> tangentSum(vertexSourceCount * 3, 0.0f);
                QVector<float> bitangentSum(vertexSourceCount * 3, 0.0f);
                auto addTriangle = [&](unsigned int i0, unsigned int i1, unsigned int i2) {
                    float p[3][3] = {}, t[3][2] = {};
                    const unsigned int ids[3] = {i0, i1, i2};
                    for (int k = 0; k < 3; ++k) {
                        if (!readPosition(posView, ids[k], p[k]) || !readCoordinates(uvView, ids[k], t[k]))
                            return;
                    }
                    const float e1[3] = {p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2]};
                    const float e2[3] = {p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2]};
                    const float du1 = t[1][0] - t[0][0], dv1 = t[1][1] - t[0][1];
                    const float du2 = t[2][0] - t[0][0], dv2 = t[2][1] - t[0][1];
                    const float det = du1 * dv2 - du2 * dv1;
                    if (std::abs(det) < 1e-12f)
                        return;
                    const float r = 1.0f / det;
                    for (int k = 0; k < 3; ++k) {
                        for (int c = 0; c < 3; ++c) {
                            tangentSum[int(ids[k]) * 3 + c] += (e1[c] * dv2 - e2[c] * dv1) * r;
                            bitangentSum[int(ids[k]) * 3 + c] += (e2[c] * du1 - e1[c] * du2) * r;
                        }
                    }
                };
                if (!indices.isEmpty()) {
                    for (int i = 0; i + 2 < indices.size(); i += 3)
                        addTriangle(indices[i], indices[i + 1], indices[i + 2]);
                } else {
                    for (int i = 0; i + 2 < vertexSourceCount; i += 3)
                        addTriangle(unsigned(i), unsigned(i + 1), unsigned(i + 2));
                }
                generatedTangents.fill(0.0f, vertexSourceCount * 4);
                for (int i = 0; i < vertexSourceCount; ++i) {
                    float n[3];
                    sourceNormal(unsigned(i), n);
                    float *t = &tangentSum[i * 3];
                    const float d = n[0] * t[0] + n[1] * t[1] + n[2] * t[2];
                    float o[3] = {t[0] - n[0] * d, t[1] - n[1] * d, t[2] - n[2] * d};
                    float length = std::sqrt(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]);
                    if (length < 1e-8f) {
                        // Any direction across the normal.
                        const float axis[3] = {std::abs(n[0]) < 0.9f ? 1.0f : 0.0f,
                                               std::abs(n[0]) < 0.9f ? 0.0f : 1.0f, 0.0f};
                        const float e = n[0] * axis[0] + n[1] * axis[1];
                        o[0] = axis[0] - n[0] * e; o[1] = axis[1] - n[1] * e; o[2] = -n[2] * e;
                        length = std::sqrt(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]);
                    }
                    const float *b = &bitangentSum[i * 3];
                    const float cross[3] = {n[1] * o[2] - n[2] * o[1], n[2] * o[0] - n[0] * o[2],
                                            n[0] * o[1] - n[1] * o[0]};
                    // The bitangent towards decreasing v (up the image: the
                    // map's +Y), as Blender bakes and glTF stores it; the
                    // gradient sums point down the image (Khronos
                    // NormalTangentTest: its maps read as dents otherwise).
                    const float handedness = cross[0] * b[0] + cross[1] * b[1] + cross[2] * b[2] < 0.0f
                            ? 1.0f : -1.0f;
                    for (int c = 0; c < 3; ++c)
                        generatedTangents[i * 4 + c] = length > 0.0f ? o[c] / length : 0.0f;
                    generatedTangents[i * 4 + 3] = handedness;
                }
            }

            const int stride = skinned ? RenderItem::PBR_SKINNED : RenderItem::PBR;
            std::vector<float> vertices(size_t(outVertCount) * stride);
            QVector<float> skinMargin(skinsOfMesh.size(), 0.0f);
            for (int outIndex = 0; outIndex < outVertCount; outIndex++) {
                const unsigned int srcIndex = indexedDraw ? sourceOf[size_t(outIndex)] : unsigned(outIndex);
                float *vertex = &vertices[size_t(outIndex) * stride];
                // Position, normal, texture coordinates, alpha.
                readPosition(posView, srcIndex, vertex);
                sourceNormal(srcIndex, vertex + 3);
                if (hasUV)
                    readCoordinates(uvView, srcIndex, vertex + 6);
                // TSRE's texture upload path keeps Qt's scanline order (top-to-bottom).
                // This matches glTF sample assets without any extra UV flipping here.
                vertex[8] = mat.alphaAttr;
                // Tangent with handedness, second texture coordinates, colour.
                float *tangent = vertex + 9;
                tangent[0] = 1.0f; tangent[3] = 1.0f;
                if (hasTangents) {
                    readAttribute(tangentView, srcIndex, 4, tangent, legacyNormalized);
                    // Quantized: a unit vector again, w its sign.
                    if (tangentView.componentType != 5126) {
                        normalizeDirection(tangent);
                        tangent[3] = tangent[3] < 0.0f ? -1.0f : 1.0f;
                    }
                } else if (!generatedTangents.isEmpty() && (int)srcIndex < vertexSourceCount)
                    std::copy(&generatedTangents[int(srcIndex) * 4], &generatedTangents[int(srcIndex) * 4] + 4, tangent);
                if (hasUV1)
                    readCoordinates(uv1View, srcIndex, vertex + 13);
                float *color = vertex + 15;
                color[0] = color[1] = color[2] = color[3] = 1.0f;
                if (hasColors)
                    readVector(colorView, srcIndex, colorView.componentCount, color);
                if (skinned) {
                    // Joint indices as floats (exact), weights summing to 1;
                    // a joint the skin lacks weighs nothing.
                    float *joints = vertex + 19;
                    float *weights = vertex + 23;
                    float sum = 0.0f;
                    if ((int)srcIndex < jointView.count && (int)srcIndex < weightView.count) {
                        const char *j = jointView.data + int(srcIndex) * jointView.stride;
                        const int jointSize = componentByteSize(jointView.componentType);
                        readVector(weightView, srcIndex, 4, weights);
                        for (int c = 0; c < 4; ++c) {
                            joints[c] = readComponentAsFloat(j + c * jointSize, jointView.componentType, false);
                            if (joints[c] < 0.0f || int(joints[c]) >= skinJoints) {
                                joints[c] = 0.0f;
                                weights[c] = 0.0f;
                            }
                            weights[c] = std::max(0.0f, weights[c]);
                            sum += weights[c];
                        }
                    }
                    if (sum > 0.0f) {
                        for (int c = 0; c < 4; ++c)
                            weights[c] /= sum;
                    } else {
                        joints[0] = joints[1] = joints[2] = joints[3] = 0.0f;
                        weights[0] = 1.0f;
                        weights[1] = weights[2] = weights[3] = 0.0f;
                    }
                    for (int k = 0; k < skinsOfMesh.size(); ++k) {
                        const QVector<float> &binds = bindPositions[skinsOfMesh[k]];
                        for (int c = 0; c < 4; ++c) {
                            const int joint = int(joints[c]);
                            if (weights[c] <= 0.0f || joint * 3 + 2 >= binds.size())
                                continue;
                            const float dx = vertex[0] - binds[joint * 3], dy = vertex[1] - binds[joint * 3 + 1],
                                    dz = vertex[2] - binds[joint * 3 + 2];
                            skinMargin[k] = std::max(skinMargin[k], std::sqrt(dx * dx + dy * dy + dz * dz));
                        }
                    }
                }
            }

            MeshPrimitiveGpu* gpuPrim = new MeshPrimitiveGpu();
            gpuPrim->material = mat;
            gpuPrim->vertCount = outVertCount;
            gpuPrim->indexed = indexedDraw;
            gpuPrim->indexCount = int(drawIndices.size());
            // The triangle list for readers wanting one (skinned sources).
            auto expanded = [&]() {
                if (!indexedDraw)
                    return vertices;
                std::vector<float> list(drawIndices.size() * size_t(stride));
                for (size_t i = 0; i < drawIndices.size(); ++i)
                    std::copy_n(vertices.begin() + size_t(drawIndices[i]) * stride, stride,
                                list.begin() + i * size_t(stride));
                return list;
            };
            if (skinned) {
                gpuPrim->skinned = true;
                for (int k = 0; k < skinsOfMesh.size(); ++k)
                    gpuPrim->skinMargins.insert(skinsOfMesh[k], skinMargin[k]);
            }
            if (outVertCount > 0) {
                float low[3] = {vertices[0], vertices[1], vertices[2]};
                float high[3] = {low[0], low[1], low[2]};
                for (int i = 1; i < outVertCount; ++i)
                    for (int c = 0; c < 3; ++c) {
                        low[c] = std::min(low[c], vertices[size_t(i) * stride + c]);
                        high[c] = std::max(high[c], vertices[size_t(i) * stride + c]);
                    }
                float radius = 0.0f;
                for (int c = 0; c < 3; ++c)
                    gpuPrim->boundCenter[c] = 0.5f * (low[c] + high[c]);
                for (int i = 0; i < outVertCount; ++i) {
                    float distance = 0.0f;
                    for (int c = 0; c < 3; ++c) {
                        const float delta = vertices[size_t(i) * stride + c] - gpuPrim->boundCenter[c];
                        distance += delta * delta;
                    }
                    radius = std::max(radius, distance);
                }
                gpuPrim->boundRadius = std::sqrt(radius);
            }

            // Triangles only (readTriangles): the positions, unskinned.
            if (cpuTriangles && !skinned) {
                std::vector<float> &kept = keptPositions[qint64(mi) << 32 | qint64(mesh->primitives.size())];
                for (int i = 0; i < cornerCount; ++i) {
                    const size_t v = indexedDraw ? size_t(drawIndices[size_t(i)]) : size_t(i);
                    kept.insert(kept.end(), vertices.begin() + v * stride, vertices.begin() + v * stride + 3);
                }
                if (cpuVertices)
                    keptVertices[qint64(mi) << 32 | qint64(mesh->primitives.size())] = expanded();
            }

            // Emissive surfaces light their surroundings (task 21). A map
            // that cannot be read gives no light rather than a guess.
            if (!cpuTriangles && prim.material >= 0 && prim.material < model.materials.size()
                    && !model.materials[prim.material].unlit) {
                const GltfMaterial &srcMat = model.materials[prim.material];
                EmissiveEmitters::Surface surface;
                surface.vertices = vertices.data();
                surface.vertexCount = outVertCount;
                surface.stride = stride;
                if (meshUnits.value(mi) > 0.0f)
                    surface.unit = meshUnits[mi];
                if (indexedDraw) {
                    surface.indices = drawIndices.data();
                    surface.indexCount = int(drawIndices.size());
                }
                std::copy(srcMat.emissiveFactor, srcMat.emissiveFactor + 3, surface.emissive);
                bool readable = true;
                if (srcMat.emissiveTexture.index >= 0) {
                    surface.map = emissiveImage(srcMat.emissiveTexture.index);
                    surface.uvOffset = srcMat.emissiveTexture.texCoord == 1 ? 13 : 6;
                    std::copy(srcMat.emissiveTexture.transform, srcMat.emissiveTexture.transform + 6,
                              surface.uvTransform);
                    readable = surface.map != nullptr;
                }
                if (readable)
                    gpuPrim->lights = EmissiveEmitters::extract(surface);
            }

            if (skinned && keepSkinned) {
                SkinnedSource::Primitive kept;
                kept.vertices = expanded();
                if (prim.material >= 0 && prim.material < model.materials.size()) {
                    const GltfMaterial &srcMat = model.materials[prim.material];
                    std::copy(srcMat.baseColorFactor, srcMat.baseColorFactor + 4, kept.baseColor);
                    kept.alphaCutoff = mat.surface == RenderItem::SURFACE_ALPHA_TEST ? mat.pbr.alphaCutoff : -1.0f;
                    kept.normalScale = srcMat.normalScale;
                    kept.roughness = srcMat.roughnessFactor;
                    kept.metallic = srcMat.metallicFactor;
                    kept.color = imageOf(srcMat.baseColorTexture.index);
                    kept.normal = imageOf(srcMat.normalTexture.index);
                }
                keptSkinned.insert(qint64(mi) << 32 | qint64(mesh->primitives.size()), std::move(kept));
            }

            MeshData meshData;
            meshData.layout = skinned ? RenderItem::PBR_SKINNED : RenderItem::PBR;
            if (indexedDraw)
                gpuPrim->indexType = Meshes::setIndices(meshData, drawIndices, size_t(outVertCount));
            meshData.vertices = std::move(vertices);
            gpuPrim->mesh = Meshes::create(std::move(meshData));

            mesh->primitives.push_back(gpuPrim);
        }
    }

    // Punctual lights in shape space: at the node's origin, spots pointing
    // along its -Z. glTF intensity is in candela; see RenderItem::Light.
    // Those of the most detailed level stay at every level.
    shapeLights.clear();
    extension = model.defaultScene >= 0 && model.defaultScene < model.scenes.size()
            ? ShapeLod::extensionFrom(model.scenes[model.defaultScene].distanceLevelExtension)
            : ShapeLod::Extension::Default;
    schedule = model.defaultScene >= 0 && model.defaultScene < model.scenes.size()
            ? ShapeLights::scheduleFrom(model.scenes[model.defaultScene].lightSchedule)
            : ShapeLights::Schedule::Default;
    walkRole = model.defaultScene >= 0 && model.defaultScene < model.scenes.size()
            ? model.scenes[model.defaultScene].walk : QString();
    for (int ni = 0; ni < model.nodes.size(); ni++) {
        if (!lods.drawn[ni] || lods.level[ni] > 0) continue;
        const int index = model.nodes[ni].light;
        if (index < 0 || index >= model.lights.size() || !model.lights[index].supported
                || ni >= nodeWorldMatrices.size() || nodeWorldMatrices[ni] == nullptr)
            continue;
        const GltfLight &source = model.lights[index];
        const float *m = nodeWorldMatrices[ni];
        // At the node's origin, shining along its -Z; drawn as an .sd
        // light (ShapeLights::Drawn), its radius 0.05 m.
        ShapeLights::Light named;
        named.name = source.name;
        named.bindName = source.bindName;
        named.on = source.on;
        named.carRole = source.carRole;
        named.viewDistance = source.viewDistance;
        named.shadows = source.shadows;
        named.ambient = source.ambient;
        named.ambientRange = source.ambientRange;
        named.ambientColored = source.ambientColored;
        std::copy(source.ambientColor, source.ambientColor + 3, named.ambientColor);
        named.type = source.spot ? ShapeLights::Light::Type::Spot : ShapeLights::Light::Type::Point;
        float length = 0.0f;
        for (int c = 0; c < 3; ++c) {
            named.position[c] = m[12 + c];
            named.direction[c] = -m[8 + c];
            length += named.direction[c] * named.direction[c];
        }
        length = std::sqrt(length);
        for (float &c : named.direction)
            c = length > 0.0f ? c / length : 0.0f;
        std::copy(source.color, source.color + 3, named.color);
        named.intensity = source.intensity;
        named.range = source.range;
        named.innerCone = source.innerCone;
        named.outerCone = source.outerCone;
        shapeLights.push_back(named);
    }

    // Build draw units from the drawn nodes referencing meshes.
    drawUnits.clear();
    for (int ni = 0; ni < model.nodes.size(); ni++) {
        if (!lods.drawn[ni]) continue;
        const int meshIndex = model.nodes[ni].mesh;
        if (meshIndex < 0 || meshIndex >= meshes.size()) continue;
        MeshGpu* mesh = meshes[meshIndex];
        if (mesh == nullptr) continue;
        for (int pi = 0; pi < mesh->primitives.size(); pi++) {
            DrawUnit unit;
            unit.nodeIndex = ni;
            unit.meshIndex = meshIndex;
            unit.primitiveIndex = pi;
            unit.enabled = true;
            unit.level = lods.level[ni];
            unit.lastLevel = lods.lastLevel[ni];
            // Its skin when the primitive was built for it (task humans 02).
            const int nodeSkin = model.nodes[ni].skin;
            if (nodeSkin >= 0 && mesh->primitives[pi]->skinMargins.contains(nodeSkin))
                unit.skin = nodeSkin;
            drawUnits.push_back(unit);
        }
    }

    // Triangles only (readTriangles): level 0's unskinned primitives, placed
    // by their nodes.
    cpuTriangleData.clear();
    cpuParts.clear();
    if (cpuTriangles) {
        // By node and surface too (cpuTriangleParts).
        std::map<std::pair<int, int>, size_t> partOf;
        for (const DrawUnit &unit : drawUnits) {
            const auto kept = keptPositions.constFind(qint64(unit.meshIndex) << 32 | qint64(unit.primitiveIndex));
            if (unit.skin >= 0 || unit.frame >= 0 || !unit.drawnAt(0) || kept == keptPositions.constEnd()
                    || unit.nodeIndex < 0 || unit.nodeIndex >= nodeWorldMatrices.size())
                continue;
            const float *m = nodeWorldMatrices[unit.nodeIndex];
            const std::vector<float> &p = kept.value();
            const size_t first = cpuTriangleData.size();
            for (size_t i = 0; i + 2 < p.size(); i += 3)
                for (int r = 0; r < 3; ++r)
                    cpuTriangleData.push_back(m[r] * p[i] + m[4 + r] * p[i + 1] + m[8 + r] * p[i + 2] + m[12 + r]);
            int surface = RenderItem::SURFACE_OPAQUE;
            if (unit.meshIndex >= 0 && unit.meshIndex < meshes.size() && meshes[unit.meshIndex] != nullptr
                    && unit.primitiveIndex >= 0 && unit.primitiveIndex < meshes[unit.meshIndex]->primitives.size())
                surface = meshes[unit.meshIndex]->primitives[unit.primitiveIndex]->material.surface;
            // A decode leaf's triangles belong to its parent (task shapes 23).
            const GltfNode &drawing = model.nodes[unit.nodeIndex];
            const int parent = nodeParents.value(unit.nodeIndex, -1);
            const int owner = decodeLeaf(drawing.name, parent, !drawing.children.isEmpty(), drawing.mesh >= 0)
                    ? parent : unit.nodeIndex;
            const auto key = std::make_pair(owner, surface);
            auto found = partOf.find(key);
            if (found == partOf.end()) {
                found = partOf.emplace(key, cpuParts.size()).first;
                cpuParts.emplace_back();
                cpuParts.back().surface = surface == RenderItem::SURFACE_BLENDED ? TrianglePart::Surface::Blended
                        : surface == RenderItem::SURFACE_ALPHA_TEST ? TrianglePart::Surface::AlphaTest
                                                                    : TrianglePart::Surface::Opaque;
            }
            std::vector<float> &into = cpuParts[found->second].triangles;
            into.insert(into.end(), cpuTriangleData.begin() + long(first), cpuTriangleData.end());
        }
    }

    // readPrimitives: level 0's unskinned primitives, per node drawing one,
    // the placements of a mesh sharing its vertices.
    cpuPrimitiveData.clear();
    if (cpuVertices) {
        QHash<qint64, std::shared_ptr<const std::vector<float>>> shared;
        for (const DrawUnit &unit : drawUnits) {
            const qint64 key = qint64(unit.meshIndex) << 32 | qint64(unit.primitiveIndex);
            const auto kept = keptVertices.find(key);
            if (unit.skin >= 0 || unit.frame >= 0 || !unit.drawnAt(0) || kept == keptVertices.end()
                    || unit.nodeIndex < 0 || unit.nodeIndex >= nodeWorldMatrices.size()
                    || nodeWorldMatrices[unit.nodeIndex] == nullptr)
                continue;
            std::shared_ptr<const std::vector<float>> &vertices = shared[key];
            if (!vertices)
                vertices = std::make_shared<const std::vector<float>>(std::move(kept.value()));
            CpuPrimitive primitive;
            primitive.node = unit.nodeIndex;
            const GltfNode &drawing = model.nodes[unit.nodeIndex];
            const int parent = nodeParents.value(unit.nodeIndex, -1);
            primitive.owner = decodeLeaf(drawing.name, parent, !drawing.children.isEmpty(), drawing.mesh >= 0)
                    ? parent : unit.nodeIndex;
            primitive.mesh = unit.meshIndex;
            primitive.primitive = unit.primitiveIndex;
            std::copy(nodeWorldMatrices[unit.nodeIndex], nodeWorldMatrices[unit.nodeIndex] + 16, primitive.matrix);
            primitive.vertices = vertices;
            cpuPrimitiveData.push_back(std::move(primitive));
        }
    }

    // The kept level's skinned primitives (task humans 03).
    bakeSource.reset();
    if (!keptSkinned.isEmpty()) {
        auto source = std::make_shared<SkinnedSource>();
        // The level baked from: the most detailed with at most 4000
        // triangles (humans-gen's full set: its 3k level 1; its basic set,
        // without the 15k level: its level 0), else the coarsest.
        const int levels = std::max(lodLevels, 1);
        source->level = levels - 1;
        for (int level = 0; level < levels; ++level) {
            size_t floats = 0;
            for (const DrawUnit &unit : drawUnits) {
                const auto kept = keptSkinned.constFind(qint64(unit.meshIndex) << 32 | qint64(unit.primitiveIndex));
                if (unit.skin >= 0 && unit.drawnAt(level) && kept != keptSkinned.constEnd())
                    floats += kept.value().vertices.size();
            }
            const size_t triangles = floats / (size_t(RenderItem::PBR_SKINNED) * 3);
            if (triangles > 0 && triangles <= 4000) {
                source->level = level;
                break;
            }
        }
        for (const DrawUnit &unit : drawUnits) {
            const auto kept = keptSkinned.constFind(qint64(unit.meshIndex) << 32 | qint64(unit.primitiveIndex));
            if (unit.skin < 0 || !unit.drawnAt(source->level) || kept == keptSkinned.constEnd())
                continue;
            source->primitives.push_back(kept.value());
            source->primitives.back().skin = unit.skin;
        }
        if (!source->primitives.empty())
            bakeSource = source;
    }

    // Compute world-space (shape-local) bounds by transforming mesh AABB corners by node world matrices;
    // of the most detailed level, which the screen coverage measures.
    float globalMin[3] = {1e30f, 1e30f, 1e30f};
    float globalMax[3] = {-1e30f, -1e30f, -1e30f};
    bool hasAnyBounds = false;
    // Skinned meshes (task humans 02): their skin's joints in the rest
    // pose, widened by the farthest a vertex lies from a joint moving it
    // (their vertices are in the skeleton's bind space, which the skeleton
    // may turn: CesiumMan's is Z-up).
    std::shared_ptr<SkeletalAnimation::Pose> restPose;
    if (rig) {
        restPose = rig->newPose();
        rig->evaluate(*restPose, nullptr, 0);
    }

    for (int ni = 0; ni < model.nodes.size(); ni++) {
        if (!lods.drawn[ni] || lods.level[ni] > 0) continue;
        const int meshIndex = model.nodes[ni].mesh;
        if (meshIndex < 0 || meshIndex >= meshes.size()) continue;
        MeshGpu* mesh = meshes[meshIndex];
        if (mesh == nullptr || !mesh->hasBounds) continue;
        if (ni < 0 || ni >= nodeWorldMatrices.size()) continue;
        float* m = nodeWorldMatrices[ni];
        if (m == nullptr) continue;
        // A skinned mesh's vertices are in the skeleton's space already: its
        // node's transform does not move them (glTF).
        const int skin = model.nodes[ni].skin;
        if (rig && skin >= 0 && skin < rig->skinCount()) {
            float margin = 0.0f;
            for (const MeshPrimitiveGpu *prim : mesh->primitives)
                margin = std::max(margin, prim->skinMargins.value(skin));
            for (int joint : rig->skin(skin).joints) {
                const float *j = rig->nodeMatrix(*restPose, joint);
                if (j == nullptr)
                    continue;
                hasAnyBounds = true;
                for (int c = 0; c < 3; ++c) {
                    globalMin[c] = std::min(globalMin[c], j[12 + c] - margin);
                    globalMax[c] = std::max(globalMax[c], j[12 + c] + margin);
                }
            }
            continue;
        }

        const float minx = mesh->min[0], miny = mesh->min[1], minz = mesh->min[2];
        const float maxx = mesh->max[0], maxy = mesh->max[1], maxz = mesh->max[2];

        const float corners[8][3] = {
            {minx, miny, minz}, {minx, miny, maxz}, {minx, maxy, minz}, {minx, maxy, maxz},
            {maxx, miny, minz}, {maxx, miny, maxz}, {maxx, maxy, minz}, {maxx, maxy, maxz}
        };

        for (int c = 0; c < 8; c++) {
            float in[3] = {corners[c][0], corners[c][1], corners[c][2]};
            float out[3];
            Vec3::transformMat4(out, in, m);
            hasAnyBounds = true;
            if (out[0] < globalMin[0]) globalMin[0] = out[0];
            if (out[1] < globalMin[1]) globalMin[1] = out[1];
            if (out[2] < globalMin[2]) globalMin[2] = out[2];
            if (out[0] > globalMax[0]) globalMax[0] = out[0];
            if (out[1] > globalMax[1]) globalMax[1] = out[1];
            if (out[2] > globalMax[2]) globalMax[2] = out[2];
        }
    }

    if (!hasAnyBounds) {
        globalMin[0] = globalMin[1] = globalMin[2] = 0.0f;
        globalMax[0] = globalMax[1] = globalMax[2] = 0.0f;
    }

    bound[0] = globalMax[0];
    bound[1] = globalMin[0];
    bound[2] = globalMax[1];
    bound[3] = globalMin[1];
    bound[4] = globalMax[2];
    bound[5] = globalMin[2];

    const float dx = bound[0] - bound[1];
    const float dy = bound[2] - bound[3];
    const float dz = bound[4] - bound[5];
    size = std::sqrt(dx * dx + dy * dy + dz * dz);

    return true;
}

// Mipmaps of glTF shapes' textures: 0 none (as MSTS shapes), 1 plain, 2 also
// cutout colour textures keeping their coverage (Texture::coverageCutoff).
// Shapes with an impostor (trees) get 2: their foliage faces the view, so
// mipmaps cost no blur at grazing angles and keep it from thinning out far
// away. Skinned shapes (humans, task humans 03) get 2 as well: small, detailed
// and seen from afar, they shimmer without (hair and lashes are cutouts). The
// others none, until decided. TSRE_GLTF_MIPMAPS (read once) sets one mode for
// every glTF shape, for comparisons.
static int gltfMipmaps(bool impostorOrSkinned) {
    static const int forced = qEnvironmentVariableIsSet("TSRE_GLTF_MIPMAPS")
            ? qBound(0, qEnvironmentVariableIntValue("TSRE_GLTF_MIPMAPS"), 2) : -1;
    return forced >= 0 ? forced : impostorOrSkinned ? 2 : 0;
}

void GltfShape::syncTextureAddresses() {
    if (loaded != 1) {
        return;
    }
    const int mipmaps = gltfMipmaps(impostorLevel >= 0 || (rig != nullptr && rig->skinCount() > 0));

    for (MeshGpu* mesh : meshes) {
        if (mesh == nullptr) continue;
        for (MeshPrimitiveGpu* prim : mesh->primitives) {
            if (prim == nullptr) continue;
            if (!prim->material.hasTexture) continue;
            if (prim->material.texId < 0) continue;

            auto it = TexLib::mtex.find(prim->material.texId);
            Texture* t = (it == TexLib::mtex.end()) ? nullptr : it->second;
            if (t == nullptr) {
                requiresUpdate = true;
                prim->material.texAddr = -1;
                continue;
            }

            if (t->missing || t->error) {
                requiresUpdate = true;
                prim->material.texAddr = -1;
                continue;
            }

            TexLib::reloadReleased(t);
            if (!t->loaded) {
                requiresUpdate = true;
                continue;
            }

            if (!t->glLoaded) {
                // A cutout colour texture keeps its coverage in its mipmaps.
                if (mipmaps == 2 && prim->material.surface == RenderItem::SURFACE_ALPHA_TEST)
                    t->coverageCutoff = prim->material.pbr.alphaCutoff;
                t->GLTextures(mipmaps > 0);
                requiresUpdate = true;
            }

            if (t->glLoaded && t->tex != nullptr) {
                const unsigned int addr = t->tex[0];
                if (prim->material.texAddr != (int)addr) {
                    prim->material.texAddr = (int)addr;
                    requiresUpdate = true;
                }
            }
        }
    }
    // The other maps with mipmaps too (the renderer uploads them without).
    if (mipmaps == 0)
        return;
    for (MeshGpu *mesh : meshes)
        for (MeshPrimitiveGpu *prim : mesh->primitives)
            for (int id : prim->material.pbr.textures) {
                const auto it = TexLib::mtex.find(id);
                if (id >= 0 && it != TexLib::mtex.end() && it->second != nullptr)
                    TexLib::reloadReleased(it->second);
                if (id >= 0 && it != TexLib::mtex.end() && it->second != nullptr && it->second->loaded
                        && !it->second->glLoaded)
                    it->second->GLTextures(true);
            }
}

unsigned long long GltfShape::getTextureStateHash() const {
    unsigned long long hash = 1469598103934665603ULL; // FNV-1a offset basis
    const unsigned long long prime = 1099511628211ULL;

    hash ^= (unsigned long long)(unsigned int)meshes.size();
    hash *= prime;

    for (const MeshGpu* mesh : meshes) {
        if (mesh == nullptr) continue;
        hash ^= (unsigned long long)(unsigned int)mesh->primitives.size();
        hash *= prime;
        for (const MeshPrimitiveGpu* prim : mesh->primitives) {
            if (prim == nullptr) continue;
            hash ^= (unsigned long long)(unsigned int)prim->material.texId;
            hash *= prime;
            hash ^= (unsigned long long)(unsigned int)prim->material.texAddr;
            hash *= prime;
            hash ^= (unsigned long long)(unsigned int)(prim->material.hasTexture ? 1 : 0);
            hash *= prime;
        }
    }

    return hash;
}
