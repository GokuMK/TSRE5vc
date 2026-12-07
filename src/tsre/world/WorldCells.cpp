/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include "WorldCells.h"
#include <tsre/Game.h>
#include <tsre/fileFunctions/ContentPath.h>
#include <tsre/fileFunctions/RouteFiles.h>
#include <tsre/shape/ComplexShape.h>
#include <tsre/shape/NightTextures.h>
#include <tsre/shape/ShapeLod.h>
#include <tsre/renderer/FrameLog.h>
#include <tsre/texture/AceLib.h>
#include <tsre/texture/DdsLib.h>
#include <tsre/texture/DxtCodec.h>
#include <tsre/texture/Texture.h>
#include <tsre/world/Route.h>
#include <tsre/world/Tile.h>
#include <tsre/world/objects/TrackObj.h>
#include <tsre/world/objects/WorldObj.h>
#include <tsre/renderer/Mesh.h>
#include <tsre/renderer/RenderItem.h>
#include <tsre/renderer/RenderQueue.h>
#include <tsre/renderer/Renderer.h>
#include <tsre/renderer/rhi/RhiContext.h>
#include <tsre/renderer/rhi/RhiTextures.h>
#include <tsre/math3d/GLMatrix.h>
#include <tsre/texture/TextureAlpha.h>
#include <rhi/qrhi.h>
#include <QDebug>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QMutex>
#include <QThreadPool>
#include <QWaitCondition>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace WorldCells {
namespace {

// --- Switches (developer options, read once) ---

struct Switches {
    // On by default (TSRE_CELLS=0: off; the user, 2026-12-08).
    bool on = true;
    bool draw = true;
    bool stats = false;
    // 128 m by default (the Deck: the cube's and the reflection's GPU less
    // than with 256 m, whose cells reach past the cube's 300 m).
    int size = 128;
    // Bake within this distance (m) of the camera; 0: the farthest a view
    // drawing cells draws (the cube's objects, the water's 500 m) and a
    // cell.
    float reach = 0.0f;
    // Cells nearer the camera than this (m) are not drawn, their objects
    // drawn instead (TSRE_CELL_NEAR; 0).
    float nearRadius = 0.0f;
    // Night textures' layers (TSRE_CELL_NIGHT=0: none, to compare).
    bool night = true;
    // The main view draws ready cells whose square lies beyond this (m) in
    // place of their objects (TSRE_CELL_MAIN; 1,024 by default, 0 none).
    float mainDistance = 1024.0f;
    // Shapes baked at the level their objects draw at this distance (m;
    // TSRE_CELL_LEVEL_DISTANCE, 0: the last level): the main view's
    // distance and a metre, else 1,025 m (the user, 2026-12-05).
    float levelDistance = 1025.0f;
    // The main view's blended parts (TSRE_CELL_BLENDED): drawn by their
    // objects ("object", the default; 2: every one cut away in the cell),
    // or cut in the cell at this alpha ("cut", 0.9; "cut:0.5").
    float mainBlendedCut = 2.0f;
    // Objects drawn to this distance (m; TSRE_OBJECT_DISTANCE, Tile.cpp).
    float objectDistance = 0.0f;
};

const Switches &switches() {
    static const Switches s = [] {
        Switches s;
        s.on = qEnvironmentVariable("TSRE_CELLS") != QLatin1String("0");
        s.draw = qEnvironmentVariable("TSRE_CELL_DRAW") != QLatin1String("0");
        s.stats = qEnvironmentVariable("TSRE_CELL_STATS") == QLatin1String("1");
        const int size = qEnvironmentVariableIntValue("TSRE_CELL_SIZE");
        s.size = size == 256 || size == 512 || size == 1024 ? size : 128;
        bool ok = false;
        const float reach = qEnvironmentVariable("TSRE_CELL_REACH").toFloat(&ok);
        s.reach = ok && reach > 0.0f ? reach : 0.0f;
        const float nearRadius = qEnvironmentVariable("TSRE_CELL_NEAR").toFloat(&ok);
        s.nearRadius = ok && nearRadius > 0.0f ? nearRadius : 0.0f;
        s.night = qEnvironmentVariable("TSRE_CELL_NIGHT") != QLatin1String("0");
        const float main = qEnvironmentVariable("TSRE_CELL_MAIN").toFloat(&ok);
        if (ok)
            s.mainDistance = main > 0.0f ? main : 0.0f;
        s.levelDistance = s.mainDistance > 0.0f ? s.mainDistance + 1.0f : 1025.0f;
        const float level = qEnvironmentVariable("TSRE_CELL_LEVEL_DISTANCE").toFloat(&ok);
        if (ok)
            s.levelDistance = std::max(0.0f, level);
        const QString blended = qEnvironmentVariable("TSRE_CELL_BLENDED");
        if (blended.startsWith(QLatin1String("cut"))) {
            const float cut = blended.section(QLatin1Char(':'), 1).toFloat(&ok);
            s.mainBlendedCut = ok && cut > 0.0f && cut <= 1.0f ? cut : 0.9f;
        }
        const float objects = qEnvironmentVariable("TSRE_OBJECT_DISTANCE").toFloat(&ok);
        s.objectDistance = ok && objects > 0.0f ? objects : 0.0f;
        return s;
    }();
    return s;
}

// The layers' side (texels) and the water reflection's object distance
// (RouteEditorGLWidget's WaterReflectionObjectDistance).
constexpr int LayerSide = 128;
constexpr float WaterDistance = 500.0f;
// The secondary views' cut of blended parts (the shadow casters', renderer
// task 49).
constexpr float ViewsBlendedCut = 0.9f;

// Layers in an array texture (a page): the device's limit, at most 1024
// (TSRE_CELL_PAGE_LAYERS to try others); set by the main thread before the
// first bake, read by the bakes (a vertex holds its layer in its page).
std::atomic<int> pageLayers{0};
// Night layers in a page of their own (fewer textures have night ones):
// 256 (5.4 MB), TSRE_CELL_NIGHT_PAGE_LAYERS to try others.
std::atomic<int> nightPageLayers{0};

// Floats a vertex (RenderItem::CELL): position, normal, texture
// coordinates, the layer and surface, the light kind and night layer.
constexpr int VertexFloats = RenderItem::CELL;

qint64 keyOf(int tileX, int tileZ, int i, int j) {
    return (qint64(tileX + 131072) << 40) | (qint64(tileZ + 131072) << 20) | (qint64(i) << 8) | qint64(j);
}

int cellsPerTile() {
    return 2048 / switches().size;
}

// --- Texture layers ---

// A texture's layer: its 128 x 128 copy and mips in BC3, made on a worker
// from the file (as TexLib's loaders read it), uploaded by the main thread.
// Counted by the cells using it; the last frees its index.
struct Layer {
    QString file;
    int refs = 0;
    enum State { Asked, Building, Built, Uploaded, Failed } state = Asked;
    // Uploaded into its page since it was last (re)built.
    bool inPage = false;
    QVector<QByteArray> levels;
    // Its texture's alpha (TextureAlpha::Class), once built.
    unsigned char alpha = TextureAlpha::Unknown;
};

class Layers {
public:
    // The layer of a file, counted once more; claimed: this caller builds it.
    int acquire(const QString &file, bool &claimed) {
        QMutexLocker lock(&mutex);
        bool fresh = false;
        const int index = slotFor(file, fresh);
        claimed = fresh;
        if (fresh)
            layers[size_t(index)].state = Layer::Building;
        return index;
    }
    // The layer of a file, counted once more, built later by whoever claims
    // it (night layers: while night textures are wanted).
    int acquireLater(const QString &file) {
        QMutexLocker lock(&mutex);
        bool fresh = false;
        const int index = slotFor(file, fresh);
        if (fresh)
            asked.emplace_back(index, file);
        return index;
    }
    // Main thread: at most `most` layers asked for, claimed for building.
    std::vector<std::pair<int, QString>> claimAsked(int most) {
        QMutexLocker lock(&mutex);
        std::vector<std::pair<int, QString>> out;
        while (!asked.empty() && int(out.size()) < most) {
            const auto next = asked.front();
            asked.pop_front();
            if (size_t(next.first) >= layers.size())
                continue;
            Layer &layer = layers[size_t(next.first)];
            if (layer.state != Layer::Asked || layer.file != next.second)
                continue;
            layer.state = Layer::Building;
            out.push_back(next);
        }
        return out;
    }
    // A layer's levels built (by the claimer: dropped when the layer was let
    // go meanwhile, or given to another file).
    void built(int index, const QString &file, QVector<QByteArray> levels, bool ok,
               unsigned char alpha = TextureAlpha::Unknown) {
        QMutexLocker lock(&mutex);
        if (size_t(index) >= layers.size())
            return;
        Layer &layer = layers[size_t(index)];
        if (layer.state != Layer::Building || layer.file != file)
            return;
        layer.levels = std::move(levels);
        layer.state = ok ? Layer::Built : Layer::Failed;
        layer.alpha = ok ? alpha : TextureAlpha::Opaque;
        layer.inPage = false;
        if (ok)
            builtBytes += bytesOf(layer.levels);
        builtCondition.wakeAll();
    }
    // A bake's layer's alpha class, waiting while another bake builds it
    // (a bake waits only once it built its own: no two wait on each other).
    unsigned char alphaOf(int index, const QString &file) {
        QMutexLocker lock(&mutex);
        while (size_t(index) < layers.size() && layers[size_t(index)].state == Layer::Building
               && layers[size_t(index)].file == file)
            builtCondition.wait(&mutex);
        if (size_t(index) >= layers.size() || layers[size_t(index)].file != file)
            return TextureAlpha::Unknown;
        return layers[size_t(index)].alpha;
    }
    // Main thread: the layer's levels for its page, once (a failed one
    // gets the grey layer); empty when it is not built yet or already in.
    // The CPU copy goes with them.
    bool takeForPage(int index, QVector<QByteArray> &levels, bool &failed) {
        QMutexLocker lock(&mutex);
        Layer &layer = layers[size_t(index)];
        failed = layer.state == Layer::Failed;
        if (layer.inPage || (layer.state != Layer::Built && !failed))
            return false;
        builtBytes -= bytesOf(layer.levels);
        levels = std::move(layer.levels);
        layer.levels.clear();
        layer.inPage = true;
        if (!failed)
            layer.state = Layer::Uploaded;
        uploadedCount++;
        return true;
    }
    bool inPage(int index) const {
        QMutexLocker lock(&mutex);
        return layers[size_t(index)].inPage;
    }
    int uploaded() const {
        QMutexLocker lock(&mutex);
        return uploadedCount;
    }
    void release(int index) {
        QMutexLocker lock(&mutex);
        Layer &layer = layers[size_t(index)];
        if (--layer.refs > 0)
            return;
        builtBytes -= bytesOf(layer.levels);
        if (layer.inPage)
            uploadedCount--;
        byFile.remove(layer.file);
        layer = Layer();
        unused.push_back(index);
    }
    // Whether every one of these is built (or failed: drawn grey).
    bool ready(const std::vector<int> &indices) const {
        QMutexLocker lock(&mutex);
        for (int index : indices) {
            const Layer::State state = layers[size_t(index)].state;
            if (state == Layer::Asked || state == Layer::Building)
                return false;
        }
        return true;
    }
    int live() const {
        QMutexLocker lock(&mutex);
        return byFile.size();
    }
    qint64 bytes() const {
        QMutexLocker lock(&mutex);
        return builtBytes;
    }
    void clear() {
        QMutexLocker lock(&mutex);
        byFile.clear();
        layers.clear();
        unused.clear();
        asked.clear();
        builtBytes = 0;
        uploadedCount = 0;
    }
private:
    // Under the lock: the file's layer counted once more, or a new one
    // (fresh, state Asked).
    int slotFor(const QString &file, bool &fresh) {
        fresh = false;
        auto found = byFile.constFind(file);
        if (found != byFile.constEnd()) {
            layers[size_t(*found)].refs++;
            return *found;
        }
        int index;
        if (!unused.empty()) {
            index = unused.back();
            unused.pop_back();
        } else {
            index = int(layers.size());
            layers.emplace_back();
        }
        Layer &layer = layers[size_t(index)];
        layer = Layer();
        layer.file = file;
        layer.refs = 1;
        byFile.insert(file, index);
        fresh = true;
        return index;
    }
    static qint64 bytesOf(const QVector<QByteArray> &levels) {
        qint64 sum = 0;
        for (const QByteArray &level : levels)
            sum += level.size();
        return sum;
    }
    mutable QMutex mutex;
    QWaitCondition builtCondition;
    QHash<QString, int> byFile;
    std::vector<Layer> layers;
    std::vector<int> unused;
    std::deque<std::pair<int, QString>> asked;
    qint64 builtBytes = 0;
    int uploadedCount = 0;
};

Layers &layers() {
    static Layers l;
    return l;
}

// The night textures' layers (task 35's, renderer task 55): built while
// night textures are wanted.
Layers &nightLayers() {
    static Layers l;
    return l;
}

// A texture file's layer levels and alpha class: its RGBA levels as the GPU
// takes them for shapes by the user's mipmap settings
// (core.rendering.shapeTextures.*, Texture::shapeRgbaLevels: level 0, then
// the file's mipmaps, ours or improved ones), each of the layer's levels from
// the first whose longer side is within it, stretched square (a non-square
// or small texture's coordinates are 0 to 1 either way); BC3, those under
// 4 x 4 as one block. Far cells then sample the levels their objects do.
bool buildLayer(const QString &file, QVector<QByteArray> &levels, unsigned char &alpha) {
    alpha = TextureAlpha::Unknown;
    Texture texture(file);
    // Texture leaves its raw pixels to the caller: freed on every way out
    // (each layer built leaked its decoded image before).
    struct Pixels {
        Texture &texture;
        ~Pixels() {
            delete[] texture.imageData;
            texture.imageData = nullptr;
        }
    } pixels{texture};
    QString error;
    const QString suffix = QFileInfo(file).suffix().toLower();
    if (suffix == QLatin1String("dds")) {
        if (!DdsLib::load(file, texture, DdsReadOptions(), error))
            return false;
    } else if (suffix == QLatin1String("ace")) {
        AceLoadOptions options;
        options.cpuPixels = true;
        options.stageMipmaps = true;
        if (!AceLib::load(file, texture, options, error))
            return false;
    } else {
        QImage image;
        if (!image.load(file) || image.isNull())
            return false;
        image = image.convertToFormat(QImage::Format_RGBA8888);
        texture.width = image.width();
        texture.height = image.height();
        texture.bytesPerPixel = 4;
        texture.bpp = 32;
        texture.type = 0x1908; // GL_RGBA
        texture.imageSize = image.width() * image.height() * 4;
        texture.imageData = new unsigned char[size_t(texture.imageSize)];
        for (int y = 0; y < image.height(); ++y)
            std::memcpy(texture.imageData + qsizetype(y) * image.width() * 4, image.constScanLine(y),
                        size_t(image.width()) * 4);
        texture.editable = true;
        texture.classifyAlpha();
    }
    QVector<QByteArray> rgba;
    if (texture.width <= 0 || texture.height <= 0 || !texture.shapeRgbaLevels(rgba) || rgba.isEmpty())
        return false;
    alpha = texture.alphaClass.load();
    std::vector<int> widths, heights;
    for (int k = 0, w = texture.width, h = texture.height; k < rgba.size(); ++k) {
        widths.push_back(w);
        heights.push_back(h);
        w = std::max(1, w / 2);
        h = std::max(1, h / 2);
    }
    for (int side = LayerSide; side >= 1; side /= 2) {
        int k = 0;
        while (k + 1 < rgba.size() && std::max(widths[size_t(k)], heights[size_t(k)]) > side)
            ++k;
        if (rgba[k].size() < qsizetype(widths[size_t(k)]) * heights[size_t(k)] * 4)
            return false;
        const QImage level(reinterpret_cast<const uchar *>(rgba[k].constData()), widths[size_t(k)],
                           heights[size_t(k)], widths[size_t(k)] * 4, QImage::Format_RGBA8888);
        const int block = std::max(side, 4);
        const QImage square = level.width() == block && level.height() == block
                ? level : level.scaled(block, block, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        QByteArray blocks;
        if (!DxtCodec::encode(square.constBits(), square.sizeInBytes(), square.width(), square.height(), 4,
                              DxtCodec::Format::Dxt5, true, blocks, error))
            return false;
        levels.push_back(blocks);
    }
    return true;
}

// --- Shapes read for bakes ---

// By file and texture directory, shared by the cells; the least used let go
// past a budget.
class Shapes {
public:
    // At the level drawn at levelDistance with this LOD bias (0: the last).
    std::shared_ptr<const ComplexShape::BakeShape> get(const QString &file, const QString &textures,
                                                       float levelDistance, int lodBias) {
        const QString key = file + QLatin1Char('\n') + textures + QLatin1Char('\n') + QString::number(levelDistance)
                + QLatin1Char('\n') + QString::number(lodBias);
        {
            QMutexLocker lock(&mutex);
            auto found = shapes.find(key);
            if (found != shapes.end()) {
                found->second.used = ++clock;
                return found->second.shape;
            }
        }
        auto shape = std::make_shared<ComplexShape::BakeShape>();
        if (!ComplexShape::readBakeShape(file, textures, -1, *shape, levelDistance, lodBias))
            shape.reset();
        QMutexLocker lock(&mutex);
        Entry &entry = shapes[key];
        if (!entry.shape) {
            entry.shape = shape;
            bytes += shape ? shape->bytes() : 0;
        }
        entry.used = ++clock;
        // Past 256 MB, the least used half let go.
        if (bytes > (qint64(256) << 20)) {
            std::vector<std::pair<quint64, QString>> order;
            for (const auto &e : shapes)
                order.emplace_back(e.second.used, e.first);
            std::sort(order.begin(), order.end());
            for (size_t k = 0; k < order.size() / 2; ++k) {
                auto it = shapes.find(order[k].second);
                bytes -= it->second.shape ? it->second.shape->bytes() : 0;
                shapes.erase(it);
            }
        }
        return entry.shape;
    }
    qint64 size() const {
        QMutexLocker lock(&mutex);
        return bytes;
    }
    void clear() {
        QMutexLocker lock(&mutex);
        shapes.clear();
        bytes = 0;
    }
private:
    struct Entry {
        std::shared_ptr<const ComplexShape::BakeShape> shape;
        quint64 used = 0;
    };
    mutable QMutex mutex;
    std::unordered_map<QString, Entry> shapes;
    quint64 clock = 0;
    qint64 bytes = 0;
};

Shapes &shapes() {
    static Shapes s;
    return s;
}

// --- Bakes ---

// What a cell holds, taken on the main thread: the bake reads only this and
// files.
struct ObjectInput {
    QString shape;
    QString textures;
    // Object to cell space (column-major).
    float matrix[16];
};

struct Input {
    qint64 key = 0;
    quint64 serial = 0;
    int tileX = 0, tileZ = 0, i = 0, j = 0;
    std::vector<ObjectInput> objects;
    // Left out on the main thread, by reason (stats).
    int animated = 0, procedural = 0, repainted = 0, kinds = 0, editing = 0;
    // The main thread's settings: the level's distance (0 the last) and the
    // LOD bias; core.rendering.blendedParts (RenderItem::drawSurface).
    float levelDistance = 0.0f;
    int lodBias = 0, blendedParts = 1;
};

struct Output {
    qint64 key = 0;
    quint64 serial = 0;
    // RenderItem::CELL (VertexFloats a vertex): position, normal, texture
    // coordinates, the layer and surface as one number (codeOf), the light
    // kind and night layer as another (nightCodeOf).
    std::vector<float> vertices;
    std::vector<int> layers, nightLayers;
    // Its vertices by page and night page (-1: none of them has a night
    // layer): page, night page, first vertex, vertices.
    struct Range { int page, nightPage, first, count; };
    std::vector<Range> ranges;
    // Which of the input's objects it holds (the rest stay drawn as before):
    // Baked, and Translucent when one of its blended parts stays blended
    // (its texture partly transparent: the main view's blended mode).
    enum { Baked = 1, Translucent = 2 };
    std::vector<unsigned char> bakedObjects;
    float box[6] = {0, 0, 0, 0, 0, 0};
    int baked = 0, unreadable = 0, notS = 0, displays = 0, emitters = 0, clocks = 0;
    int triangles = 0, vegetationTriangles = 0, blendedTriangles = 0, nightTriangles = 0, newLayers = 0,
        failedLayers = 0;
    // Objects baked at a level before their last (levelDistance).
    int notLast = 0;
    double ms = 0.0, layerMs = 0.0;
};

// A bake's layers let go (day and night).
void releaseLayers(const Output &out) {
    for (int layer : out.layers)
        layers().release(layer);
    for (int layer : out.nightLayers)
        nightLayers().release(layer);
}

// How a part is lit, as MstsMaterials::applyLight lights its packets (the
// cell program reads it from the vertex, StandardFog.fs): by its normals
// (light materials -7 and above), as foliage (-9, -10: unlit, vegetation),
// unlit, unlit at half brightness (-12), self-lit (-8: its texture its own
// night texture, at all hours), self-lit at half bright's strength (-11); lit
// with MSTS specular 25 (-6) and 750 (-7, MstsMaterials::specularPower).
enum LightKind { KindLit = 0, KindFoliage, KindUnlit, KindHalf, KindSelfLit, KindSelfLitHalf, KindSpecular25,
                 KindSpecular750 };
int kindOf(int light) {
    if (light == -6)
        return KindSpecular25;
    if (light == -7)
        return KindSpecular750;
    if (light >= -7)
        return KindLit;
    if (light == -9 || light == -10)
        return KindFoliage;
    if (light == -8)
        return KindSelfLit;
    if (light == -11)
        return KindSelfLitHalf;
    return light == -12 ? KindHalf : KindUnlit;
}

// The vertex's layer and surface: layer * 4 + surface (0 opaque, 1
// alpha-tested at 0.51, 2 blended: cut at the view's alpha, the secondary
// views' 0.9 as the shadow casters, renderer task 49's rules). Exact in a
// float.
enum SurfaceCode { CodeOpaque = 0, CodeAlphaTest = 1, CodeBlended = 2 };
float codeOf(int layer, int code) {
    return float(layer * 4 + code);
}
int surfaceCodeOf(ComplexShape::TrianglePart::Surface surface) {
    return surface == ComplexShape::TrianglePart::Surface::Opaque ? CodeOpaque
            : surface == ComplexShape::TrianglePart::Surface::AlphaTest ? CodeAlphaTest : CodeBlended;
}
// A blended part's surface by its texture's alpha, as its packets draw it
// (RenderItem::drawSurface, core.rendering.blendedParts): no transparent
// texels opaque, binary alpha alpha-tested (2 and up), else blended.
int blendedCodeOf(unsigned char alpha, int blendedParts) {
    if (blendedParts == 0)
        return CodeBlended;
    if (alpha == TextureAlpha::Opaque)
        return CodeOpaque;
    if (alpha == TextureAlpha::Binary && blendedParts >= 2)
        return CodeAlphaTest;
    return CodeBlended;
}

// The vertex's light kind and night layer (in its night page, -1 none):
// (night layer + 1) * 8 + kind. Exact in a float.
float nightCodeOf(int nightLayer, int kind) {
    return float((nightLayer + 1) * 8 + kind);
}

QString textureFile(const QString &asked) {
    if (asked.isEmpty())
        return QString();
    return RouteFiles::textureSource(ContentPath::normalize(asked));
}

void bake(const Input &input, Output &out) {
    QElapsedTimer timer;
    timer.start();
    out.key = input.key;
    out.serial = input.serial;
    std::vector<int> layerSet, nightSet;
    std::vector<std::pair<int, QString>> claimed;
    QHash<QString, int> local, nightLocal;
    bool first = true;
    const int perPage = std::max(1, pageLayers.load());
    const int nightPerPage = std::max(1, nightPageLayers.load());
    // Vertices by page and night page, joined at the end.
    std::map<std::pair<int, int>, std::vector<float>> byPage;
    // Blended parts, their surface set once their layer's alpha is known:
    // their page's vertices from first, how many, their layer (its index in
    // its page, and its file) and object.
    struct BlendedPart {
        std::pair<int, int> page;
        size_t first, vertices;
        int inPage, layer;
        QString file;
        size_t object;
    };
    std::vector<BlendedPart> blended;
    out.bakedObjects.assign(input.objects.size(), 0);
    for (size_t o = 0; o < input.objects.size(); ++o) {
        const ObjectInput &object = input.objects[o];
        const QString suffix = QFileInfo(object.shape).suffix().toLower();
        if (suffix != QLatin1String("s")) {
            out.notS++;
            continue;
        }
        const auto shape = shapes().get(object.shape, object.textures, input.levelDistance, input.lodBias);
        if (!shape) {
            out.unreadable++;
            continue;
        }
        if (shape->displays) { out.displays++; continue; }
        if (shape->emitters) { out.emitters++; continue; }
        if (shape->clock) { out.clocks++; continue; }
        out.baked++;
        out.bakedObjects[o] = Output::Baked;
        if (shape->level < shape->levels - 1)
            out.notLast++;
        const float *m = object.matrix;
        for (const ComplexShape::BakePart &part : shape->parts) {
            int layer = -1;
            const QString file = textureFile(part.texture);
            auto known = local.constFind(file);
            if (known != local.constEnd()) {
                layer = *known;
            } else {
                bool mine = false;
                layer = layers().acquire(file, mine);
                local.insert(file, layer);
                layerSet.push_back(layer);
                if (mine)
                    claimed.emplace_back(layer, file);
            }
            // Its night layer (built later, while night textures are
            // wanted).
            int nightLayer = -1;
            const QString nightFile = switches().night ? textureFile(part.night) : QString();
            if (!nightFile.isEmpty()) {
                auto knownNight = nightLocal.constFind(nightFile);
                if (knownNight != nightLocal.constEnd()) {
                    nightLayer = *knownNight;
                } else {
                    nightLayer = nightLayers().acquireLater(nightFile);
                    nightLocal.insert(nightFile, nightLayer);
                    nightSet.push_back(nightLayer);
                }
            }
            const int page = layer / perPage;
            const int nightPage = nightLayer >= 0 ? nightLayer / nightPerPage : -1;
            std::vector<float> &into = byPage[{page, nightPage}];
            const float code = codeOf(layer % perPage, surfaceCodeOf(part.surface));
            const float nightCode = nightCodeOf(nightLayer >= 0 ? nightLayer % nightPerPage : -1, kindOf(part.light));
            const size_t vertices = part.vertices.size() / 8;
            out.triangles += int(vertices / 3);
            if (nightLayer >= 0)
                out.nightTriangles += int(vertices / 3);
            if (part.vegetation)
                out.vegetationTriangles += int(vertices / 3);
            if (part.surface == ComplexShape::TrianglePart::Surface::Blended)
                blended.push_back({{page, nightPage}, into.size(), vertices, layer % perPage, layer, file, o});
            for (size_t v = 0; v < vertices; ++v) {
                const float *s = part.vertices.data() + v * 8;
                float p[3], n[3];
                for (int r = 0; r < 3; ++r) {
                    p[r] = m[r] * s[0] + m[4 + r] * s[1] + m[8 + r] * s[2] + m[12 + r];
                    n[r] = m[r] * s[3] + m[4 + r] * s[4] + m[8 + r] * s[5];
                }
                const float length = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                if (length > 0.0f)
                    for (float &c : n)
                        c /= length;
                for (int r = 0; r < 3; ++r) {
                    if (first || p[r] < out.box[r])
                        out.box[r] = p[r];
                    if (first || p[r] > out.box[3 + r])
                        out.box[3 + r] = p[r];
                }
                first = false;
                into.insert(into.end(), {p[0], p[1], p[2], n[0], n[1], n[2], s[6], s[7], code, nightCode});
            }
        }
    }
    // The layers this bake was first to ask for, then the blended parts'
    // surfaces by their textures' alpha (another bake's layer waited for).
    QElapsedTimer layerTimer;
    layerTimer.start();
    for (const auto &c : claimed) {
        QVector<QByteArray> levels;
        unsigned char alpha = TextureAlpha::Unknown;
        const bool ok = !c.second.isEmpty() && buildLayer(c.second, levels, alpha);
        if (!ok)
            out.failedLayers++;
        layers().built(c.first, c.second, std::move(levels), ok, alpha);
    }
    out.newLayers = int(claimed.size());
    out.layerMs = layerTimer.nsecsElapsed() / 1e6;
    for (const BlendedPart &part : blended) {
        const int code = blendedCodeOf(layers().alphaOf(part.layer, part.file), input.blendedParts);
        if (code == CodeBlended) {
            out.blendedTriangles += int(part.vertices / 3);
            out.bakedObjects[part.object] |= Output::Translucent;
            continue;
        }
        std::vector<float> &vertices = byPage[part.page];
        const float value = codeOf(part.inPage, code);
        for (size_t v = 0; v < part.vertices; ++v)
            vertices[part.first + v * VertexFloats + 8] = value;
    }
    // Parts without a night layer drawn with a page's that has: one item a
    // page, mostly.
    for (auto it = byPage.begin(); it != byPage.end();) {
        auto withNight = it->first.second < 0 ? byPage.lower_bound({it->first.first, 0}) : byPage.end();
        if (withNight != byPage.end() && withNight->first.first == it->first.first) {
            withNight->second.insert(withNight->second.end(), it->second.begin(), it->second.end());
            it = byPage.erase(it);
        } else {
            ++it;
        }
    }
    for (auto &entry : byPage) {
        if (entry.second.empty())
            continue;
        out.ranges.push_back({entry.first.first, entry.first.second, int(out.vertices.size() / VertexFloats),
                              int(entry.second.size() / VertexFloats)});
        out.vertices.insert(out.vertices.end(), entry.second.begin(), entry.second.end());
        std::vector<float>().swap(entry.second);
    }
    out.layers = std::move(layerSet);
    out.nightLayers = std::move(nightSet);
    out.ms = timer.nsecsElapsed() / 1e6;
}

// --- The cells (main thread) ---

struct Cell {
    enum State { Baking, Baked, Ready };
    State state = Baking;
    int tileX = 0, tileZ = 0, i = 0, j = 0;
    // Its objects (pointers stay valid: tiles and their objects are kept).
    std::vector<WorldObj *> objects;
    std::unique_ptr<Output> output;
    // Drawn: its mesh and an item per page (and night page: each item's,
    // -1 none).
    MeshHandle mesh;
    std::vector<RenderItem *> items;
    std::vector<int> itemNightPages;
    qint64 vertexBytes = 0;
    // Its items given their night pages: all its night layers are in.
    bool nightShown = false;
    // Its bake's (a newer one replaces an older one's output); when it was
    // asked for (WorldObj::clock); after when it is baked again with the
    // objects left out while being edited (0 none).
    quint64 serial = 0;
    qint64 bakedAt = 0;
    qint64 editedUntil = 0;
    // Within the near radius: not drawn, its objects drawn instead.
    bool nearNow = false;
    // Drawn by the main view in place of its objects (TSRE_CELL_MAIN);
    // within the secondary views' reach (pushed for them).
    bool mainFar = false;
    bool inViews = true;
    // Its items' sphere: centre in its own space (x, z from its square's
    // centre), radius; for push()'s look at the main view.
    float sphere[4] = {0.0f, 0.0f, 0.0f, 0.0f};
};

struct Totals {
    int cells = 0;
    qint64 vertices = 0, triangles = 0, nightTriangles = 0;
    int objects = 0, baked = 0;
    double bakeMs = 0.0, layerMs = 0.0;
    // Night layers built (and failed), their time on the workers (ms).
    std::atomic<int> nightBuilt{0}, nightFailed{0};
    std::atomic<qint64> nightNs{0};
    // The main thread's time in frame() and push() (ms), its most a frame.
    double mainMs = 0.0, mainMostMs = 0.0;
};

struct State {
    QThreadPool *pool = nullptr;
    // The pages' array textures (RhiTextures handles), by page; the night
    // layers' likewise.
    std::vector<unsigned int> pages, nightPages;
    bool drawable = false;
    // A grey layer for textures that failed; a black one for night
    // textures that failed (no night light).
    QVector<QByteArray> grey, black;
    QMutex doneMutex;
    std::deque<std::unique_ptr<Output>> done;
    std::unordered_map<qint64, Cell> cells;
    Totals totals;
    QElapsedTimer statsClock;
    // Bumped by clear(): bakes of an earlier route are dropped.
    int generation = 0;
    quint64 serials = 0;
    // Cells to bake again (changed): their keys.
    std::vector<qint64> changed;
    // Since when a cell in reach has not been ready (the time until all
    // are, logged with the stats).
    QElapsedTimer pendingClock;
    int pendingMost = 0;
    // This frame's main-thread time so far (frame, then push).
    double frameMs = 0.0;
    // The LOD bias the cells were baked with (another bakes them again).
    int lodBias = 0;
    bool lodBiasSet = false;
    // The last look for cells to bake: the camera's place then (tile and
    // metres), frames since; again after a move, a while, or a cell let go.
    int scanTileX = 0, scanTileZ = 0;
    float scanX = 0.0f, scanZ = 0.0f;
    int framesSinceScan = 1 << 20;
    bool rescan = true;
    // WorldObj::modifications when the cells' objects were last looked at
    // for edits (every object only after one).
    quint64 modificationsSeen = ~quint64(0);
    // The cells a frame works on, not every cell held (thousands with the
    // main view's at 128 m): baked ones waiting for their layers, ready
    // ones waiting for their night layers, ones with an object left out
    // while it was edited (keys).
    std::vector<qint64> toDraw, nightPending, edited;
    // The cells push() submits (ready, with items, not near the camera, the
    // main view's or within the secondary views' reach), with each cell's
    // use, decided again after a move of DecideMove or when a cell, the
    // night or the near radius changed.
    std::vector<Cell *> pushList;
    bool decide = true;
    bool decidedNight = false;
    int decideTileX = 0, decideTileZ = 0;
    float decideX = 0.0f, decideZ = 0.0f;
    // The main view's vertical field of view (radians) and aspect
    // (setMainView); 0 not known: far cells behind the camera left out only.
    float viewFov = 0.0f, viewAspect = 1.0f;
};

// The camera's move after which push()'s cells and each cell's use are
// decided again: their limits (the main view's distance, the secondary
// views' reach with a cell's margin) move by as much, unseen at 1 km.
constexpr float DecideMove = 8.0f;

State &state() {
    static State s;
    return s;
}

bool forceDrawable = false;

QThreadPool &pool() {
    State &s = state();
    if (s.pool == nullptr) {
        s.pool = new QThreadPool();
        s.pool->setMaxThreadCount(2);
    }
    return *s.pool;
}

// Whether an object goes into its cell (the first test's rules, task 55):
// static shapes and MSTS track shapes, nothing that animates or is drawn
// procedurally or repainted. reason: what left it out.
bool eligible(WorldObj *object, Input &input) {
    if (object == nullptr || !object->loaded || object->fileName.isEmpty())
        return false;
    const int kind = object->typeID;
    if (kind != WorldObj::sstatic && kind != WorldObj::gantry && kind != WorldObj::collideobject
            && kind != WorldObj::trackobj) {
        input.kinds++;
        return false;
    }
    if (object->animates()) {
        input.animated++;
        return false;
    }
    if (!object->tsreRepaint.isEmpty()) {
        input.repainted++;
        return false;
    }
    if (object->recentlyChanged(WorldObj::clock())) {
        input.editing++;
        return false;
    }
    if (kind == WorldObj::trackobj && static_cast<TrackObj *>(object)->drawsProcedurally()) {
        input.procedural++;
        return false;
    }
    return true;
}

// How far the main view draws objects (TSRE_OBJECT_DISTANCE within the far
// plane).
float objectDistance() {
    return switches().objectDistance > 0.0f ? std::min(switches().objectDistance, Game::objectLod) : Game::objectLod;
}

float reach() {
    if (switches().reach > 0.0f)
        return switches().reach;
    float views = std::max(Game::environmentMapObjectDistance, WaterDistance);
    // The main view's cells as far as it draws objects.
    if (switches().mainDistance > 0.0f)
        views = std::max(views, objectDistance());
    return views + float(switches().size);
}

// A tile's objects by the cell they lie in (its matrix, as it is drawn):
// one pass a tile for all its cells' bakes.
std::vector<std::vector<WorldObj *>> objectsByCell(Tile &tile) {
    const int size = switches().size;
    const int count = cellsPerTile();
    std::vector<std::vector<WorldObj *>> byCell(size_t(count * count));
    for (auto &entry : tile.obiekty) {
        WorldObj *object = entry.second;
        if (object == nullptr || !object->loaded)
            continue;
        const int ci = std::clamp(int(std::floor((object->matrix[12] + 1024.0f) / size)), 0, count - 1);
        const int cj = std::clamp(int(std::floor((object->matrix[14] + 1024.0f) / size)), 0, count - 1);
        byCell[size_t(ci * count + cj)].push_back(object);
    }
    return byCell;
}

void startBake(Tile &tile, int i, int j, const std::vector<WorldObj *> &objects,
               std::unordered_map<qint64, Cell> &cells) {
    const int size = switches().size;
    auto input = std::make_shared<Input>();
    input->tileX = tile.x;
    input->tileZ = tile.z;
    input->i = i;
    input->j = j;
    input->key = keyOf(tile.x, tile.z, i, j);
    input->levelDistance = switches().levelDistance;
    input->lodBias = ShapeLod::lodBias();
    input->blendedParts = Game::blendedParts;
    Cell &cell = cells[input->key];
    State &state0 = state();
    input->serial = ++state0.serials;
    cell.serial = input->serial;
    cell.bakedAt = WorldObj::clock();
    cell.editedUntil = 0;
    cell.tileX = tile.x;
    cell.tileZ = tile.z;
    cell.i = i;
    cell.j = j;
    const float originX = -1024.0f + (float(i) + 0.5f) * size;
    const float originZ = -1024.0f + (float(j) + 0.5f) * size;
    const QString textures = ContentPath::normalize(Game::root + "/ROUTES/" + Game::route + "/TEXTURES");
    for (WorldObj *object : objects) {
        const int editingBefore = input->editing;
        if (!eligible(object, *input)) {
            // Baked again a second after its last edit.
            if (input->editing != editingBefore)
                cell.editedUntil = std::max(cell.editedUntil, object->changedAt + 1001);
            continue;
        }
        ObjectInput in;
        in.shape = ContentPath::normalize(QString(object->resPath + "/" + object->fileName).replace('\\', '/'));
        in.textures = textures;
        std::copy(object->matrix, object->matrix + 16, in.matrix);
        in.matrix[12] -= originX;
        in.matrix[14] -= originZ;
        input->objects.push_back(std::move(in));
        cell.objects.push_back(object);
    }
    cell.state = Cell::Baking;
    State &s = state();
    if (cell.editedUntil > 0)
        s.edited.push_back(input->key);
    const int generation = s.generation;
    pool().start([input, generation]() {
        auto out = std::make_unique<Output>();
        bake(*input, *out);
        State &s = state();
        QMutexLocker lock(&s.doneMutex);
        if (generation == s.generation)
            s.done.push_back(std::move(out));
        else
            releaseLayers(*out);
    });
    if (switches().stats)
        qInfo().noquote() << QString("World cell %1 %2 [%3,%4]: %5 objects to bake; left out %6 animated, %7 procedural, "
                                     "%8 repainted, %9 of other kinds, %10 being edited")
                             .arg(tile.x).arg(-tile.z).arg(i).arg(j).arg(input->objects.size())
                             .arg(input->animated).arg(input->procedural).arg(input->repainted).arg(input->kinds)
                             .arg(input->editing);
}

void freeCell(Cell &cell) {
    for (WorldObj *object : cell.objects) {
        object->cellBaked = false;
        object->cellFar = 0;
    }
    cell.mainFar = false;
    for (RenderItem *item : cell.items)
        Renderer::retirePacket(item);
    cell.items.clear();
    if (cell.mesh.valid())
        Meshes::release(cell.mesh);
    cell.itemNightPages.clear();
    cell.nightShown = false;
    if (cell.output)
        releaseLayers(*cell.output);
    cell.output.reset();
}

// Whether cells are drawn (the QRhi renderer, BC3 arrays), and the pages'
// size; on the main thread at the first frame.
void setUp(State &s) {
    static bool done = false;
    if (done)
        return;
    done = true;
    RhiContext *context = RhiContext::instance();
    QRhi *rhi = context != nullptr ? context->rhi() : nullptr;
    int perPage = 1024;
    const int asked = qEnvironmentVariableIntValue("TSRE_CELL_PAGE_LAYERS");
    if (asked > 0)
        perPage = asked;
    if (rhi != nullptr)
        perPage = std::min(perPage, rhi->resourceLimit(QRhi::TextureArraySizeMax));
    pageLayers.store(std::max(1, perPage));
    int nightPerPage = 256;
    const int nightAsked = qEnvironmentVariableIntValue("TSRE_CELL_NIGHT_PAGE_LAYERS");
    if (nightAsked > 0)
        nightPerPage = nightAsked;
    if (rhi != nullptr)
        nightPerPage = std::min(nightPerPage, rhi->resourceLimit(QRhi::TextureArraySizeMax));
    nightPageLayers.store(std::max(1, nightPerPage));
    s.drawable = switches().draw && ((Game::renderBackend != QLatin1String("opengl") && rhi != nullptr
            && rhi->isTextureFormatSupported(QRhiTexture::BC3)) || forceDrawable);
    // The grey layer of textures that failed, the black one of night
    // textures that failed.
    for (const auto &fill : {std::make_pair(QColor(128, 128, 128, 255), &s.grey),
                             std::make_pair(QColor(0, 0, 0, 255), &s.black)}) {
        QImage colour(4, 4, QImage::Format_RGBA8888);
        colour.fill(fill.first);
        QString error;
        for (int side = LayerSide; side >= 1; side /= 2) {
            QByteArray blocks;
            const QImage level = side >= 4 ? colour.scaled(side, side) : colour;
            DxtCodec::encode(level.constBits(), level.sizeInBytes(), level.width(), level.height(), 4,
                             DxtCodec::Format::Dxt5, true, blocks, error);
            fill.second->push_back(blocks);
        }
    }
    qInfo().noquote() << QString("World cells: %1 m, %2 layers a page, %3 night layers a page, %4; shapes at the "
                                 "level drawn at %5 m; the main view: %6")
                         .arg(switches().size).arg(pageLayers.load()).arg(nightPageLayers.load())
                         .arg(s.drawable ? "drawn by the secondary views"
                              : switches().draw ? "off (they cannot be drawn: the OpenGL renderer or no BC3)"
                                                : "baked, not drawn (TSRE_CELL_DRAW=0)")
                         .arg(switches().levelDistance, 0, 'f', 0)
                         .arg(switches().mainDistance <= 0.0f ? QString("objects")
                              : QString("cells beyond %1 m, blended parts %2").arg(switches().mainDistance, 0, 'f', 0)
                                    .arg(switches().mainBlendedCut > 1.0f ? QString("by their objects")
                                         : QString("cut at %1").arg(switches().mainBlendedCut)));
}

// A baked cell drawn: its mesh, an item per page (and night page), its
// objects marked. Its night pages given once its night layers are in.
void makeDrawable(State &s, Cell &cell, bool nearCamera) {
    Output &out = *cell.output;
    if (!out.vertices.empty()) {
        float center[3], radius = 0.0f;
        for (int r = 0; r < 3; ++r) {
            center[r] = 0.5f * (out.box[r] + out.box[3 + r]);
            const float half = 0.5f * (out.box[3 + r] - out.box[r]);
            radius += half * half;
        }
        radius = std::sqrt(radius);
        std::copy(center, center + 3, cell.sphere);
        cell.sphere[3] = radius;
        MeshData data;
        data.format = MeshData::FloatLayout;
        data.layout = RenderItem::CELL;
        cell.vertexBytes = qint64(out.vertices.size()) * 4;
        data.vertices = std::move(out.vertices);
        out.vertices = std::vector<float>();
        cell.mesh = Meshes::create(std::move(data));
        for (const Output::Range &range : out.ranges) {
            auto *item = new RenderItem();
            item->setVertexAttributes(RenderItem::CELL);
            item->mesh.handle = cell.mesh;
            item->mesh.primitive = RenderItem::PRIMITIVE_TRIANGLES;
            item->mesh.first = unsigned(range.first);
            item->mesh.count = unsigned(range.count);
            item->material.surface = RenderItem::SURFACE_ALPHA_TEST;
            item->material.textureId = -1;
            item->enableTextures(s.pages[size_t(range.page)]);
            item->material.textureAlpha = TextureAlpha::Binary;
            item->material.cell = true;
            // Lit by each vertex's light kind (the cell program).
            item->material.lit = true;
            item->setBounds(center, radius);
            cell.items.push_back(item);
            cell.itemNightPages.push_back(range.nightPage);
        }
    }
    cell.state = Cell::Ready;
    cell.nearNow = nearCamera;
    for (size_t o = 0; o < cell.objects.size() && o < out.bakedObjects.size(); ++o)
        if (out.bakedObjects[o])
            cell.objects[o]->cellBaked = !nearCamera;
    if (!out.nightLayers.empty())
        s.nightPending.push_back(keyOf(cell.tileX, cell.tileZ, cell.i, cell.j));
    s.decide = true;
}

// Each key once (a cell baked again while still listed), in their order
// (bakes finish nearest first: the near cells' layers first within the
// budget).
void uniqueKeys(std::vector<qint64> &keys) {
    std::unordered_set<qint64> seen;
    keys.erase(std::remove_if(keys.begin(), keys.end(), [&seen](qint64 key) { return !seen.insert(key).second; }),
               keys.end());
}

} // namespace

bool enabled() {
    return switches().on;
}

bool drawn() {
    return switches().on && switches().draw;
}

int cellSize() {
    return switches().size;
}

void frame(Route &route, const float *playerT, const float *playerW) {
    if (!switches().on)
        return;
    QElapsedTimer mainClock;
    mainClock.start();
    State &s = state();
    setUp(s);
    // Nothing baked where cells cannot be drawn (the OpenGL renderer, no
    // BC3), unless only the bakes are asked for (TSRE_CELL_DRAW=0).
    if (!s.drawable && switches().draw)
        return;
    // Baked again with another LOD bias (their levels).
    const int bias = ShapeLod::lodBias();
    if (s.lodBiasSet && bias != s.lodBias && switches().levelDistance > 0.0f)
        clear();
    s.lodBias = bias;
    s.lodBiasSet = true;
    const int size = switches().size;
    const float within = reach();
    const float freeBeyond = within + 2.0f * size;
    const int count = cellsPerTile();
    // The camera in tile space of its tile.
    const int cameraTileX = int(playerT[0]), cameraTileZ = int(playerT[1]);
    auto distanceTo = [&](int tileX, int tileZ, int i, int j) {
        // From the camera to the cell's square (0 inside).
        const float x0 = float(tileX - cameraTileX) * 2048.0f - 1024.0f + float(i) * size;
        const float z0 = float(tileZ - cameraTileZ) * 2048.0f - 1024.0f + float(j) * size;
        const float dx = std::max({x0 - playerW[0], 0.0f, playerW[0] - (x0 + size)});
        const float dz = std::max({z0 - playerW[2], 0.0f, playerW[2] - (z0 + size)});
        return std::sqrt(dx * dx + dz * dz);
    };
    // Bakes asked for: loaded tiles' cells in reach, nearest first; looked
    // for after the camera moved 32 m, every 15 frames (tiles loading) and
    // after a cell was let go.
    const float movedX = float(cameraTileX - s.scanTileX) * 2048.0f + playerW[0] - s.scanX;
    const float movedZ = float(cameraTileZ - s.scanTileZ) * 2048.0f + playerW[2] - s.scanZ;
    std::vector<std::tuple<float, Tile *, int, int>> wanted;
    bool scanned = false;
    if (s.rescan || ++s.framesSinceScan >= 15 || movedX * movedX + movedZ * movedZ > 32.0f * 32.0f) {
        scanned = true;
        s.rescan = false;
        s.framesSinceScan = 0;
        s.scanTileX = cameraTileX;
        s.scanTileZ = cameraTileZ;
        s.scanX = playerW[0];
        s.scanZ = playerW[2];
        const int tiles = int(std::ceil(within / 2048.0f)) + 1;
        for (int dx = -tiles; dx <= tiles; ++dx)
            for (int dz = -tiles; dz <= tiles; ++dz) {
                Tile *tile = route.tile.value((cameraTileX + dx) * 10000 + cameraTileZ + dz, nullptr);
                if (tile == nullptr || tile->loaded != 1)
                    continue;
                for (int i = 0; i < count; ++i)
                    for (int j = 0; j < count; ++j) {
                        const float distance = distanceTo(tile->x, tile->z, i, j);
                        if (distance > within || s.cells.count(keyOf(tile->x, tile->z, i, j)) != 0)
                            continue;
                        wanted.emplace_back(distance, tile, i, j);
                    }
            }
        std::sort(wanted.begin(), wanted.end(),
                  [](const auto &a, const auto &b) { return std::get<0>(a) < std::get<0>(b); });
        std::unordered_map<Tile *, std::vector<std::vector<WorldObj *>>> byTile;
        for (const auto &w : wanted) {
            Tile *tile = std::get<1>(w);
            auto found = byTile.find(tile);
            if (found == byTile.end())
                found = byTile.emplace(tile, objectsByCell(*tile)).first;
            startBake(*tile, std::get<2>(w), std::get<3>(w),
                      found->second[size_t(std::get<2>(w) * count + std::get<3>(w))], s.cells);
        }
    }
    // Night layers built while night textures are wanted (the sun under 20
    // degrees, task 35), on the bakes' workers, in eights.
    if (s.drawable && NightTextures::frame().wanted) {
        const auto claimed = nightLayers().claimAsked(64);
        for (size_t k = 0; k < claimed.size(); k += 8) {
            std::vector<std::pair<int, QString>> batch(claimed.begin() + k,
                                                       claimed.begin() + std::min(claimed.size(), k + 8));
            pool().start([batch]() {
                for (const auto &layer : batch) {
                    QElapsedTimer timer;
                    timer.start();
                    QVector<QByteArray> levels;
                    unsigned char alpha = TextureAlpha::Unknown;
                    const bool ok = buildLayer(layer.second, levels, alpha);
                    nightLayers().built(layer.first, layer.second, std::move(levels), ok, alpha);
                    Totals &t = state().totals;
                    (ok ? t.nightBuilt : t.nightFailed)++;
                    t.nightNs += timer.nsecsElapsed();
                }
            });
        }
    }
    // Bakes done.
    std::deque<std::unique_ptr<Output>> done;
    {
        QMutexLocker lock(&s.doneMutex);
        done.swap(s.done);
    }
    for (auto &out : done) {
        auto found = s.cells.find(out->key);
        if (found == s.cells.end() || found->second.serial != out->serial) {
            releaseLayers(*out);
            continue;
        }
        Cell &cell = found->second;
        Totals &t = s.totals;
        t.cells++;
        t.vertices += qint64(out->vertices.size() / VertexFloats);
        t.triangles += out->triangles;
        t.nightTriangles += out->nightTriangles;
        t.objects += int(cell.objects.size());
        t.baked += out->baked;
        t.bakeMs += out->ms;
        t.layerMs += out->layerMs;
        if (switches().stats)
            qInfo().noquote() << QString("World cell %1 %2 [%3,%4] baked: %5 of %6 objects (left out %7 not S files, "
                                         "%8 unreadable, %9 with displays, %10 emitters, %11 clocks), %12 triangles "
                                         "(%13 vegetation, %14 blended, %21 with night textures), %15 MB, %16 layers "
                                         "(%17 new, %18 failed), %22 night layers, %19 ms on the worker (layers %20 ms); "
                                         "%23 objects at a level before their last")
                                 .arg(cell.tileX).arg(-cell.tileZ).arg(cell.i).arg(cell.j).arg(out->baked)
                                 .arg(cell.objects.size()).arg(out->notS).arg(out->unreadable).arg(out->displays)
                                 .arg(out->emitters).arg(out->clocks).arg(out->triangles)
                                 .arg(out->vegetationTriangles).arg(out->blendedTriangles)
                                 .arg(out->vertices.size() * 4 / 1048576.0, 0, 'f', 2).arg(out->layers.size())
                                 .arg(out->newLayers).arg(out->failedLayers).arg(out->ms, 0, 'f', 1)
                                 .arg(out->layerMs, 0, 'f', 1).arg(out->nightTriangles)
                                 .arg(out->nightLayers.size()).arg(out->notLast);
        cell.output = std::move(out);
        cell.state = Cell::Baked;
        if (s.drawable)
            s.toDraw.push_back(found->first);
    }
    // Drawn: a baked cell's layers put in their pages (at most 64 a frame,
    // 1.4 MB), then its mesh and items.
    if (s.drawable) {
        const int perPage = pageLayers.load();
        int budget = 64;
        uniqueKeys(s.toDraw);
        std::vector<qint64> waiting;
        for (qint64 key : s.toDraw) {
            auto found = s.cells.find(key);
            if (found == s.cells.end())
                continue;
            Cell &cell = found->second;
            if (cell.state != Cell::Baked || !cell.output)
                continue;
            if (!layers().ready(cell.output->layers)) {
                waiting.push_back(key);
                continue;
            }
            bool all = true;
            for (int layer : cell.output->layers) {
                if (layers().inPage(layer))
                    continue;
                if (budget <= 0) {
                    all = false;
                    break;
                }
                QVector<QByteArray> levels;
                bool failed = false;
                if (!layers().takeForPage(layer, levels, failed)) {
                    all = false;
                    continue;
                }
                const size_t page = size_t(layer / perPage);
                if (s.pages.size() <= page)
                    s.pages.resize(page + 1, 0);
                if (s.pages[page] == 0)
                    s.pages[page] = RhiTextures::createLayerArray(LayerSide, perPage);
                RhiTextures::uploadLayer(s.pages[page], layer % perPage, failed ? s.grey : levels);
                budget--;
            }
            if (all)
                makeDrawable(s, cell, distanceTo(cell.tileX, cell.tileZ, cell.i, cell.j) < switches().nearRadius);
            else
                waiting.push_back(key);
        }
        s.toDraw.swap(waiting);
        // Night layers put in their pages as they are built (by night), the
        // same budget; a cell's items given their night pages once all its
        // night layers are in (until then its texels are not its own).
        if (NightTextures::frame().wanted && !s.nightPending.empty()) {
            const int nightPerPage = nightPageLayers.load();
            uniqueKeys(s.nightPending);
            std::vector<qint64> still;
            for (qint64 key : s.nightPending) {
                auto found = s.cells.find(key);
                if (found == s.cells.end())
                    continue;
                Cell &cell = found->second;
                if (cell.state != Cell::Ready || !cell.output || cell.nightShown || cell.output->nightLayers.empty())
                    continue;
                bool all = true;
                for (int layer : cell.output->nightLayers) {
                    if (nightLayers().inPage(layer))
                        continue;
                    if (budget <= 0) {
                        all = false;
                        break;
                    }
                    QVector<QByteArray> levels;
                    bool failed = false;
                    if (!nightLayers().takeForPage(layer, levels, failed)) {
                        all = false;
                        continue;
                    }
                    const size_t page = size_t(layer / nightPerPage);
                    if (s.nightPages.size() <= page)
                        s.nightPages.resize(page + 1, 0);
                    if (s.nightPages[page] == 0)
                        s.nightPages[page] = RhiTextures::createLayerArray(LayerSide, nightPerPage);
                    RhiTextures::uploadLayer(s.nightPages[page], layer % nightPerPage, failed ? s.black : levels);
                    budget--;
                }
                if (!all) {
                    still.push_back(key);
                    continue;
                }
                cell.nightShown = true;
                s.decide = true;
                for (size_t k = 0; k < cell.items.size() && k < cell.itemNightPages.size(); ++k) {
                    const int page = cell.itemNightPages[k];
                    cell.items[k]->material.nightTextureObject
                            = page >= 0 && size_t(page) < s.nightPages.size() ? s.nightPages[size_t(page)] : 0;
                }
            }
            s.nightPending.swap(still);
        }
    }
    // Changed cells baked again: an object of one moved, edited or gone
    // (WorldObj::changedAt, Tile::deleteObject), or one left out while it
    // was edited settled; their objects drawn as before meanwhile.
    // Their objects looked at only after an edit somewhere (thousands of
    // objects within the main view's cells).
    const qint64 now = WorldObj::clock();
    const bool edited = WorldObj::modifications != s.modificationsSeen;
    s.modificationsSeen = WorldObj::modifications;
    if (edited) {
        for (auto &entry : s.cells) {
            Cell &cell = entry.second;
            bool changed = cell.editedUntil > 0 && now >= cell.editedUntil;
            for (size_t o = 0; !changed && o < cell.objects.size(); ++o)
                changed = !cell.objects[o]->loaded || cell.objects[o]->changedAt > cell.bakedAt;
            if (changed)
                s.changed.push_back(entry.first);
        }
    } else {
        // Without an edit, only the cells waiting for one to settle.
        for (qint64 key : s.edited) {
            auto found = s.cells.find(key);
            if (found != s.cells.end() && found->second.editedUntil > 0 && now >= found->second.editedUntil)
                s.changed.push_back(key);
        }
    }
    for (qint64 key : s.changed) {
        auto found = s.cells.find(key);
        if (found == s.cells.end())
            continue;
        freeCell(found->second);
        s.cells.erase(found);
        s.rescan = true;
        s.decide = true;
    }
    s.changed.clear();
    // Still waiting: those not baked again since (startBake lists them anew).
    s.edited.erase(std::remove_if(s.edited.begin(), s.edited.end(),
                                  [&s](qint64 key) {
                                      auto found = s.cells.find(key);
                                      return found == s.cells.end() || found->second.editedUntil == 0;
                                  }),
                   s.edited.end());
    uniqueKeys(s.edited);
    // Far cells freed, with the look for cells to bake (their margin, two
    // cells, is wider than the moves between looks).
    if (scanned)
        for (auto it = s.cells.begin(); it != s.cells.end();) {
            Cell &cell = it->second;
            if (cell.state != Cell::Baking && distanceTo(cell.tileX, cell.tileZ, cell.i, cell.j) > freeBeyond) {
                freeCell(cell);
                it = s.cells.erase(it);
                s.rescan = true;
                s.decide = true;
            } else {
                ++it;
            }
        }
    // The near radius: cells nearer than it not drawn, their objects drawn.
    if (switches().nearRadius > 0.0f)
        for (auto &entry : s.cells) {
            Cell &cell = entry.second;
            if (cell.state != Cell::Ready || !cell.output)
                continue;
            const bool nearCamera = distanceTo(cell.tileX, cell.tileZ, cell.i, cell.j) < switches().nearRadius;
            if (nearCamera == cell.nearNow)
                continue;
            cell.nearNow = nearCamera;
            s.decide = true;
            for (size_t o = 0; o < cell.objects.size() && o < cell.output->bakedObjects.size(); ++o)
                if (cell.output->bakedObjects[o])
                    cell.objects[o]->cellBaked = !nearCamera;
        }
    // Each cell's use and push()'s cells, decided again after a move of
    // DecideMove or a change (a cell made ready, freed, near or not, its
    // night layers in; dusk or dawn), not every frame.
    // The main view's (TSRE_CELL_MAIN): the ready cells whose square lies
    // beyond its distance, drawn there in place of their objects, which
    // the gather then leaves out (Tile::pushRenderItems: their lights
    // alone, or their partly transparent blended parts alone when their
    // objects draw them). Decided before the gather, as the cells are
    // pushed after it.
    const bool nightWanted = s.drawable && NightTextures::frame().wanted;
    const float decideMovedX = float(cameraTileX - s.decideTileX) * 2048.0f + playerW[0] - s.decideX;
    const float decideMovedZ = float(cameraTileZ - s.decideTileZ) * 2048.0f + playerW[2] - s.decideZ;
    if (s.decide || nightWanted != s.decidedNight
            || decideMovedX * decideMovedX + decideMovedZ * decideMovedZ > DecideMove * DecideMove) {
        s.decide = false;
        s.decidedNight = nightWanted;
        s.decideTileX = cameraTileX;
        s.decideTileZ = cameraTileZ;
        s.decideX = playerW[0];
        s.decideZ = playerW[2];
        s.pushList.clear();
        const bool mainOn = switches().mainDistance > 0.0f;
        const bool blendedByObjects = switches().mainBlendedCut > 1.0f;
        // Not a cell wholly past the object distance (baked ahead of the
        // camera only).
        const float mainFarthest = objectDistance();
        const float viewsReach = std::max(Game::environmentMapObjectDistance, WaterDistance) + float(size);
        for (auto &entry : s.cells) {
            Cell &cell = entry.second;
            if (mainOn) {
                const float distance = distanceTo(cell.tileX, cell.tileZ, cell.i, cell.j);
                cell.inViews = distance <= viewsReach;
                // By night only with its night layers in (its objects show
                // their night textures meanwhile).
                const bool far = cell.state == Cell::Ready && cell.output && !cell.items.empty() && !cell.nearNow
                        && distance >= switches().mainDistance && distance < mainFarthest
                        && (!nightWanted || cell.nightShown || cell.output->nightLayers.empty());
                if (far != cell.mainFar) {
                    cell.mainFar = far;
                    for (size_t o = 0; o < cell.objects.size() && o < cell.output->bakedObjects.size(); ++o) {
                        const unsigned char baked = cell.output->bakedObjects[o];
                        if (baked & Output::Baked)
                            cell.objects[o]->cellFar = !far ? 0
                                    : (blendedByObjects && (baked & Output::Translucent)) ? WorldObj::CellFarBlended
                                                                                           : WorldObj::CellFarLights;
                    }
                }
            }
            if (cell.state == Cell::Ready && !cell.items.empty() && !cell.nearNow && (cell.mainFar || cell.inViews))
                s.pushList.push_back(&cell);
        }
    }
    // The time until every cell in reach is drawn (from a start or a jump:
    // the first frame one in reach is not), with the stats.
    if (switches().stats) {
        int pending = int(wanted.size());
        for (const auto &entry : s.cells) {
            const Cell &cell = entry.second;
            if (cell.state != Cell::Ready && distanceTo(cell.tileX, cell.tileZ, cell.i, cell.j) <= within)
                pending++;
        }
        if (pending > 0 && !s.pendingClock.isValid()) {
            s.pendingClock.start();
            s.pendingMost = 0;
        }
        s.pendingMost = std::max(s.pendingMost, pending);
        if (pending == 0 && s.pendingClock.isValid()) {
            if (switches().stats)
                qInfo().noquote() << QString("World cells: all in reach drawn %1 ms after one was not "
                                             "(at most %2 waiting)")
                                     .arg(s.pendingClock.elapsed()).arg(s.pendingMost);
            s.pendingClock.invalidate();
        }
    }
    // The sums every 10 s.
    if (switches().stats) {
        if (!s.statsClock.isValid())
            s.statsClock.start();
        if (s.statsClock.elapsed() >= 10000) {
            s.statsClock.restart();
            qint64 liveVertices = 0, meshBytes = 0;
            int live = 0, baking = 0, ready = 0;
            for (const auto &entry : s.cells) {
                if (entry.second.output) {
                    live++;
                    liveVertices += qint64(entry.second.output->vertices.size() / VertexFloats);
                } else {
                    baking++;
                }
                if (entry.second.state == Cell::Ready) {
                    ready++;
                    meshBytes += entry.second.vertexBytes;
                }
            }
            int nightShown = 0;
            for (const auto &entry : s.cells)
                nightShown += entry.second.nightShown ? 1 : 0;
            qInfo().noquote() << QString("World cells drawn: %1 ready, meshes %2 MB, %3 layers in %4 pages (%5 MB); "
                                         "%6 night layers in %7 pages (%8 MB), %9 cells with their night")
                                 .arg(ready).arg(meshBytes / 1048576.0, 0, 'f', 1).arg(layers().uploaded())
                                 .arg(s.pages.size())
                                 .arg(double(s.pages.size()) * pageLayers.load() * 21872 / 1048576.0, 0, 'f', 1)
                                 .arg(nightLayers().uploaded()).arg(s.nightPages.size())
                                 .arg(double(s.nightPages.size()) * nightPageLayers.load() * 21872 / 1048576.0, 0, 'f', 1)
                                 .arg(nightShown);
            qInfo().noquote() << QString("World cells: night layers %1 live, built so far %2 (%3 failed), %4 ms on "
                                         "the workers; %5 triangles with night textures; the main thread %6 ms so far "
                                         "(at most %7 ms a frame)")
                                 .arg(nightLayers().live()).arg(s.totals.nightBuilt.load())
                                 .arg(s.totals.nightFailed.load()).arg(s.totals.nightNs.load() / 1e6, 0, 'f', 0)
                                 .arg(s.totals.nightTriangles).arg(s.totals.mainMs, 0, 'f', 0)
                                 .arg(s.totals.mainMostMs, 0, 'f', 1);
            qInfo().noquote() << QString("World cells (%1 m, reach %2 m): %3 live, %4 baking; their vertices %5 MB "
                                         "(40 bytes each); %6 layers %7 MB; shapes read %8 MB; baked so far %9 cells, "
                                         "%10 of %11 objects, %12 triangles, %13 ms on the workers (layers %14 ms)")
                                 .arg(size).arg(within, 0, 'f', 0).arg(live).arg(baking)
                                 .arg(liveVertices * VertexFloats * 4 / 1048576.0, 0, 'f', 1).arg(layers().live())
                                 .arg(layers().bytes() / 1048576.0, 0, 'f', 1)
                                 .arg(shapes().size() / 1048576.0, 0, 'f', 1).arg(s.totals.cells)
                                 .arg(s.totals.baked).arg(s.totals.objects).arg(s.totals.triangles)
                                 .arg(s.totals.bakeMs, 0, 'f', 0).arg(s.totals.layerMs, 0, 'f', 0);
        }
    }
    const double ms = mainClock.nsecsElapsed() / 1e6;
    s.frameMs = ms;
    s.totals.mainMs += ms;
    if (FrameLog::active())
        FrameLog::add(FrameLog::CellsMs, ms);
}

void push(RenderQueue &queue, const float *playerT, const float *playerW, const float *target) {
    State &s = state();
    if (!switches().on || !s.drawable)
        return;
    QElapsedTimer mainClock;
    mainClock.start();
    const int size = switches().size;
    const int cameraTileX = int(playerT[0]), cameraTileZ = int(playerT[1]);
    // The main view's far cells (beyond the secondary views' reach, which
    // look all round) only within its view: a cone round its direction as
    // wide as its corners holds the view's frustum (setMainView). Not known:
    // those wholly behind the camera left out (no other view reaches them).
    float forward[2] = {target[0] - playerW[0], target[2] - playerW[2]};
    const float forwardLength = std::sqrt(forward[0] * forward[0] + forward[1] * forward[1]);
    if (forwardLength > 1e-4f) {
        forward[0] /= forwardLength;
        forward[1] /= forwardLength;
    }
    float look[3] = {target[0] - playerW[0], target[1] - playerW[1], target[2] - playerW[2]};
    const float lookLength = std::sqrt(look[0] * look[0] + look[1] * look[1] + look[2] * look[2]);
    // Half the cone's angle: the frustum's corner, and a degree.
    const float coneHalf = s.viewFov > 0.0f
            ? std::atan(std::tan(0.5f * s.viewFov) * std::sqrt(1.0f + s.viewAspect * s.viewAspect)) + 0.0175f
            : 0.0f;
    // A cell inside the cone when the angle to its centre is at most the
    // cone's and its sphere's own (asin(r / d)) together: cos compared, so
    // under 180 degrees together (the cone at most 89).
    const bool cone = coneHalf > 0.0f && coneHalf < 1.55f && lookLength > 1e-4f;
    const float cosHalf = std::cos(coneHalf), sinHalf = std::sin(coneHalf);
    if (cone)
        for (float &v : look)
            v /= lookLength;
    const float cellRadius = 0.7072f * float(size);
    queue.setShadowCasting(false);
    for (Cell *listed : s.pushList) {
        Cell &cell = *listed;
        const float x = float(cell.tileX - cameraTileX) * 2048.0f - 1024.0f + (float(cell.i) + 0.5f) * size;
        const float z = float(cell.tileZ - cameraTileZ) * 2048.0f - 1024.0f + (float(cell.j) + 0.5f) * size;
        if (!cell.inViews && cone) {
            const float to[3] = {x + cell.sphere[0] - playerW[0], cell.sphere[1] - playerW[1],
                                 z + cell.sphere[2] - playerW[2]};
            const float distance = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
            if (distance > cell.sphere[3]) {
                const float sinOwn = cell.sphere[3] / distance;
                const float cosOwn = std::sqrt(1.0f - sinOwn * sinOwn);
                const float cosTo = (to[0] * look[0] + to[1] * look[1] + to[2] * look[2]) / distance;
                if (cosTo < cosHalf * cosOwn - sinHalf * sinOwn)
                    continue;
            }
        } else if (!cell.inViews && forwardLength > 1e-4f
                   && (x - playerW[0]) * forward[0] + (z - playerW[2]) * forward[1] < -cellRadius) {
            continue;
        }
        // The main view's too beyond its distance (never a shadow map's:
        // QueueRenderer leaves cells out of casters).
        queue.setViewsOnly(!cell.mainFar);
        queue.pushTransform();
        Mat4::translate(queue.transform(), queue.transform(), x, 0.0f, z);
        for (RenderItem *item : cell.items)
            queue.submit(item);
        queue.popTransform();
    }
    queue.setViewsOnly(false);
    queue.setShadowCasting(true);
    // The main thread's time: frame()'s and this, the most a frame.
    const double ms = mainClock.nsecsElapsed() / 1e6;
    s.totals.mainMs += ms;
    s.totals.mainMostMs = std::max(s.totals.mainMostMs, s.frameMs + ms);
    if (FrameLog::active())
        FrameLog::add(FrameLog::CellsMs, ms);
}

void setMainView(float verticalFov, float aspect) {
    State &s = state();
    s.viewFov = verticalFov;
    s.viewAspect = aspect > 0.0f ? aspect : 1.0f;
}

bool baked(const WorldObj &object) {
    return object.cellBaked;
}

float blendedCut(bool secondaryView) {
    return secondaryView ? ViewsBlendedCut : switches().mainBlendedCut;
}

void changed(int tileX, int tileZ, const float *position) {
    if (!switches().on || position == nullptr)
        return;
    const int size = switches().size;
    const int count = cellsPerTile();
    const int i = std::clamp(int(std::floor((position[0] + 1024.0f) / size)), 0, count - 1);
    const int j = std::clamp(int(std::floor((position[2] + 1024.0f) / size)), 0, count - 1);
    state().changed.push_back(keyOf(tileX, tileZ, i, j));
}

void clear() {
    State &s = state();
    s.rescan = true;
    {
        QMutexLocker lock(&s.doneMutex);
        s.generation++;
        for (auto &out : s.done)
            releaseLayers(*out);
        s.done.clear();
    }
    if (s.pool != nullptr)
        s.pool->waitForDone();
    {
        QMutexLocker lock(&s.doneMutex);
        s.done.clear();
    }
    for (auto &entry : s.cells)
        freeCell(entry.second);
    s.cells.clear();
    s.toDraw.clear();
    s.nightPending.clear();
    s.edited.clear();
    s.pushList.clear();
    s.decide = true;
    for (std::vector<unsigned int> *list : {&s.pages, &s.nightPages}) {
        for (unsigned int page : *list)
            if (page != 0)
                RhiTextures::release(page);
        list->clear();
    }
    layers().clear();
    nightLayers().clear();
    shapes().clear();
}

} // namespace WorldCells

