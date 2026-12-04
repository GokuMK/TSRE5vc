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
#include <algorithm>
#include <atomic>
#include <cmath>
#include <deque>
#include <memory>
#include <unordered_map>
#include <vector>

namespace WorldCells {
namespace {

// --- Switches (developer options, read once) ---

struct Switches {
    bool on = false;
    bool draw = true;
    bool stats = false;
    int size = 256;
    // Bake within this distance (m) of the camera; 0: the farthest a view
    // drawing cells draws (the cube's objects, the water's 500 m) and a
    // cell.
    float reach = 0.0f;
    // Cells nearer the camera than this (m) are not drawn, their objects
    // drawn instead (TSRE_CELL_NEAR; 0).
    float nearRadius = 0.0f;
};

const Switches &switches() {
    static const Switches s = [] {
        Switches s;
        s.on = qEnvironmentVariable("TSRE_CELLS") == QLatin1String("1");
        s.draw = qEnvironmentVariable("TSRE_CELL_DRAW") != QLatin1String("0");
        s.stats = qEnvironmentVariable("TSRE_CELL_STATS") == QLatin1String("1");
        const int size = qEnvironmentVariableIntValue("TSRE_CELL_SIZE");
        s.size = size == 128 || size == 512 || size == 1024 ? size : 256;
        bool ok = false;
        const float reach = qEnvironmentVariable("TSRE_CELL_REACH").toFloat(&ok);
        s.reach = ok && reach > 0.0f ? reach : 0.0f;
        const float nearRadius = qEnvironmentVariable("TSRE_CELL_NEAR").toFloat(&ok);
        s.nearRadius = ok && nearRadius > 0.0f ? nearRadius : 0.0f;
        return s;
    }();
    return s;
}

// The layers' side (texels) and the water reflection's object distance
// (RouteEditorGLWidget's WaterReflectionObjectDistance).
constexpr int LayerSide = 128;
constexpr float WaterDistance = 500.0f;

// Layers in an array texture (a page): the device's limit, at most 1024
// (TSRE_CELL_PAGE_LAYERS to try others); set by the main thread before the
// first bake, read by the bakes (a vertex holds its layer in its page).
std::atomic<int> pageLayers{0};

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
};

class Layers {
public:
    // The layer of a file, counted once more; claimed: this caller builds it.
    int acquire(const QString &file, bool &claimed) {
        QMutexLocker lock(&mutex);
        claimed = false;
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
        layer.state = Layer::Building;
        byFile.insert(file, index);
        claimed = true;
        return index;
    }
    void built(int index, QVector<QByteArray> levels, bool ok) {
        QMutexLocker lock(&mutex);
        Layer &layer = layers[size_t(index)];
        layer.levels = std::move(levels);
        layer.state = ok ? Layer::Built : Layer::Failed;
        layer.inPage = false;
        if (ok)
            builtBytes += bytesOf(layer.levels);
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
        builtBytes = 0;
        uploadedCount = 0;
    }
private:
    static qint64 bytesOf(const QVector<QByteArray> &levels) {
        qint64 sum = 0;
        for (const QByteArray &level : levels)
            sum += level.size();
        return sum;
    }
    mutable QMutex mutex;
    QHash<QString, int> byFile;
    std::vector<Layer> layers;
    std::vector<int> unused;
    qint64 builtBytes = 0;
    int uploadedCount = 0;
};

Layers &layers() {
    static Layers l;
    return l;
}

// A texture file's layer levels: read as TexLib's loaders read it, decoded,
// scaled to the layer (a non-square texture stretched: its coordinates are
// 0 to 1 either way), mipmapped down to 4 x 4, BC3.
bool buildLayer(const QString &file, QVector<QByteArray> &levels) {
    QImage image;
    QString error;
    const QString suffix = QFileInfo(file).suffix().toLower();
    if (suffix == QLatin1String("dds")) {
        DdsImageInfo info;
        if (!DdsLib::loadImage(file, image, info, error))
            return false;
    } else if (suffix == QLatin1String("ace")) {
        Texture texture(file);
        AceLoadOptions options;
        options.cpuPixels = true;
        options.stageMipmaps = false;
        if (!AceLib::load(file, texture, options, error) || !texture.decodeToCpu() || texture.imageData == nullptr)
            return false;
        const QImage::Format format = texture.bytesPerPixel == 4 ? QImage::Format_RGBA8888 : QImage::Format_RGB888;
        image = QImage(texture.imageData, texture.width, texture.height, texture.width * texture.bytesPerPixel,
                       format).copy();
    } else if (!image.load(file)) {
        return false;
    }
    if (image.isNull())
        return false;
    image = image.convertToFormat(QImage::Format_RGBA8888)
                    .scaled(LayerSide, LayerSide, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    // Every level to 1 x 1; those under 4 x 4 one block of the level
    // stretched to 4 x 4.
    for (int side = LayerSide; side >= 1; side /= 2) {
        const QImage block = side >= 4 ? image : image.scaled(4, 4, Qt::IgnoreAspectRatio, Qt::FastTransformation);
        QByteArray blocks;
        if (!DxtCodec::encode(block.constBits(), block.sizeInBytes(), block.width(), block.height(), 4,
                              DxtCodec::Format::Dxt5, true, blocks, error))
            return false;
        levels.push_back(blocks);
        if (side > 1)
            image = image.scaled(side / 2, side / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    }
    return true;
}

// --- Shapes read for bakes ---

// By file and texture directory, shared by the cells; the least used let go
// past a budget.
class Shapes {
public:
    std::shared_ptr<const ComplexShape::BakeShape> get(const QString &file, const QString &textures) {
        const QString key = file + QLatin1Char('\n') + textures;
        {
            QMutexLocker lock(&mutex);
            auto found = shapes.find(key);
            if (found != shapes.end()) {
                found->second.used = ++clock;
                return found->second.shape;
            }
        }
        auto shape = std::make_shared<ComplexShape::BakeShape>();
        if (!ComplexShape::readBakeShape(file, textures, -1, *shape))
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
};

struct Output {
    qint64 key = 0;
    quint64 serial = 0;
    // VNTA (9 floats a vertex): position, normal, texture coordinates, and
    // the layer and surface as one number (see push).
    std::vector<float> vertices;
    std::vector<int> layers;
    // Its vertices by page and lighting: page, kind (LightKind), first
    // vertex, vertices.
    struct Range { int page, kind, first, count; };
    std::vector<Range> ranges;
    // Which of the input's objects it holds (the rest stay drawn as before).
    std::vector<unsigned char> bakedObjects;
    float box[6] = {0, 0, 0, 0, 0, 0};
    int baked = 0, unreadable = 0, notS = 0, displays = 0, emitters = 0, clocks = 0;
    int triangles = 0, vegetationTriangles = 0, blendedTriangles = 0, newLayers = 0, failedLayers = 0;
    double ms = 0.0, layerMs = 0.0;
};

// How a part is lit, as MstsMaterials::applyLight lights its packets: by
// its normals (light materials -5 to -7), as foliage (-9, -10: unlit,
// vegetation), unlit (-8, -11 self-lit, others), unlit at half brightness
// (-12). An item each.
enum LightKind { KindLit = 0, KindFoliage, KindUnlit, KindHalf, KindCount };
int kindOf(int light) {
    if (light >= -7)
        return KindLit;
    if (light == -9 || light == -10)
        return KindFoliage;
    return light == -12 ? KindHalf : KindUnlit;
}

// The vertex's layer and surface: layer * 8 + vegetation * 4 + surface
// (0 opaque, 1 alpha-tested at 0.51, 2 blended: alpha-tested at 0.9, as the
// shadow casters, renderer task 49's rules). Exact in a float.
float codeOf(int layer, bool vegetation, ComplexShape::TrianglePart::Surface surface) {
    const int code = surface == ComplexShape::TrianglePart::Surface::Opaque ? 0
            : surface == ComplexShape::TrianglePart::Surface::AlphaTest ? 1 : 2;
    return float(layer * 8 + (vegetation ? 4 : 0) + code);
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
    std::vector<int> layerSet;
    std::vector<std::pair<int, QString>> claimed;
    QHash<QString, int> local;
    bool first = true;
    const int perPage = std::max(1, pageLayers.load());
    // Vertices by page and lighting, joined at the end.
    std::vector<std::vector<float>> byPage;
    out.bakedObjects.assign(input.objects.size(), 0);
    for (size_t o = 0; o < input.objects.size(); ++o) {
        const ObjectInput &object = input.objects[o];
        const QString suffix = QFileInfo(object.shape).suffix().toLower();
        if (suffix != QLatin1String("s")) {
            out.notS++;
            continue;
        }
        const auto shape = shapes().get(object.shape, object.textures);
        if (!shape) {
            out.unreadable++;
            continue;
        }
        if (shape->displays) { out.displays++; continue; }
        if (shape->emitters) { out.emitters++; continue; }
        if (shape->clock) { out.clocks++; continue; }
        out.baked++;
        out.bakedObjects[o] = 1;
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
            const int page = layer / perPage;
            const int slot = page * KindCount + kindOf(part.light);
            if (int(byPage.size()) <= slot)
                byPage.resize(size_t(slot) + 1);
            std::vector<float> &into = byPage[size_t(slot)];
            const float code = codeOf(layer % perPage, part.vegetation, part.surface);
            const size_t vertices = part.vertices.size() / 8;
            out.triangles += int(vertices / 3);
            if (part.vegetation)
                out.vegetationTriangles += int(vertices / 3);
            if (part.surface == ComplexShape::TrianglePart::Surface::Blended)
                out.blendedTriangles += int(vertices / 3);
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
                into.insert(into.end(), {p[0], p[1], p[2], n[0], n[1], n[2], s[6], s[7], code});
            }
        }
    }
    for (size_t slot = 0; slot < byPage.size(); ++slot) {
        if (byPage[slot].empty())
            continue;
        out.ranges.push_back({int(slot) / KindCount, int(slot) % KindCount, int(out.vertices.size() / 9),
                              int(byPage[slot].size() / 9)});
        out.vertices.insert(out.vertices.end(), byPage[slot].begin(), byPage[slot].end());
        std::vector<float>().swap(byPage[slot]);
    }
    out.layers = std::move(layerSet);
    // The layers this bake was first to ask for.
    QElapsedTimer layerTimer;
    layerTimer.start();
    for (const auto &c : claimed) {
        QVector<QByteArray> levels;
        const bool ok = !c.second.isEmpty() && buildLayer(c.second, levels);
        if (!ok)
            out.failedLayers++;
        layers().built(c.first, std::move(levels), ok);
    }
    out.newLayers = int(claimed.size());
    out.layerMs = layerTimer.nsecsElapsed() / 1e6;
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
    // Drawn: its mesh and an item per page.
    MeshHandle mesh;
    std::vector<RenderItem *> items;
    qint64 vertexBytes = 0;
    // Its bake's (a newer one replaces an older one's output); when it was
    // asked for (WorldObj::clock); after when it is baked again with the
    // objects left out while being edited (0 none).
    quint64 serial = 0;
    qint64 bakedAt = 0;
    qint64 editedUntil = 0;
    // Within the near radius: not drawn, its objects drawn instead.
    bool nearNow = false;
};

struct Totals {
    int cells = 0;
    qint64 vertices = 0, triangles = 0;
    int objects = 0, baked = 0;
    double bakeMs = 0.0, layerMs = 0.0;
};

struct State {
    QThreadPool *pool = nullptr;
    // The pages' array textures (RhiTextures handles), by page.
    std::vector<unsigned int> pages;
    bool drawable = false;
    // A grey layer for textures that failed.
    QVector<QByteArray> grey;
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
};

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

float reach() {
    if (switches().reach > 0.0f)
        return switches().reach;
    return std::max(Game::environmentMapObjectDistance, WaterDistance) + float(switches().size);
}

void startBake(Tile &tile, int i, int j, std::unordered_map<qint64, Cell> &cells) {
    const int size = switches().size;
    auto input = std::make_shared<Input>();
    input->tileX = tile.x;
    input->tileZ = tile.z;
    input->i = i;
    input->j = j;
    input->key = keyOf(tile.x, tile.z, i, j);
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
    const int count = cellsPerTile();
    for (auto &entry : tile.obiekty) {
        WorldObj *object = entry.second;
        if (object == nullptr || !object->loaded)
            continue;
        // Its cell by its place in the tile (its matrix, as it is drawn).
        const int ci = std::clamp(int(std::floor((object->matrix[12] + 1024.0f) / size)), 0, count - 1);
        const int cj = std::clamp(int(std::floor((object->matrix[14] + 1024.0f) / size)), 0, count - 1);
        if (ci != i || cj != j)
            continue;
        const int editingBefore = input->editing;
        if (!eligible(object, *input)) {
            // Baked again a second after its last edit.
            if (input->editing != editingBefore)
                cell.editedUntil = std::max(cell.editedUntil, object->changedAt + 1001);
            continue;
        }
        ObjectInput in;
        in.shape = ContentPath::normalize(QString(object->resPath + "/" + object->fileName).replace('\\', '/'));
        in.textures = ContentPath::normalize(Game::root + "/ROUTES/" + Game::route + "/TEXTURES");
        std::copy(object->matrix, object->matrix + 16, in.matrix);
        in.matrix[12] -= originX;
        in.matrix[14] -= originZ;
        input->objects.push_back(std::move(in));
        cell.objects.push_back(object);
    }
    cell.state = Cell::Baking;
    State &s = state();
    const int generation = s.generation;
    pool().start([input, generation]() {
        auto out = std::make_unique<Output>();
        bake(*input, *out);
        State &s = state();
        QMutexLocker lock(&s.doneMutex);
        if (generation == s.generation)
            s.done.push_back(std::move(out));
        else
            for (int layer : out->layers)
                layers().release(layer);
    });
    if (switches().stats)
        qInfo().noquote() << QString("World cell %1 %2 [%3,%4]: %5 objects to bake; left out %6 animated, %7 procedural, "
                                     "%8 repainted, %9 of other kinds, %10 being edited")
                             .arg(tile.x).arg(-tile.z).arg(i).arg(j).arg(input->objects.size())
                             .arg(input->animated).arg(input->procedural).arg(input->repainted).arg(input->kinds)
                             .arg(input->editing);
}

void freeCell(Cell &cell) {
    for (WorldObj *object : cell.objects)
        object->cellBaked = false;
    for (RenderItem *item : cell.items)
        Renderer::retirePacket(item);
    cell.items.clear();
    if (cell.mesh.valid())
        Meshes::release(cell.mesh);
    if (cell.output)
        for (int layer : cell.output->layers)
            layers().release(layer);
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
    s.drawable = switches().draw && ((Game::renderBackend != QLatin1String("opengl") && rhi != nullptr
            && rhi->isTextureFormatSupported(QRhiTexture::BC3)) || forceDrawable);
    // The grey layer of textures that failed.
    QImage grey(4, 4, QImage::Format_RGBA8888);
    grey.fill(QColor(128, 128, 128, 255));
    QString error;
    for (int side = LayerSide; side >= 1; side /= 2) {
        QByteArray blocks;
        const QImage level = side >= 4 ? grey.scaled(side, side) : grey;
        DxtCodec::encode(level.constBits(), level.sizeInBytes(), level.width(), level.height(), 4,
                         DxtCodec::Format::Dxt5, true, blocks, error);
        s.grey.push_back(blocks);
    }
    qInfo().noquote() << QString("World cells: %1 m, %2 layers a page, %3")
                         .arg(switches().size).arg(pageLayers.load())
                         .arg(s.drawable ? "drawn by the secondary views" : "baked, not drawn");
}

// A baked cell drawn: its mesh, an item per page, its objects marked.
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
        MeshData data;
        data.format = MeshData::FloatLayout;
        data.layout = RenderItem::VNTA;
        cell.vertexBytes = qint64(out.vertices.size()) * 4;
        data.vertices = std::move(out.vertices);
        out.vertices = std::vector<float>();
        cell.mesh = Meshes::create(std::move(data));
        for (const Output::Range &range : out.ranges) {
            auto *item = new RenderItem();
            item->setVertexAttributes(RenderItem::VNTA);
            item->mesh.handle = cell.mesh;
            item->mesh.primitive = RenderItem::PRIMITIVE_TRIANGLES;
            item->mesh.first = unsigned(range.first);
            item->mesh.count = unsigned(range.count);
            item->material.surface = RenderItem::SURFACE_ALPHA_TEST;
            item->material.textureId = -1;
            item->enableTextures(s.pages[size_t(range.page)]);
            item->material.textureAlpha = TextureAlpha::Binary;
            item->material.cell = true;
            // Lit as the shapes' packets of that light material.
            item->material.lit = range.kind == KindLit;
            item->material.vegetation = range.kind == KindFoliage;
            item->material.brightness = range.kind == KindHalf ? 0.5f : 1.0f;
            item->setBounds(center, radius);
            cell.items.push_back(item);
        }
    }
    cell.state = Cell::Ready;
    cell.nearNow = nearCamera;
    for (size_t o = 0; o < cell.objects.size() && o < out.bakedObjects.size(); ++o)
        if (out.bakedObjects[o])
            cell.objects[o]->cellBaked = !nearCamera;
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
    State &s = state();
    setUp(s);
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
    // Bakes asked for: loaded tiles' cells in reach, nearest first.
    const int tiles = int(std::ceil(within / 2048.0f)) + 1;
    std::vector<std::tuple<float, Tile *, int, int>> wanted;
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
    for (const auto &w : wanted)
        startBake(*std::get<1>(w), std::get<2>(w), std::get<3>(w), s.cells);
    // Bakes done.
    std::deque<std::unique_ptr<Output>> done;
    {
        QMutexLocker lock(&s.doneMutex);
        done.swap(s.done);
    }
    for (auto &out : done) {
        auto found = s.cells.find(out->key);
        if (found == s.cells.end() || found->second.serial != out->serial) {
            for (int layer : out->layers)
                layers().release(layer);
            continue;
        }
        Cell &cell = found->second;
        Totals &t = s.totals;
        t.cells++;
        t.vertices += qint64(out->vertices.size() / 9);
        t.triangles += out->triangles;
        t.objects += int(cell.objects.size());
        t.baked += out->baked;
        t.bakeMs += out->ms;
        t.layerMs += out->layerMs;
        if (switches().stats)
            qInfo().noquote() << QString("World cell %1 %2 [%3,%4] baked: %5 of %6 objects (left out %7 not S files, "
                                         "%8 unreadable, %9 with displays, %10 emitters, %11 clocks), %12 triangles "
                                         "(%13 vegetation, %14 blended), %15 MB, %16 layers (%17 new, %18 failed), "
                                         "%19 ms on the worker (layers %20 ms)")
                                 .arg(cell.tileX).arg(-cell.tileZ).arg(cell.i).arg(cell.j).arg(out->baked)
                                 .arg(cell.objects.size()).arg(out->notS).arg(out->unreadable).arg(out->displays)
                                 .arg(out->emitters).arg(out->clocks).arg(out->triangles)
                                 .arg(out->vegetationTriangles).arg(out->blendedTriangles)
                                 .arg(out->vertices.size() * 4 / 1048576.0, 0, 'f', 2).arg(out->layers.size())
                                 .arg(out->newLayers).arg(out->failedLayers).arg(out->ms, 0, 'f', 1)
                                 .arg(out->layerMs, 0, 'f', 1);
        cell.output = std::move(out);
        cell.state = Cell::Baked;
    }
    // Drawn: a baked cell's layers put in their pages (at most 64 a frame,
    // 1.4 MB), then its mesh and items.
    if (s.drawable) {
        const int perPage = pageLayers.load();
        int budget = 64;
        for (auto &entry : s.cells) {
            Cell &cell = entry.second;
            if (cell.state != Cell::Baked || !cell.output || !layers().ready(cell.output->layers))
                continue;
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
        }
    }
    // Changed cells baked again: an object of one moved, edited or gone
    // (WorldObj::changedAt, Tile::deleteObject), or one left out while it
    // was edited settled; their objects drawn as before meanwhile.
    const qint64 now = WorldObj::clock();
    for (auto &entry : s.cells) {
        Cell &cell = entry.second;
        bool changed = cell.editedUntil > 0 && now >= cell.editedUntil;
        for (size_t o = 0; !changed && o < cell.objects.size(); ++o)
            changed = !cell.objects[o]->loaded || cell.objects[o]->changedAt > cell.bakedAt;
        if (changed)
            s.changed.push_back(entry.first);
    }
    for (qint64 key : s.changed) {
        auto found = s.cells.find(key);
        if (found == s.cells.end())
            continue;
        freeCell(found->second);
        s.cells.erase(found);
    }
    s.changed.clear();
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
            for (size_t o = 0; o < cell.objects.size() && o < cell.output->bakedObjects.size(); ++o)
                if (cell.output->bakedObjects[o])
                    cell.objects[o]->cellBaked = !nearCamera;
        }
    // Far cells freed.
    for (auto it = s.cells.begin(); it != s.cells.end();) {
        Cell &cell = it->second;
        if (cell.state != Cell::Baking && distanceTo(cell.tileX, cell.tileZ, cell.i, cell.j) > freeBeyond) {
            freeCell(cell);
            it = s.cells.erase(it);
        } else {
            ++it;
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
                    liveVertices += qint64(entry.second.output->vertices.size() / 9);
                } else {
                    baking++;
                }
                if (entry.second.state == Cell::Ready) {
                    ready++;
                    meshBytes += entry.second.vertexBytes;
                }
            }
            qInfo().noquote() << QString("World cells drawn: %1 ready, meshes %2 MB, %3 layers in %4 pages (%5 MB)")
                                 .arg(ready).arg(meshBytes / 1048576.0, 0, 'f', 1).arg(layers().uploaded())
                                 .arg(s.pages.size())
                                 .arg(double(s.pages.size()) * pageLayers.load() * 21872 / 1048576.0, 0, 'f', 1);
            qInfo().noquote() << QString("World cells (%1 m, reach %2 m): %3 live, %4 baking; their vertices %5 MB "
                                         "(36 bytes each); %6 layers %7 MB; shapes read %8 MB; baked so far %9 cells, "
                                         "%10 of %11 objects, %12 triangles, %13 ms on the workers (layers %14 ms)")
                                 .arg(size).arg(within, 0, 'f', 0).arg(live).arg(baking)
                                 .arg(liveVertices * 36 / 1048576.0, 0, 'f', 1).arg(layers().live())
                                 .arg(layers().bytes() / 1048576.0, 0, 'f', 1)
                                 .arg(shapes().size() / 1048576.0, 0, 'f', 1).arg(s.totals.cells)
                                 .arg(s.totals.baked).arg(s.totals.objects).arg(s.totals.triangles)
                                 .arg(s.totals.bakeMs, 0, 'f', 0).arg(s.totals.layerMs, 0, 'f', 0);
        }
    }
}

void push(RenderQueue &queue, const float *playerT) {
    State &s = state();
    if (!switches().on || !s.drawable)
        return;
    const int size = switches().size;
    const int cameraTileX = int(playerT[0]), cameraTileZ = int(playerT[1]);
    queue.setViewsOnly(true);
    queue.setShadowCasting(false);
    for (auto &entry : s.cells) {
        Cell &cell = entry.second;
        if (cell.state != Cell::Ready || cell.items.empty() || cell.nearNow)
            continue;
        queue.pushTransform();
        Mat4::translate(queue.transform(), queue.transform(),
                        float(cell.tileX - cameraTileX) * 2048.0f - 1024.0f + (float(cell.i) + 0.5f) * size, 0.0f,
                        float(cell.tileZ - cameraTileZ) * 2048.0f - 1024.0f + (float(cell.j) + 0.5f) * size);
        for (RenderItem *item : cell.items)
            queue.submit(item);
        queue.popTransform();
    }
    queue.setViewsOnly(false);
    queue.setShadowCasting(true);
}

bool baked(const WorldObj &object) {
    return object.cellBaked;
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
    {
        QMutexLocker lock(&s.doneMutex);
        s.generation++;
        for (auto &out : s.done)
            for (int layer : out->layers)
                layers().release(layer);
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
    for (unsigned int &page : s.pages)
        if (page != 0)
            RhiTextures::release(page);
    s.pages.clear();
    layers().clear();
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
            for (unsigned char baked : cell.output->bakedObjects)
                r.bakedObjects += baked;
        }
    }
    r.layers = layers().live();
    r.bakes = s.serials;
    return r;
}

void drawWithoutRenderer(bool on) {
    forceDrawable = on;
}

} // namespace WorldCells