namespace WorldCells {

Report report() {
    Report r;
    State &s = state();
    for (const auto &entry : s.cells) {
        const Cell &cell = entry.second;
        r.cells++;
        r.baking += cell.state == Cell::Baking ? 1 : 0;
        r.baked += cell.state == Cell::Baked ? 1 : 0;
        r.ready += cell.state == Cell::Ready ? 1 : 0;
        r.objects += int(cell.objects.size());
        if (cell.output) {
            r.triangles += cell.output->triangles;
            // A flag byte each (Baked, Translucent): the baked ones counted.
            for (unsigned char baked : cell.output->bakedObjects)
                r.bakedObjects += (baked & Output::Baked) ? 1 : 0;
        }
    }
    r.layers = layers().live();
    r.nightLayers = nightLayers().live();
    r.nightLayersIn = nightLayers().uploaded();
    for (const auto &entry : s.cells) {
        const Cell &cell = entry.second;
        r.nightShown += cell.nightShown ? 1 : 0;
        if (cell.state != Cell::Ready)
            continue;
        r.nightCells += cell.output && !cell.output->nightLayers.empty() ? 1 : 0;
        r.items += int(cell.items.size());
        r.cellsWithItems += cell.items.empty() ? 0 : 1;
    }
    r.pages = int(s.pages.size());
    r.nightPages = int(s.nightPages.size());
    for (const auto &entry : s.cells) {
        if (!entry.second.mainFar)
            continue;
        r.mainCells++;
        for (unsigned char baked : entry.second.output->bakedObjects)
            r.mainObjects += (baked & Output::Baked) ? 1 : 0;
    }
    r.bakes = s.serials;
    return r;
}

void drawWithoutRenderer(bool on) {
    forceDrawable = on;
}

} // namespace WorldCells
