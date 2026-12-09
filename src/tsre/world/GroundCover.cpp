/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/world/GroundCover.h>

#include <QDateTime>
#include <QDebug>
#include <QElapsedTimer>
#include <QHash>
#include <QSet>

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <unordered_map>

#include <tsre/Game.h>
#include <tsre/math3d/GLMatrix.h>
#include <tsre/math3d/Vector4f.h>
#include <tsre/renderer/CoverDraw.h>
#include <tsre/renderer/RenderItem.h>
#include <tsre/renderer/RenderQueue.h>
#include <tsre/renderer/rhi/RhiContext.h>
#include <tsre/renderer/rhi/RhiTextures.h>
#include <tsre/shape/ComplexShape.h>
#include <tsre/shape/GltfShape.h>
#include <tsre/renderer/Mesh.h>
#include <tsre/shape/ShapeLib.h>
#include <tsre/shape/ShapeLod.h>
#include <tsre/tdb/TDB.h>
#include <tsre/world/Route.h>
#include <tsre/world/Terrain.h>
#include <tsre/world/TerrainLib.h>
#include <tsre/world/TerrainMaterialLibrary.h>
#include <tsre/world/TerrainMaterialMap.h>

namespace GroundCover {

namespace {

constexpr float TileSize = 2048.0f;
constexpr float HalfTile = 1024.0f;
constexpr float Pi = 3.14159265358979f;

struct Switches {
    Mode mode = Mode::Queue;
    bool stats = false;
    double budgetMs = 2.0;
};

const Switches &switches() {
    static const Switches s = [] {
        Switches out;
        const QByteArray mode = qgetenv("TSRE_COVER_MODE").trimmed().toLower();
        if (mode == "off" || mode == "0")
            out.mode = Mode::Off;
        else if (mode.isEmpty() || mode == "a" || mode == "queue")
            out.mode = Mode::Queue;
        else if (mode == "d" || mode == "pattern")
            out.mode = Mode::Pattern;
        else if (mode == "c" || mode == "baked")
            out.mode = Mode::Baked;
        else if (mode == "b" || mode == "records")
            out.mode = Mode::Records;
        else
            qWarning().noquote() << "TSRE_COVER_MODE: unknown mode" << mode << "- a used";
        out.stats = qEnvironmentVariableIntValue("TSRE_COVER_STATS") == 1;
        bool ok = false;
        const double budget = qEnvironmentVariable("TSRE_COVER_BUDGET_MS").toDouble(&ok);
        if (ok && budget > 0.0)
            out.budgetMs = budget;
        return out;
    }();
    return s;
}

// Mixing (splitmix64's finaliser): each place's random values from its key.
quint64 mix(quint64 value) {
    value += 0x9e3779b97f4a7c15ull;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
    return value ^ (value >> 31);
}

// A stream of random numbers from a place's key.
struct Random {
    quint64 state;
    explicit Random(quint64 key) : state(mix(key)) {}
    float next() {
        state = mix(state);
        return float(state >> 40) / float(1 << 24);
    }
};

// A layer's seed: its material, its index in it, its own seed.
quint64 layerKey(const PlacedLayer &placed) {
    return mix((quint64(placed.material) << 32) ^ (quint64(placed.index) << 24)
               ^ quint64(placed.layer->seed));
}

// A grid point's key, by its tile and its column and row in the tile.
quint64 pointKey(quint64 layer, int tileX, int tileZ, int column, int row) {
    const quint64 tile = (quint64(quint32(tileX)) << 32) | quint64(quint32(tileZ));
    return mix(layer ^ mix(tile)) ^ ((quint64(quint32(column)) << 32) | quint64(quint32(row)));
}

// Smooth value noise (0 to 1) on a lattice of the given size (m), in world
// metres (doubles: tiles far from the origin).
float valueNoise(quint64 layer, double x, double z, float size) {
    const double gx = x / size, gz = z / size;
    const double fx = std::floor(gx), fz = std::floor(gz);
    const qint64 ix = qint64(fx), iz = qint64(fz);
    auto corner = [&](qint64 cx, qint64 cz) {
        return float(mix(layer ^ mix((quint64(cx) << 32) ^ quint64(quint32(cz)))) >> 40) / float(1 << 24);
    };
    float tx = float(gx - fx), tz = float(gz - fz);
    tx = tx * tx * (3.0f - 2.0f * tx);
    tz = tz * tz * (3.0f - 2.0f * tz);
    const float a = corner(ix, iz), b = corner(ix + 1, iz);
    const float c = corner(ix, iz + 1), d = corner(ix + 1, iz + 1);
    return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * tz;
}

// A rotation taking the shape's up axis to up (unit), after turning it by
// yaw about its own up axis, times scale: three columns.
void orient(float yaw, const float *up, float scale, float *basis) {
    const float cy = std::cos(yaw), sy = std::sin(yaw);
    // Turned about y: x to (cy, 0, -sy), z to (sy, 0, cy).
    const float turned[9] = {cy, 0.0f, -sy, 0.0f, 1.0f, 0.0f, sy, 0.0f, cy};
    // y to up (Rodrigues about y x up).
    float kx = up[2], kz = -up[0];
    const float sine = std::sqrt(kx * kx + kz * kz), cosine = up[1];
    float tilt[9] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    if (sine > 1e-6f) {
        kx /= sine;
        kz /= sine;
        const float k[3] = {kx, 0.0f, kz};
        const float v = 1.0f - cosine;
        // Column-major: tilt[c * 3 + r].
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) {
                float value = k[r] * k[c] * v;
                if (r == c)
                    value += cosine;
                tilt[c * 3 + r] = value;
            }
        // The cross product part: [k]x * sine.
        tilt[1 * 3 + 0] += -k[2] * sine;   // (0,1)
        tilt[2 * 3 + 0] += k[1] * sine;    // (0,2)
        tilt[0 * 3 + 1] += k[2] * sine;    // (1,0)
        tilt[2 * 3 + 1] += -k[0] * sine;   // (1,2)
        tilt[0 * 3 + 2] += -k[1] * sine;   // (2,0)
        tilt[1 * 3 + 2] += k[0] * sine;    // (2,1)
    }
    for (int c = 0; c < 3; ++c)
        for (int r = 0; r < 3; ++r) {
            float value = 0.0f;
            for (int m = 0; m < 3; ++m)
                value += tilt[m * 3 + r] * turned[c * 3 + m];
            basis[c * 3 + r] = value * scale;
        }
}

} // namespace

float materialWeight(const Ground &ground, quint32 material, float x, float z) {
    const TerrainMaterialMap *map = ground.map;
    if (map == nullptr || !map->valid() || material == 0)
        return 0.0f;
    const int side = map->side();
    // As the terrain shader: texel (i, j) centred at (i + .5, j + .5).
    const float u = (x + HalfTile) / TileSize * float(side) - 0.5f;
    const float v = (z + HalfTile) / TileSize * float(side) - 0.5f;
    const float fu = std::floor(u), fv = std::floor(v);
    const int i = int(fu), j = int(fv);
    const float tu = u - fu, tv = v - fv;
    const float weights[4] = {(1.0f - tu) * (1.0f - tv), tu * (1.0f - tv), (1.0f - tu) * tv, tu * tv};
    const int ids[4] = {map->at(i, j), map->at(i + 1, j), map->at(i, j + 1), map->at(i + 1, j + 1)};
    float weight = 0.0f;
    for (int k = 0; k < 4; ++k)
        if (ground.uids[ids[k]] == material)
            weight += weights[k];
    return weight;
}

float keepShare(const GroundCoverLayer &layer, float distance) {
    if (distance <= layer.fullDistance)
        return 1.0f;
    if (distance >= layer.endDistance)
        return 0.0f;
    const float t = (distance - layer.fullDistance) / std::max(1e-3f, layer.endDistance - layer.fullDistance);
    const float r = layer.fullDistance > 0.0f ? layer.fullDistance / distance : 1.0f;
    return r * r * (1.0f - t);
}

float clumpSize(const GroundCoverLayer &layer, float rank, float distance) {
    const float keep = keepShare(layer, distance);
    if (rank >= keep)
        return 0.0f;
    const float ahead = keepShare(layer, distance * (1.0f + ShrinkSpan));
    if (rank < ahead)
        return 1.0f;
    return std::clamp((keep - rank) / std::max(keep - ahead, 1e-6f), 0.0f, 1.0f);
}

void place(const Ground &ground, int cellI, int cellJ, const QVector<PlacedLayer> &layers,
           std::vector<Clump> &out) {
    const float x0 = -HalfTile + float(cellI * CellSize);
    const float z0 = -HalfTile + float(cellJ * CellSize);
    const double worldX0 = double(ground.tileX) * TileSize;
    const double worldZ0 = double(ground.tileZ) * TileSize;
    for (int layerIndex = 0; layerIndex < layers.size(); ++layerIndex) {
        const PlacedLayer &placed = layers[layerIndex];
        const GroundCoverLayer &layer = *placed.layer;
        if (layer.shapes.isEmpty())
            continue;
        const quint64 key = layerKey(placed);
        // The grid's density covers the patches' highest; a whole number of
        // rows a cell, so cells and tiles join without seams.
        const float gridDensity = layer.density * (1.0f + layer.patchAmount);
        const int rows = std::clamp(int(std::lround(float(CellSize) * std::sqrt(gridDensity))), 1, 512);
        const float step = float(CellSize) / float(rows);
        float weightSum = 0.0f;
        for (const auto &shape : layer.shapes)
            weightSum += shape.weight;
        const bool slopeMatters = layer.slopeMin > 0.0f || layer.slopeMax < 90.0f || layer.align > 0.0f;
        const size_t first = out.size();
        for (int a = 0; a < rows; ++a) {
            for (int b = 0; b < rows; ++b) {
                Random random(pointKey(key, ground.tileX, ground.tileZ, cellI * rows + a, cellJ * rows + b));
                const float x = x0 + (float(a) + random.next()) * step;
                const float z = z0 + (float(b) + random.next()) * step;
                const float accept = random.next();
                const float pick = random.next();
                const float yaw = random.next() * 2.0f * Pi;
                const float scale = layer.scaleMin + random.next() * (layer.scaleMax - layer.scaleMin);
                const float leanTurn = random.next() * 2.0f * Pi;
                const float lean = random.next() * layer.tilt * Pi / 180.0f;
                const float rank = random.next();
                const float weight = materialWeight(ground, placed.material, x, z);
                if (weight <= 0.0f)
                    continue;
                float factor = 1.0f;
                if (layer.patchAmount > 0.0f && layer.patchSize > 0.0f)
                    factor = 1.0f + layer.patchAmount
                            * (2.0f * valueNoise(key, worldX0 + x, worldZ0 + z, layer.patchSize) - 1.0f);
                if (accept >= weight * factor / (1.0f + layer.patchAmount))
                    continue;
                float y = 0.0f;
                if (ground.height != nullptr && !ground.height(ground, x, z, y))
                    continue;
                float normal[3] = {0.0f, 1.0f, 0.0f};
                if (slopeMatters && ground.height != nullptr) {
                    float east = y, west = y, north = y, south = y;
                    ground.height(ground, x + 0.5f, z, east);
                    ground.height(ground, x - 0.5f, z, west);
                    ground.height(ground, x, z + 0.5f, south);
                    ground.height(ground, x, z - 0.5f, north);
                    float nx = west - east, ny = 1.0f, nz = north - south;
                    const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
                    normal[0] = nx / length;
                    normal[1] = ny / length;
                    normal[2] = nz / length;
                    const float slope = std::acos(std::clamp(normal[1], -1.0f, 1.0f)) * 180.0f / Pi;
                    if (slope < layer.slopeMin || slope > layer.slopeMax)
                        continue;
                }
                int shape = 0;
                float chosen = pick * weightSum;
                for (; shape < layer.shapes.size() - 1; ++shape) {
                    chosen -= layer.shapes[shape].weight;
                    if (chosen < 0.0f)
                        break;
                }
                // Upright to square on the ground, then leaning.
                float up[3] = {normal[0] * layer.align, 1.0f + (normal[1] - 1.0f) * layer.align,
                               normal[2] * layer.align};
                up[0] += std::cos(leanTurn) * std::sin(lean);
                up[2] += std::sin(leanTurn) * std::sin(lean);
                const float length = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
                for (float &c : up)
                    c /= length;
                Clump clump;
                orient(yaw, up, scale, clump.basis);
                const float height = shape < placed.shapeHeights.size() ? placed.shapeHeights[shape] : 0.0f;
                clump.position[0] = x;
                clump.position[1] = y - layer.sink * height * scale;
                clump.position[2] = z;
                clump.layer = quint16(layerIndex);
                clump.shape = quint16(shape);
                clump.rank = rank;
                out.push_back(clump);
            }
        }
        // Clear of track and road centre lines.
        if (layer.clearance > 0.0f && ground.clearance != nullptr && out.size() > first) {
            QVector<float> xz, squared;
            xz.reserve(int(out.size() - first) * 2);
            for (size_t k = first; k < out.size(); ++k)
                xz << out[k].position[0] << out[k].position[2];
            const float bbox[4] = {x0, x0 + float(CellSize), z0, z0 + float(CellSize)};
            ground.clearance(ground, bbox, layer.clearance, xz, squared);
            size_t kept = first;
            const float limit = layer.clearance * layer.clearance;
            for (size_t k = first; k < out.size(); ++k)
                if (int(k - first) >= squared.size() || squared[int(k - first)] >= limit)
                    out[kept++] = out[k];
            out.resize(kept);
        }
    }
}

namespace {

// A layer in use: where placement and drawing find it.
struct LayerUse {
    PlacedLayer placed;
    GroundCoverLayer layer;     // a copy: the library may reload
    QVector<int> shapeIds;      // ShapeLib's
};

struct Cell {
    int tileX = 0, tileZ = 0, i = 0, j = 0;
    quint64 mapRevision = 0, surfaceRevision = 0;
    bool waitingShapes = false;
    std::vector<Clump> clumps;
    bool seen = false;
    // Variant B: its slot in the pool texture, its runs by layer and shape
    // (first clump, count), its heights' range.
    int slot = -1;
    QHash<quint32, QPair<int, int>> runs;
    float low = 0.0f, high = 0.0f;
};

// Variant D: a shape's packets at each of its levels, and the horizontal
// distances each level is drawn from and to.
struct ShapeLevels {
    std::vector<std::vector<RenderItem *>> packets;
    std::vector<float> near, far;
    float height = 0.0f;
    bool ready = false;
    quint64 frame = ~quint64(0);
};

// Variant D: a layer's shape's places in the shared pattern.
struct PatternList {
    int row = 0;
    int count = 0;
};

// Variant D: what a tile's cover draws read: its heights, clearance and,
// per cell, the material ids in it and its heights' range.
struct TileCover {
    int tileX = 0, tileZ = 0;
    unsigned int heights = 0;
    quint64 surfaceRevision = ~quint64(0);
    int samples = 0;
    float spacing = 0.0f;
    unsigned int clearance = 0;
    std::vector<quint8> cleared;
    quint64 mapRevision = ~quint64(0);
    std::vector<std::array<quint64, 4>> present;
    std::vector<quint8> presentDone;
    std::vector<float> low, high;
    bool seen = false;
};

// Records the packets a shape submits (variant D's capture of a level).
class CaptureQueue : public RenderQueue {
public:
    std::vector<RenderItem *> packets;
    void submit(RenderItem *packet, quint32 selectionId = 0, SubmitOrder order = SUBMIT_GROUPED) override {
        Q_UNUSED(selectionId);
        Q_UNUSED(order);
        if (packet != nullptr)
            packets.push_back(packet);
    }
    void submit(const QVector<RenderItem *> &list, quint32 selectionId = 0) override {
        Q_UNUSED(selectionId);
        for (RenderItem *packet : list)
            if (packet != nullptr)
                packets.push_back(packet);
    }
    void submitFrameItem(RenderItem *item) override { Q_UNUSED(item); }
};

// Variant C: a cell's clumps of one layer merged, a mesh a level; each
// level's vertices before each place (the places by rank).
struct BakedMesh {
    std::vector<MeshHandle> levels;
    std::vector<std::vector<int>> prefix;
    int places = 0;
    bool uniform = false;
    quint64 usedFrame = 0;
    qint64 bytes = 0;
};

// Variant C: a tile's 8 m cells for a layer: none of its material, all of
// it (a shared mesh), or some (an edge: a mesh of its own content).
struct BakedTile {
    quint64 mapRevision = ~quint64(0);
    std::vector<quint8> kind;          // 0 unknown, 1 none, 2 uniform, 3 edge
    std::vector<quint64> edgeKey;
};

// Variant B's pool: a slot of PoolRows rows a cell.
constexpr int PoolWidth = 2048;
constexpr int PoolRows = 16;
constexpr int PoolSlots = 160;
constexpr int SlotClumps = PoolWidth * PoolRows / 4;

struct State {
    QHash<quint64, Cell> cells;
    // Variant B.
    unsigned int pool = 0;
    std::vector<int> freeSlots;
    qint64 poolClumps = 0;
    // Variant C.
    QHash<quint64, BakedMesh> baked;
    QHash<quint64, BakedTile> bakedTiles;   // by tile and layer
    QHash<QString, std::vector<std::vector<float>>> levelVertices;  // by shape file
    qint64 bakedBytes = 0;
    quint64 frameCount = 0;
    double bakeMs = 0.0;
    int bakes = 0;
    // Variant D.
    std::unordered_map<int, ShapeLevels> shapeLevels;
    float levelsFov = 0.0f;
    int levelsBias = 0;
    unsigned int pattern = 0;
    int patternWidth = 1024;
    quint64 patternRevision = ~quint64(0);
    QVector<QVector<PatternList>> lists;
    QHash<quint64, TileCover> tiles;
    std::deque<CoverDraw> draws;
    quint64 libraryRevision = ~quint64(0);
    QString libraryPath;
    QVector<LayerUse> layers;
    QHash<quint32, QVector<int>> layersOfMaterial;
    float reach = 0.0f;
    std::unordered_map<int, unsigned int> shapeStates;
    Report report;
    qint64 lastStats = 0;
    bool drawable = false, setUp = false;
};

State &state() {
    static State s;
    return s;
}

quint64 cellKey(int tileX, int tileZ, int i, int j) {
    return (quint64(quint32(tileX) & 0xfffffu) << 44) | (quint64(quint32(tileZ) & 0xfffffu) << 24)
            | (quint64(i) << 12) | quint64(j);
}

bool terrainHeight(const Ground &ground, float x, float z, float &y) {
    if (Game::terrainLib == nullptr)
        return false;
    return Game::terrainLib->tryGetHeight(ground.tileX, ground.tileZ, x, z, y, false, false);
}

void tdbClearance(const Ground &ground, const float *bbox, float limit, QVector<float> &xz,
                  QVector<float> &squared) {
    QVector<Vector4f> points;
    points.reserve(xz.size() / 2);
    for (int k = 0; k + 1 < xz.size(); k += 2)
        points.push_back(Vector4f(xz[k], 0.0f, xz[k + 1], 1e9f));
    float tile[2] = {float(ground.tileX), float(ground.tileZ)};
    float box[4] = {bbox[0], bbox[1], bbox[2], bbox[3]};
    if (Game::trackDB != nullptr)
        Game::trackDB->fillNearestSquaredDistanceToTDBXZ(tile, points, box, limit);
    if (Game::roadDB != nullptr)
        Game::roadDB->fillNearestSquaredDistanceToTDBXZ(tile, points, box, limit);
    squared.resize(points.size());
    for (int k = 0; k < points.size(); ++k)
        squared[k] = points[k].c;
}

// The layers of the route's materials, again when the library changes.
void readLayers(State &s) {
    const auto library = TerrainMaterialLibrary::current();
    library->poll();
    if (library->revision() == s.libraryRevision && library->path() == s.libraryPath)
        return;
    s.libraryRevision = library->revision();
    s.libraryPath = library->path();
    s.layers.clear();
    s.layersOfMaterial.clear();
    for (const Cell &cell : s.cells)
        if (cell.slot >= 0)
            s.freeSlots.push_back(cell.slot);
    s.cells.clear();
    // Variant C's meshes are keyed by the layers' order.
    for (BakedMesh &mesh : s.baked)
        for (MeshHandle &handle : mesh.levels)
            Meshes::release(handle);
    s.baked.clear();
    s.bakedTiles.clear();
    s.bakedBytes = 0;
    s.reach = 0.0f;
    const QString shapes = Game::root + "/ROUTES/" + Game::route + "/SHAPES/";
    for (const auto &material : library->materials()) {
        for (int index = 0; index < material.cover.size(); ++index) {
            LayerUse use;
            use.layer = material.cover[index];
            use.placed.material = material.uid;
            use.placed.index = index;
            for (const auto &shape : use.layer.shapes) {
                use.shapeIds.push_back(Game::currentShapeLib != nullptr
                                       ? Game::currentShapeLib->addShape(shapes + shape.file) : -1);
                use.placed.shapeHeights.push_back(0.0f);
            }
            s.layersOfMaterial[material.uid].push_back(int(s.layers.size()));
            s.reach = std::max(s.reach, use.layer.endDistance);
            s.layers.push_back(use);
        }
    }
    // Each layer's pointer to its own copy, now that the vector stays.
    for (auto &use : s.layers)
        use.placed.layer = &use.layer;
}

ComplexShape *shapeOf(int id) {
    if (id < 0 || Game::currentShapeLib == nullptr)
        return nullptr;
    const auto found = Game::currentShapeLib->shape.find(id);
    return found == Game::currentShapeLib->shape.end() ? nullptr : found->second;
}

// The shapes' heights, once loaded; whether all are.
bool shapeHeights(State &s) {
    bool all = true;
    for (auto &use : s.layers)
        for (int k = 0; k < use.shapeIds.size(); ++k) {
            ComplexShape *shape = shapeOf(use.shapeIds[k]);
            if (shape == nullptr || !shape->isLoaded()) {
                all = all && (shape == nullptr || shape->hasLoadFailed());
                continue;
            }
            const float *bound = shape->getBound();
            use.placed.shapeHeights[k] = bound != nullptr ? std::max(0.0f, bound[2] - bound[3]) : 0.0f;
        }
    return all;
}

void makeCell(State &s, Cell &cell, Terrain &terrain, const TerrainMaterialMap &map, bool shapesKnown) {
    Ground ground;
    ground.tileX = cell.tileX;
    ground.tileZ = cell.tileZ;
    ground.map = &map;
    for (int id = 0; id < 256; ++id)
        ground.uids[id] = terrain.coverMaterialUid(id);
    ground.height = terrainHeight;
    ground.clearance = tdbClearance;
    // The layers of the materials in the cell (and a texel round it).
    const int side = map.side();
    const int first = int(std::floor(float(cell.i * CellSize) / TileSize * side)) - 1;
    const int last = int(std::ceil(float((cell.i + 1) * CellSize) / TileSize * side)) + 1;
    const int firstRow = int(std::floor(float(cell.j * CellSize) / TileSize * side)) - 1;
    const int lastRow = int(std::ceil(float((cell.j + 1) * CellSize) / TileSize * side)) + 1;
    bool present[256] = {};
    for (int z = firstRow; z <= lastRow; ++z)
        for (int x = first; x <= last; ++x)
            present[map.at(x, z)] = true;
    QVector<PlacedLayer> layers;
    QVector<int> uses;
    QSet<quint32> materials;
    for (int id = 0; id < 256; ++id)
        if (present[id] && ground.uids[id] != 0)
            materials.insert(ground.uids[id]);
    for (quint32 material : materials)
        for (int use : s.layersOfMaterial.value(material)) {
            layers.push_back(s.layers[use].placed);
            uses.push_back(use);
        }
    cell.clumps.clear();
    place(ground, cell.i, cell.j, layers, cell.clumps);
    // Clumps name their layer in s.layers.
    for (Clump &clump : cell.clumps)
        clump.layer = quint16(uses[clump.layer]);
    cell.mapRevision = terrain.coverMapRevision();
    cell.surfaceRevision = terrain.surfaceRevision();
    bool sinks = false;
    for (const auto &layer : layers)
        sinks = sinks || layer.layer->sink > 0.0f;
    cell.waitingShapes = sinks && !shapesKnown;
}

void logStats(State &s) {
    if (!switches().stats)
        return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - s.lastStats < 2000)
        return;
    s.lastStats = now;
    const Report &r = s.report;
    if (switches().mode == Mode::Pattern)
        qInfo().noquote() << QString("[ground cover] mode d: %1 draws, %2 places, %3 tiles, push %4 ms")
                             .arg(r.draws).arg(r.places).arg(s.tiles.size()).arg(r.pushMs, 0, 'f', 2);
    else if (switches().mode == Mode::Records)
        qInfo().noquote() << QString("[ground cover] mode b: %1 cells, %2 clumps, %3 draws, %4 instances, made %5 (%6 ms), push %7 ms; "
                                     "the shader keeps %8, rejects %9 by band and %10 thinned")
                             .arg(r.cells).arg(r.clumps).arg(r.draws).arg(r.places).arg(r.made)
                             .arg(r.makeMs, 0, 'f', 2).arg(r.pushMs, 0, 'f', 2)
                             .arg(r.kept).arg(r.outOfBand).arg(r.thinned);
    else if (switches().mode == Mode::Baked)
        qInfo().noquote() << QString("[ground cover] mode c: %1 draws, %2 places, %3 meshes (%4 MB), made %5 (%6 ms), push %7 ms")
                             .arg(r.draws).arg(r.places).arg(r.bakedMeshes).arg(r.bakedBytes / 1048576.0, 0, 'f', 1)
                             .arg(r.bakes).arg(r.bakeMs, 0, 'f', 2).arg(r.pushMs, 0, 'f', 2);
    else
        qInfo().noquote() << QString("[ground cover] mode a: %1 cells, %2 clumps, %3 submitted, made %4 (%5 ms), push %6 ms, %7 made in all")
                             .arg(r.cells).arg(r.clumps).arg(r.submitted).arg(r.made)
                             .arg(r.makeMs, 0, 'f', 2).arg(r.pushMs, 0, 'f', 2).arg(r.madeTotal);
}

// Variant D: the shared pattern of every layer, made again with the layers.
// A layer's places in one cell, on the same jittered grid as placement
// (A), each with its shape, a rank and a random number; a shape's places in
// rows of their own.
void makePattern(State &s) {
    if (s.patternRevision == s.libraryRevision && s.pattern != 0)
        return;
    s.patternRevision = s.libraryRevision;
    if (s.pattern != 0)
        RhiTextures::release(s.pattern);
    s.pattern = 0;
    s.lists.clear();
    const int width = s.patternWidth;
    std::vector<std::array<float, 4>> texels;
    int row = 0;
    for (const LayerUse &use : s.layers) {
        const GroundCoverLayer &layer = use.layer;
        QVector<std::vector<std::array<float, 4>>> byShape(layer.shapes.size());
        const int rows = std::clamp(int(std::lround(float(CellSize)
                                                    * std::sqrt(layer.density * (1.0f + layer.patchAmount)))), 1, 512);
        const float step = float(CellSize) / float(rows);
        float weightSum = 0.0f;
        for (const auto &shape : layer.shapes)
            weightSum += shape.weight;
        const quint64 key = layerKey(use.placed);
        for (int a = 0; a < rows; ++a)
            for (int b = 0; b < rows; ++b) {
                Random random(key ^ mix((quint64(quint32(a)) << 32) | quint64(quint32(b))));
                const float x = (float(a) + random.next()) * step;
                const float z = (float(b) + random.next()) * step;
                float chosen = random.next() * weightSum;
                int shape = 0;
                for (; shape < layer.shapes.size() - 1; ++shape) {
                    chosen -= layer.shapes[shape].weight;
                    if (chosen < 0.0f)
                        break;
                }
                byShape[shape].push_back({x, z, random.next(), random.next()});
            }
        QVector<PatternList> lists;
        // By rank: thinning keeps the first places of a list, so a cell far
        // away draws only those (pushTile's keep buckets).
        for (auto &places : byShape)
            std::sort(places.begin(), places.end(),
                      [](const std::array<float, 4> &a, const std::array<float, 4> &b) { return a[2] < b[2]; });
        for (const auto &places : byShape) {
            PatternList list;
            list.row = row;
            list.count = int(places.size());
            const int rowsUsed = std::max(1, (list.count + width - 1) / width);
            texels.resize(size_t(row + rowsUsed) * size_t(width), {0.0f, 0.0f, 0.0f, 0.0f});
            for (int k = 0; k < list.count; ++k)
                texels[size_t(row) * width + size_t(k)] = places[size_t(k)];
            row += rowsUsed;
            lists.push_back(list);
        }
        s.lists.push_back(lists);
    }
    if (row == 0)
        return;
    QByteArray data(reinterpret_cast<const char *>(texels.data()), qsizetype(texels.size() * sizeof(texels[0])));
    s.pattern = RhiTextures::createData(width, row, true, data);
}

// Variant D: a shape's packets at each level and the bands they draw in,
// again when the field of view or the LOD bias changes.
ShapeLevels *levelsOf(State &s, int id) {
    ComplexShape *shape = shapeOf(id);
    if (shape == nullptr || !shape->isLoaded())
        return nullptr;
    if (s.levelsFov != Game::cameraFov || s.levelsBias != ShapeLod::lodBias()) {
        s.levelsFov = Game::cameraFov;
        s.levelsBias = ShapeLod::lodBias();
        for (auto &entry : s.shapeLevels)
            entry.second.ready = false;
    }
    ShapeLevels &levels = s.shapeLevels[id];
    const int count = std::max(1, shape->distanceLevelCount());
    auto stateFound = s.shapeStates.find(id);
    if (stateFound == s.shapeStates.end())
        stateFound = s.shapeStates.emplace(id, shape->newState()).first;
    const unsigned int stateId = stateFound->second;
    // The packets taken again every frame: a shape brings its packets'
    // textures up to date when it is pushed (a texture loaded later).
    if (levels.ready && levels.frame == s.frameCount)
        return &levels;
    levels.packets.clear();
    for (int level = 0; level < count; ++level) {
        CaptureQueue capture;
        capture.setShadowCasting(false);
        shape->setCurrentDistanceLevel(stateId, level);
        shape->pushRenderItem(capture, 0, stateId);
        levels.packets.push_back(capture.packets);
    }
    levels.frame = s.frameCount;
    if (levels.ready)
        return &levels;
    // The bands: where ShapeLod picks each level, every half metre.
    levels.near.assign(size_t(count), -1.0f);
    levels.far.assign(size_t(count), -1.0f);
    int previous = -2;
    for (float d = 0.0f; d <= 2048.0f; d += 0.5f) {
        ShapeLod::Place place;
        place.distance = d;
        int level = count > 1 ? ShapeLod::level(*shape, place) : 0;
        if (level >= count)
            level = count - 1;
        if (level != previous) {
            if (previous >= 0)
                levels.far[size_t(previous)] = d;
            if (level >= 0 && levels.near[size_t(level)] < 0.0f)
                levels.near[size_t(level)] = d;
            previous = level;
        }
    }
    if (previous >= 0)
        levels.far[size_t(previous)] = 1e9f;
    const float *bound = shape->getBound();
    levels.height = bound != nullptr ? std::max(0.0f, bound[2] - bound[3]) : 0.0f;
    levels.ready = true;
    for (const auto &packets : levels.packets)
        levels.ready = levels.ready && !packets.empty();
    return levels.ready ? &levels : nullptr;
}

// Variant D: a tile's heights, again when they change; its cells' material
// ids and heights' range, made as cells are asked for.
TileCover *tileOf(State &s, Terrain &terrain, int tileX, int tileZ) {
    const quint64 key = cellKey(tileX, tileZ, 0, 0);
    TileCover &tile = s.tiles[key];
    tile.tileX = tileX;
    tile.tileZ = tileZ;
    tile.seen = true;
    const int cells = CellsPerTile * CellsPerTile;
    if (tile.surfaceRevision != terrain.surfaceRevision()) {
        tile.surfaceRevision = terrain.surfaceRevision();
        if (tile.heights != 0)
            RhiTextures::release(tile.heights);
        tile.heights = 0;
        const int samples = terrain.getSampleCount();
        const float spacing = float(terrain.getGridLayout().sampleSpacing);
        if (terrain.terrainData == nullptr || samples <= 0 || spacing <= 0.0f)
            return nullptr;
        tile.samples = samples;
        tile.spacing = spacing;
        const int side = samples + 1;
        QByteArray data(qsizetype(side) * side * 16, 0);
        float *texels = reinterpret_cast<float *>(data.data());
        for (int z = 0; z < side; ++z)
            for (int x = 0; x < side; ++x)
                texels[(size_t(z) * side + x) * 4] = terrain.terrainData[z][x];
        tile.heights = RhiTextures::createData(side, side, true, data);
        tile.low.assign(size_t(cells), 0.0f);
        tile.high.assign(size_t(cells), 0.0f);
        for (int j = 0; j < CellsPerTile; ++j)
            for (int i = 0; i < CellsPerTile; ++i) {
                float low = 1e9f, high = -1e9f;
                const int x0 = int(std::floor(i * CellSize / spacing)), x1 = int(std::ceil((i + 1) * CellSize / spacing));
                const int z0 = int(std::floor(j * CellSize / spacing)), z1 = int(std::ceil((j + 1) * CellSize / spacing));
                for (int z = std::max(0, z0); z <= std::min(samples, z1); ++z)
                    for (int x = std::max(0, x0); x <= std::min(samples, x1); ++x) {
                        low = std::min(low, terrain.terrainData[z][x]);
                        high = std::max(high, terrain.terrainData[z][x]);
                    }
                tile.low[size_t(j) * CellsPerTile + i] = low;
                tile.high[size_t(j) * CellsPerTile + i] = high;
            }
    }
    if (tile.mapRevision != terrain.coverMapRevision()) {
        tile.mapRevision = terrain.coverMapRevision();
        tile.present.assign(size_t(cells), {0, 0, 0, 0});
        tile.presentDone.assign(size_t(cells), 0);
    }
    if (tile.clearance == 0) {
        tile.clearance = RhiTextures::createData(2048, 2048, false, QByteArray(2048 * 2048, char(255)));
        tile.cleared.assign(size_t(cells), 0);
    }
    return tile.heights != 0 ? &tile : nullptr;
}

// The material ids in a cell (and a texel round it).
const std::array<quint64, 4> &presentIn(TileCover &tile, const TerrainMaterialMap &map, int i, int j) {
    const size_t index = size_t(j) * CellsPerTile + i;
    if (!tile.presentDone[index]) {
        tile.presentDone[index] = 1;
        const int side = map.side();
        const int first = int(std::floor(float(i * CellSize) / TileSize * side)) - 1;
        const int last = int(std::ceil(float((i + 1) * CellSize) / TileSize * side)) + 1;
        const int firstRow = int(std::floor(float(j * CellSize) / TileSize * side)) - 1;
        const int lastRow = int(std::ceil(float((j + 1) * CellSize) / TileSize * side)) + 1;
        std::array<quint64, 4> bits = {0, 0, 0, 0};
        for (int z = firstRow; z <= lastRow; ++z)
            for (int x = first; x <= last; ++x) {
                const int id = map.at(x, z);
                bits[size_t(id >> 6)] |= quint64(1) << (id & 63);
            }
        tile.present[index] = bits;
    }
    return tile.present[index];
}

// A cell's distances to track and road centre lines (0.1 m a step, to
// 25.5 m), into the tile's clearance texture the first time it is drawn.
void clearCell(TileCover &tile, int i, int j) {
    const size_t index = size_t(j) * CellsPerTile + i;
    if (tile.cleared[index])
        return;
    tile.cleared[index] = 1;
    QVector<Vector4f> points;
    points.reserve(CellSize * CellSize);
    const float x0 = -HalfTile + float(i * CellSize), z0 = -HalfTile + float(j * CellSize);
    for (int b = 0; b < CellSize; ++b)
        for (int a = 0; a < CellSize; ++a)
            points.push_back(Vector4f(x0 + a + 0.5f, 0.0f, z0 + b + 0.5f, 1e9f));
    float tilePos[2] = {float(tile.tileX), float(tile.tileZ)};
    float box[4] = {x0, x0 + CellSize, z0, z0 + CellSize};
    if (Game::trackDB != nullptr)
        Game::trackDB->fillNearestSquaredDistanceToTDBXZ(tilePos, points, box, 25.5f);
    if (Game::roadDB != nullptr)
        Game::roadDB->fillNearestSquaredDistanceToTDBXZ(tilePos, points, box, 25.5f);
    QByteArray data(CellSize * CellSize, char(255));
    for (int k = 0; k < points.size(); ++k)
        data[k] = char(quint8(std::min(255.0f, std::sqrt(std::max(0.0f, points[k].c)) * 10.0f)));
    RhiTextures::updateRegion(tile.clearance, i * CellSize, j * CellSize, CellSize, CellSize, data);
}

struct PatternStats {
    int draws = 0;
    qint64 places = 0;
};

// Variant D's draws of one tile.
void pushTile(State &s, RenderQueue &queue, Terrain &terrain, TileCover &tile, int dx, int dz,
              const float *camera, float fx, float fz, bool facing, PatternStats &stats) {
    // TSRE_COVER_THIN=0: every place of a cell drawn, the vertex shader
    // thinning them (to compare).
    static const bool thinByCell = qEnvironmentVariable("TSRE_COVER_THIN") != "0";
    const TerrainMaterialMap *map = terrain.coverMaterialMap();
    const unsigned int mapTexture = terrain.coverMapTexture();
    if (map == nullptr || mapTexture == 0)
        return;
    // The camera in this tile's coordinates.
    const float x = camera[0] - float(dx) * TileSize, z = camera[2] - float(dz) * TileSize;
    // The route materials' local ids in this tile.
    QHash<quint32, QVector<int>> ids;
    for (int id = 0; id < 256; ++id)
        if (const quint32 uid = terrain.coverMaterialUid(id))
            ids[uid].push_back(id);
    queue.pushTransform();
    Mat4::translate(queue.transform(), queue.transform(), float(dx) * TileSize, 0.0f, float(dz) * TileSize);
    for (int layerIndex = 0; layerIndex < s.layers.size() && layerIndex < s.lists.size(); ++layerIndex) {
        const LayerUse &use = s.layers[layerIndex];
        const GroundCoverLayer &layer = use.layer;
        const QVector<int> localIds = ids.value(use.placed.material);
        if (localIds.isEmpty())
            continue;
        // The ground's colour the clumps take on with distance.
        float groundColor[3] = {1.0f, 1.0f, 1.0f};
        const float tint = terrain.coverGroundColor(use.placed.material, groundColor) ? layer.groundTint : 0.0f;
        const float reach = layer.endDistance;
        if (x < -HalfTile - reach || x > HalfTile + reach || z < -HalfTile - reach || z > HalfTile + reach)
            continue;
        // The layer's cells in reach, in front, with its material.
        struct InReach { int i, j; float near, far; };
        std::vector<InReach> cells;
        const int iFirst = std::max(0, int(std::floor((x - reach + HalfTile) / CellSize)));
        const int iLast = std::min(CellsPerTile - 1, int(std::floor((x + reach + HalfTile) / CellSize)));
        const int jFirst = std::max(0, int(std::floor((z - reach + HalfTile) / CellSize)));
        const int jLast = std::min(CellsPerTile - 1, int(std::floor((z + reach + HalfTile) / CellSize)));
        for (int i = iFirst; i <= iLast; ++i)
            for (int j = jFirst; j <= jLast; ++j) {
                const float left = -HalfTile + float(i * CellSize), top = -HalfTile + float(j * CellSize);
                const float ex = std::max({left - x, 0.0f, x - left - CellSize});
                const float ez = std::max({top - z, 0.0f, z - top - CellSize});
                const float near = std::sqrt(ex * ex + ez * ez);
                if (near > reach)
                    continue;
                const float centreX = left + 0.5f * CellSize - x, centreZ = top + 0.5f * CellSize - z;
                if (facing && centreX * fx + centreZ * fz < -float(CellSize))
                    continue;
                const auto &bits = presentIn(tile, *map, i, j);
                bool has = false;
                for (int id : localIds)
                    has = has || (bits[size_t(id >> 6)] & (quint64(1) << (id & 63))) != 0;
                if (!has)
                    continue;
                const float fxDist = std::max(std::abs(left - x), std::abs(left + CellSize - x));
                const float fzDist = std::max(std::abs(top - z), std::abs(top + CellSize - z));
                cells.push_back({i, j, near, std::sqrt(fxDist * fxDist + fzDist * fzDist)});
                if (layer.clearance > 0.0f)
                    clearCell(tile, i, j);
            }
        if (cells.empty())
            continue;
        queue.setShadowCasting(layer.castShadows);
        const QVector<PatternList> &lists = s.lists[layerIndex];
        for (int shapeIndex = 0; shapeIndex < use.shapeIds.size() && shapeIndex < lists.size(); ++shapeIndex) {
            const PatternList &list = lists[shapeIndex];
            ShapeLevels *levels = list.count > 0 ? levelsOf(s, use.shapeIds[shapeIndex]) : nullptr;
            if (levels == nullptr)
                continue;
            for (size_t level = 0; level < levels->packets.size(); ++level) {
                const float near = std::max(0.0f, levels->near[level]);
                const float far = std::min(layer.endDistance, levels->far[level]);
                if (levels->near[level] < 0.0f || near >= far)
                    continue;
                // The band's cells by the share of their places they may keep
                // at their nearest (sixteenths): a draw for each share, its
                // cells' first places (the pattern is by rank).
                std::vector<const InReach *> buckets[17];
                for (const InReach &cell : cells) {
                    if (cell.far < near || cell.near >= far)
                        continue;
                    const float nearest = std::max(cell.near, near);
                    const float keep = thinByCell ? keepShare(layer, nearest) : 1.0f;
                    const int bucket = std::clamp(int(std::ceil(keep * 16.0f)), 0, 16);
                    if (bucket > 0)
                        buckets[bucket].push_back(&cell);
                }
                for (int bucket = 1; bucket <= 16; ++bucket) {
                    const std::vector<const InReach *> &band = buckets[bucket];
                    const int places = std::min(list.count, int(std::ceil(list.count * bucket / 16.0f)));
                    for (size_t first = 0; first < band.size(); first += CoverDraw::MaxCells) {
                        const size_t count = std::min(band.size() - first, size_t(CoverDraw::MaxCells));
                        s.draws.emplace_back();
                        CoverDraw &draw = s.draws.back();
                        draw.instances = places * int(count);
                        draw.pattern = s.pattern;
                        draw.heights = tile.heights;
                        draw.materialMap = mapTexture;
                        draw.clearance = tile.clearance;
                        auto set = [&](int k, float a, float b, float c, float d) {
                            draw.values[k][0] = a; draw.values[k][1] = b; draw.values[k][2] = c; draw.values[k][3] = d;
                        };
                        const float pi = 3.14159265f;
                        const int lattice = layer.patchSize > 0.0f ? std::max(1, int(std::lround(TileSize / layer.patchSize))) : 1;
                        set(0, x, camera[1], z, float(CellSize));
                        set(1, float(places), float(list.row), float(s.patternWidth), levels->height);
                        set(2, layer.scaleMin, layer.scaleMax, layer.align, layer.tilt * pi / 180.0f);
                        set(3, layer.sink, std::cos(layer.slopeMax * pi / 180.0f), std::cos(layer.slopeMin * pi / 180.0f),
                            layer.patchSize > 0.0f ? layer.patchAmount : 0.0f);
                        set(4, near, far, layer.fullDistance, layer.endDistance);
                        set(5, float(lattice), TileSize / float(lattice), float(layerKey(use.placed) & 0xffffffu),
                            float(map->side()));
                        set(6, localIds.value(0, -1), localIds.value(1, -1), localIds.value(2, -1), localIds.value(3, -1));
                        set(7, float(tile.tileX), float(tile.tileZ), float(tile.samples), tile.spacing);
                        set(8, layer.clearance, 1.0f, 1.0f, 0.0f);
                        set(9, groundColor[0], groundColor[1], groundColor[2], tint);
                        float low = 1e9f, high = -1e9f;
                        float minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
                        draw.cells = int(count);
                        for (size_t k = 0; k < count; ++k) {
                            const InReach &cell = *band[first + k];
                            draw.cellData[k][0] = float(cell.i * CellSize);
                            draw.cellData[k][1] = float(cell.j * CellSize);
                            draw.cellData[k][2] = float(cell.i);
                            draw.cellData[k][3] = float(cell.j);
                            const size_t index = size_t(cell.j) * CellsPerTile + cell.i;
                            low = std::min(low, tile.low[index]);
                            high = std::max(high, tile.high[index]);
                            minX = std::min(minX, -HalfTile + float(cell.i * CellSize));
                            maxX = std::max(maxX, -HalfTile + float((cell.i + 1) * CellSize));
                            minZ = std::min(minZ, -HalfTile + float(cell.j * CellSize));
                            maxZ = std::max(maxZ, -HalfTile + float((cell.j + 1) * CellSize));
                        }
                        high += levels->height * layer.scaleMax;
                        const float centre[3] = {0.5f * (minX + maxX), 0.5f * (low + high), 0.5f * (minZ + maxZ)};
                        const float radius = 0.5f * std::sqrt((maxX - minX) * (maxX - minX) + (high - low) * (high - low)
                                                              + (maxZ - minZ) * (maxZ - minZ));
                        for (RenderItem *packet : levels->packets[level]) {
                            RenderItem *item = new RenderItem(*packet);
                            item->shared = false;
                            item->cover = &draw;
                            item->setBounds(centre, radius, nullptr);
                            queue.submitFrameItemGrouped(item);
                            stats.draws++;
                        }
                        stats.places += draw.instances;
                    }
                }
            }
        }
    }
    queue.setShadowCasting(true);
    queue.popTransform();
}

void pushPattern(State &s, RenderQueue &queue, const float *playerT, const float *playerW, const float *target) {
    s.draws.clear();
    s.frameCount++;
    // Shapes not loaded yet asked for (pushing one starts its load; the
    // queue notes it waits for it).
    for (const LayerUse &use : s.layers)
        for (int id : use.shapeIds) {
            ComplexShape *shape = shapeOf(id);
            if (shape == nullptr || shape->isLoaded() || shape->hasLoadFailed())
                continue;
            auto found = s.shapeStates.find(id);
            if (found == s.shapeStates.end())
                found = s.shapeStates.emplace(id, shape->newState()).first;
            shape->pushRenderItem(queue, 0, found->second);
        }
    makePattern(s);
    if (s.pattern == 0)
        return;
    const int cameraTileX = int(playerT[0]), cameraTileZ = int(playerT[1]);
    float fx = target[0] - playerW[0], fz = target[2] - playerW[2];
    const float flat = std::sqrt(fx * fx + fz * fz);
    const bool facing = flat > 1e-4f;
    if (facing) {
        fx /= flat;
        fz /= flat;
    }
    for (TileCover &tile : s.tiles)
        tile.seen = false;
    PatternStats stats;
    // Out of the cube, reflections and views: cover is the main view's.
    queue.setCellBaked(true);
    for (int dx = -1; dx <= 1; ++dx)
        for (int dz = -1; dz <= 1; ++dz) {
            const int tileX = cameraTileX + dx, tileZ = cameraTileZ + dz;
            const float x = playerW[0] - float(dx) * TileSize, z = playerW[2] - float(dz) * TileSize;
            if (x < -HalfTile - s.reach || x > HalfTile + s.reach || z < -HalfTile - s.reach || z > HalfTile + s.reach)
                continue;
            Terrain *terrain = Game::terrainLib->getTerrainByXY(tileX, tileZ, false);
            if (terrain == nullptr || !terrain->loaded || terrain->coverMaterialMap() == nullptr)
                continue;
            TileCover *tile = tileOf(s, *terrain, tileX, tileZ);
            if (tile != nullptr)
                pushTile(s, queue, *terrain, *tile, dx, dz, playerW, fx, fz, facing, stats);
        }
    queue.setCellBaked(false);
    // Tiles out of reach freed.
    for (auto it = s.tiles.begin(); it != s.tiles.end();) {
        if (!it->seen) {
            RhiTextures::release(it->heights);
            RhiTextures::release(it->clearance);
            it = s.tiles.erase(it);
        } else {
            ++it;
        }
    }
    s.report.draws = stats.draws;
    s.report.places = stats.places;
}

// Variant C, the user's hash levels: 8 m cells, a layer's clumps of a cell
// baked into one mesh a level. A cell all of the layer's material shares
// one of BakedVariants meshes (by its place's hash, turned and mirrored by
// the vertex shader); a cell with some of it, an edge, has a mesh of its
// own content (the clumps its material keeps), shared by cells of equal
// content. The vertex shader stands each clump on the ground, turns and
// sizes it, and rejects it by the patches, the slope, the clearance, the
// band and the thinning, as in D; the instances are the cells.
constexpr int BakedCell = 8;
constexpr int BakedPerTile = 2048 / BakedCell;
constexpr int BakedVariants = 4;

struct BakedPlace {
    float x, z, rank, random, keep;
    int shape;
};

// A layer's places in a cell for a variant, by rank.
std::vector<BakedPlace> bakedPlaces(const LayerUse &use, int variant) {
    const GroundCoverLayer &layer = use.layer;
    const int rows = std::clamp(int(std::lround(float(BakedCell) * std::sqrt(layer.density * (1.0f + layer.patchAmount)))),
                                1, 256);
    const float step = float(BakedCell) / float(rows);
    float weightSum = 0.0f;
    for (const auto &shape : layer.shapes)
        weightSum += shape.weight;
    const quint64 key = layerKey(use.placed) ^ mix(0xc0de0000ull + quint64(variant));
    std::vector<BakedPlace> places;
    for (int a = 0; a < rows; ++a)
        for (int b = 0; b < rows; ++b) {
            Random random(key ^ mix((quint64(quint32(a)) << 32) | quint64(quint32(b))));
            BakedPlace place;
            place.x = (float(a) + random.next()) * step;
            place.z = (float(b) + random.next()) * step;
            float chosen = random.next() * weightSum;
            place.shape = 0;
            for (; place.shape < layer.shapes.size() - 1; ++place.shape) {
                chosen -= layer.shapes[place.shape].weight;
                if (chosen < 0.0f)
                    break;
            }
            place.rank = random.next();
            place.random = random.next();
            place.keep = random.next();
            places.push_back(place);
        }
    std::sort(places.begin(), places.end(), [](const BakedPlace &a, const BakedPlace &b) { return a.rank < b.rank; });
    return places;
}

// A shape file's levels on the CPU (read once).
const std::vector<std::vector<float>> *shapeVertices(State &s, const QString &file) {
    auto found = s.levelVertices.find(file);
    if (found == s.levelVertices.end()) {
        std::vector<std::vector<float>> levels;
        const QString route = Game::root + "/ROUTES/" + Game::route;
        GltfShape::readLevelVertices(route + "/SHAPES/" + file, route + "/TEXTURES", levels);
        found = s.levelVertices.insert(file, levels);
    }
    return found->empty() ? nullptr : &found.value();
}

// The places' clumps merged, a mesh a level (levels of the layer's first
// shape); false while a shape's vertices cannot be read.
bool bake(State &s, const LayerUse &use, const std::vector<BakedPlace> &places, int levelCount, BakedMesh &out) {
    std::vector<const std::vector<std::vector<float>> *> shapes;
    for (const auto &shape : use.layer.shapes) {
        const auto *levels = shapeVertices(s, shape.file);
        if (levels == nullptr)
            return false;
        shapes.push_back(levels);
    }
    out = BakedMesh();
    out.places = int(places.size());
    constexpr int Floats = RenderItem::PBR;
    for (int level = 0; level < levelCount; ++level) {
        std::vector<float> vertices;
        std::vector<int> prefix;
        prefix.reserve(places.size() + 1);
        for (const BakedPlace &place : places) {
            prefix.push_back(int(vertices.size() / Floats));
            const auto &levels = *shapes[size_t(place.shape)];
            const std::vector<float> &clump = levels[size_t(std::min(level, int(levels.size()) - 1))];
            const size_t first = vertices.size();
            vertices.insert(vertices.end(), clump.begin(), clump.end());
            const float coded = (std::floor(place.rank * 1024.0f) + place.random * 0.999f) / 1024.0f;
            for (size_t at = first; at + Floats <= vertices.size(); at += Floats) {
                vertices[at + 8] = coded;
                vertices[at + 13] = place.x;
                vertices[at + 14] = place.z;
            }
        }
        prefix.push_back(int(vertices.size() / Floats));
        out.bytes += qint64(vertices.size() * sizeof(float));
        MeshData data;
        data.layout = RenderItem::PBR;
        data.vertices = std::move(vertices);
        out.levels.push_back(Meshes::create(std::move(data)));
        out.prefix.push_back(std::move(prefix));
    }
    return true;
}

// What an 8 m cell holds of a layer's material (its texels and one round
// them): none, all (uniform) or some (an edge, and its content's hash).
quint8 bakedKind(BakedTile &tile, const TerrainMaterialMap &map, const QVector<int> &ids, int bi, int bj) {
    const size_t index = size_t(bj) * BakedPerTile + bi;
    if (tile.kind[index] != 0)
        return tile.kind[index];
    const int side = map.side();
    const int first = int(std::floor(float(bi * BakedCell) / TileSize * side)) - 1;
    const int last = int(std::ceil(float((bi + 1) * BakedCell) / TileSize * side)) + 1;
    const int firstRow = int(std::floor(float(bj * BakedCell) / TileSize * side)) - 1;
    const int lastRow = int(std::ceil(float((bj + 1) * BakedCell) / TileSize * side)) + 1;
    int matching = 0, all = 0;
    quint64 hash = 0x51ed27aa9e3779b9ull;
    for (int z = firstRow; z <= lastRow; ++z)
        for (int x = first; x <= last; ++x) {
            const bool is = ids.contains(map.at(x, z));
            matching += is ? 1 : 0;
            all++;
            hash = mix(hash ^ (is ? 1ull : 2ull));
        }
    tile.kind[index] = matching == 0 ? 1 : matching == all ? 2 : 3;
    tile.edgeKey[index] = hash;
    return tile.kind[index];
}

void pushBakedTile(State &s, RenderQueue &queue, Terrain &terrain, TileCover &tile, int dx, int dz,
                   const float *camera, float fx, float fz, bool facing, PatternStats &stats, QElapsedTimer &budget) {
    const TerrainMaterialMap *map = terrain.coverMaterialMap();
    if (map == nullptr)
        return;
    const float x = camera[0] - float(dx) * TileSize, z = camera[2] - float(dz) * TileSize;
    QHash<quint32, QVector<int>> ids;
    for (int id = 0; id < 256; ++id)
        if (const quint32 uid = terrain.coverMaterialUid(id))
            ids[uid].push_back(id);
    Ground ground;
    ground.tileX = tile.tileX;
    ground.tileZ = tile.tileZ;
    ground.map = map;
    for (int id = 0; id < 256; ++id)
        ground.uids[id] = terrain.coverMaterialUid(id);
    queue.pushTransform();
    Mat4::translate(queue.transform(), queue.transform(), float(dx) * TileSize, 0.0f, float(dz) * TileSize);
    for (int layerIndex = 0; layerIndex < s.layers.size(); ++layerIndex) {
        const LayerUse &use = s.layers[layerIndex];
        const GroundCoverLayer &layer = use.layer;
        const QVector<int> localIds = ids.value(use.placed.material);
        if (localIds.isEmpty() || use.shapeIds.isEmpty())
            continue;
        float groundColor[3] = {1.0f, 1.0f, 1.0f};
        const float tint = terrain.coverGroundColor(use.placed.material, groundColor) ? layer.groundTint : 0.0f;
        const float reach = layer.endDistance;
        if (x < -HalfTile - reach || x > HalfTile + reach || z < -HalfTile - reach || z > HalfTile + reach)
            continue;
        ShapeLevels *levels = levelsOf(s, use.shapeIds[0]);
        if (levels == nullptr)
            continue;
        float shapeHeight = 0.0f;
        int heightCount = 0;
        for (int id : use.shapeIds)
            if (ShapeLevels *other = levelsOf(s, id)) {
                shapeHeight += other->height;
                heightCount++;
            }
        shapeHeight /= float(std::max(1, heightCount));
        BakedTile &kinds = s.bakedTiles[cellKey(tile.tileX, tile.tileZ, layerIndex, 0)];
        if (kinds.mapRevision != terrain.coverMapRevision()) {
            kinds.mapRevision = terrain.coverMapRevision();
            kinds.kind.assign(size_t(BakedPerTile) * BakedPerTile, 0);
            kinds.edgeKey.assign(size_t(BakedPerTile) * BakedPerTile, 0);
        }
        // The cells in reach by their mesh.
        struct InReach { int i, j; float near, far; };
        QHash<quint64, std::vector<InReach>> byMesh;
        QHash<quint64, std::pair<int, quint8>> meshOf;  // variant, kind
        const int iFirst = std::max(0, int(std::floor((x - reach + HalfTile) / BakedCell)));
        const int iLast = std::min(BakedPerTile - 1, int(std::floor((x + reach + HalfTile) / BakedCell)));
        const int jFirst = std::max(0, int(std::floor((z - reach + HalfTile) / BakedCell)));
        const int jLast = std::min(BakedPerTile - 1, int(std::floor((z + reach + HalfTile) / BakedCell)));
        for (int i = iFirst; i <= iLast; ++i)
            for (int j = jFirst; j <= jLast; ++j) {
                const float left = -HalfTile + float(i * BakedCell), top = -HalfTile + float(j * BakedCell);
                const float ex = std::max({left - x, 0.0f, x - left - BakedCell});
                const float ez = std::max({top - z, 0.0f, z - top - BakedCell});
                const float near = std::sqrt(ex * ex + ez * ez);
                if (near > reach)
                    continue;
                const float centreX = left + 0.5f * BakedCell - x, centreZ = top + 0.5f * BakedCell - z;
                if (facing && centreX * fx + centreZ * fz < -float(BakedCell))
                    continue;
                const quint8 kind = bakedKind(kinds, *map, localIds, i, j);
                if (kind == 1)
                    continue;
                const int variant = int(mix((quint64(quint32(tile.tileX)) << 32 | quint32(tile.tileZ)) ^ (quint64(i) << 20)
                                            ^ quint64(j) ^ quint64(layerIndex) << 40) % BakedVariants);
                const quint64 key = kind == 2
                        ? mix(quint64(layerIndex + 1) << 8 | quint64(variant))
                        : mix(kinds.edgeKey[size_t(j) * BakedPerTile + i] ^ mix(quint64(layerIndex + 1) << 8 | quint64(variant))) | 1;
                const float fxDist = std::max(std::abs(left - x), std::abs(left + BakedCell - x));
                const float fzDist = std::max(std::abs(top - z), std::abs(top + BakedCell - z));
                byMesh[key].push_back({i, j, near, std::sqrt(fxDist * fxDist + fzDist * fzDist)});
                meshOf[key] = {variant, kind};
                if (layer.clearance > 0.0f)
                    clearCell(tile, i * BakedCell / CellSize, j * BakedCell / CellSize);
            }
        queue.setShadowCasting(layer.castShadows);
        for (auto group = byMesh.cbegin(); group != byMesh.cend(); ++group) {
            auto found = s.baked.find(group.key());
            if (found == s.baked.end()) {
                // Made within the frame's budget; drawn from the next frames.
                if (!Game::ignoreLoadLimits && budget.nsecsElapsed() / 1e6 > switches().budgetMs)
                    continue;
                QElapsedTimer making;
                making.start();
                const auto &[variant, kind] = meshOf.value(group.key());
                std::vector<BakedPlace> places = bakedPlaces(use, variant);
                if (kind == 3) {
                    // An edge: the places its material keeps (the cell is
                    // one of those of equal content).
                    const InReach &any = group.value().front();
                    std::vector<BakedPlace> kept;
                    for (const BakedPlace &place : places) {
                        const float px = -HalfTile + float(any.i * BakedCell) + place.x;
                        const float pz = -HalfTile + float(any.j * BakedCell) + place.z;
                        if (place.keep < materialWeight(ground, use.placed.material, px, pz))
                            kept.push_back(place);
                    }
                    places.swap(kept);
                }
                BakedMesh mesh;
                if (!bake(s, use, places, int(levels->packets.size()), mesh))
                    continue;
                mesh.uniform = kind == 2;
                s.bakedBytes += mesh.bytes;
                found = s.baked.insert(group.key(), mesh);
                s.bakes++;
                s.bakeMs += making.nsecsElapsed() / 1e6;
            }
            BakedMesh &mesh = found.value();
            mesh.usedFrame = s.frameCount;
            if (mesh.places == 0)
                continue;
            for (size_t level = 0; level < levels->packets.size() && level < mesh.levels.size(); ++level) {
                const float near = std::max(0.0f, levels->near[level]);
                const float far = std::min(layer.endDistance, levels->far[level]);
                if (levels->near[level] < 0.0f || near >= far || levels->packets[level].empty())
                    continue;
                std::vector<const InReach *> buckets[17];
                for (const InReach &cell : group.value()) {
                    if (cell.far < near || cell.near >= far)
                        continue;
                    const float nearest = std::max(cell.near, near);
                    const float keep = keepShare(layer, nearest);
                    const int bucket = std::clamp(int(std::ceil(keep * 16.0f)), 0, 16);
                    if (bucket > 0)
                        buckets[bucket].push_back(&cell);
                }
                for (int bucket = 1; bucket <= 16; ++bucket) {
                    const std::vector<const InReach *> &band = buckets[bucket];
                    const int places = std::min(mesh.places, int(std::ceil(mesh.places * bucket / 16.0f)));
                    const int vertices = mesh.prefix[level][size_t(places)];
                    if (vertices <= 0)
                        continue;
                    for (size_t first = 0; first < band.size(); first += CoverDraw::MaxCells) {
                        const size_t count = std::min(band.size() - first, size_t(CoverDraw::MaxCells));
                        s.draws.emplace_back();
                        CoverDraw &draw = s.draws.back();
                        draw.baked = true;
                        draw.instances = int(count);
                        draw.pattern = 0;
                        draw.heights = tile.heights;
                        draw.materialMap = 0;
                        draw.clearance = tile.clearance;
                        auto set = [&](int k, float a, float b, float c, float d) {
                            draw.values[k][0] = a; draw.values[k][1] = b; draw.values[k][2] = c; draw.values[k][3] = d;
                        };
                        const float pi = 3.14159265f;
                        const int lattice = layer.patchSize > 0.0f ? std::max(1, int(std::lround(TileSize / layer.patchSize))) : 1;
                        set(0, x, camera[1], z, float(BakedCell));
                        set(1, float(places), 0.0f, 0.0f, shapeHeight);
                        set(2, layer.scaleMin, layer.scaleMax, layer.align, layer.tilt * pi / 180.0f);
                        set(3, layer.sink, std::cos(layer.slopeMax * pi / 180.0f), std::cos(layer.slopeMin * pi / 180.0f),
                            layer.patchSize > 0.0f ? layer.patchAmount : 0.0f);
                        set(4, near, far, layer.fullDistance, layer.endDistance);
                        set(5, float(lattice), TileSize / float(lattice), float(layerKey(use.placed) & 0xffffffu), 0.0f);
                        set(6, -1.0f, -1.0f, -1.0f, -1.0f);
                        set(7, float(tile.tileX), float(tile.tileZ), float(tile.samples), tile.spacing);
                        set(8, layer.clearance, 1.0f, mesh.uniform ? 1.0f : 0.0f, 0.0f);
                        set(9, groundColor[0], groundColor[1], groundColor[2], tint);
                        float low = 1e9f, high = -1e9f;
                        float minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
                        draw.cells = int(count);
                        for (size_t k = 0; k < count; ++k) {
                            const InReach &cell = *band[first + k];
                            draw.cellData[k][0] = float(cell.i * BakedCell);
                            draw.cellData[k][1] = float(cell.j * BakedCell);
                            draw.cellData[k][2] = float(cell.i);
                            draw.cellData[k][3] = float(cell.j);
                            const size_t index = size_t(cell.j * BakedCell / CellSize) * CellsPerTile
                                    + size_t(cell.i * BakedCell / CellSize);
                            low = std::min(low, tile.low[index]);
                            high = std::max(high, tile.high[index]);
                            minX = std::min(minX, -HalfTile + float(cell.i * BakedCell));
                            maxX = std::max(maxX, -HalfTile + float((cell.i + 1) * BakedCell));
                            minZ = std::min(minZ, -HalfTile + float(cell.j * BakedCell));
                            maxZ = std::max(maxZ, -HalfTile + float((cell.j + 1) * BakedCell));
                        }
                        high += shapeHeight * layer.scaleMax;
                        const float centre[3] = {0.5f * (minX + maxX), 0.5f * (low + high), 0.5f * (minZ + maxZ)};
                        const float radius = 0.5f * std::sqrt((maxX - minX) * (maxX - minX) + (high - low) * (high - low)
                                                              + (maxZ - minZ) * (maxZ - minZ));
                        RenderItem *item = new RenderItem(*levels->packets[level].front());
                        item->shared = false;
                        item->cover = &draw;
                        item->msMatrix = nullptr;
                        item->mesh.handle = mesh.levels[level];
                        item->mesh.layout = RenderItem::PBR;
                        item->mesh.primitive = RenderItem::PRIMITIVE_TRIANGLES;
                        item->mesh.indexed = false;
                        item->mesh.first = 0;
                        item->mesh.count = unsigned(vertices);
                        item->mesh.baseVertex = 0;
                        item->setBounds(centre, radius, nullptr);
                        queue.submitFrameItemGrouped(item);
                        stats.draws++;
                        stats.places += qint64(places) * qint64(count);
                    }
                }
            }
        }
    }
    queue.setShadowCasting(true);
    queue.popTransform();
}

void pushBaked(State &s, RenderQueue &queue, const float *playerT, const float *playerW, const float *target) {
    s.draws.clear();
    s.frameCount++;
    s.bakes = 0;
    s.bakeMs = 0.0;
    for (const LayerUse &use : s.layers)
        for (int id : use.shapeIds) {
            ComplexShape *shape = shapeOf(id);
            if (shape == nullptr || shape->isLoaded() || shape->hasLoadFailed())
                continue;
            auto found = s.shapeStates.find(id);
            if (found == s.shapeStates.end())
                found = s.shapeStates.emplace(id, shape->newState()).first;
            shape->pushRenderItem(queue, 0, found->second);
        }
    const int cameraTileX = int(playerT[0]), cameraTileZ = int(playerT[1]);
    float fx = target[0] - playerW[0], fz = target[2] - playerW[2];
    const float flat = std::sqrt(fx * fx + fz * fz);
    const bool facing = flat > 1e-4f;
    if (facing) {
        fx /= flat;
        fz /= flat;
    }
    for (TileCover &tile : s.tiles)
        tile.seen = false;
    PatternStats stats;
    QElapsedTimer budget;
    budget.start();
    queue.setCellBaked(true);
    for (int dx = -1; dx <= 1; ++dx)
        for (int dz = -1; dz <= 1; ++dz) {
            const int tileX = cameraTileX + dx, tileZ = cameraTileZ + dz;
            const float x = playerW[0] - float(dx) * TileSize, z = playerW[2] - float(dz) * TileSize;
            if (x < -HalfTile - s.reach || x > HalfTile + s.reach || z < -HalfTile - s.reach || z > HalfTile + s.reach)
                continue;
            Terrain *terrain = Game::terrainLib->getTerrainByXY(tileX, tileZ, false);
            if (terrain == nullptr || !terrain->loaded || terrain->coverMaterialMap() == nullptr)
                continue;
            TileCover *tile = tileOf(s, *terrain, tileX, tileZ);
            if (tile != nullptr)
                pushBakedTile(s, queue, *terrain, *tile, dx, dz, playerW, fx, fz, facing, stats, budget);
        }
    queue.setCellBaked(false);
    for (auto it = s.tiles.begin(); it != s.tiles.end();) {
        if (!it->seen) {
            RhiTextures::release(it->heights);
            RhiTextures::release(it->clearance);
            it = s.tiles.erase(it);
        } else {
            ++it;
        }
    }
    // Meshes not drawn for a while freed.
    for (auto it = s.baked.begin(); it != s.baked.end();) {
        if (s.frameCount - it->usedFrame > 600) {
            for (MeshHandle &handle : it->levels)
                Meshes::release(handle);
            s.bakedBytes -= it->bytes;
            it = s.baked.erase(it);
        } else {
            ++it;
        }
    }
    s.report.draws = stats.draws;
    s.report.places = stats.places;
    s.report.bakedMeshes = s.baked.size();
    s.report.bakedBytes = s.bakedBytes;
    s.report.bakes = s.bakes;
    s.report.bakeMs = s.bakeMs;
}

// Variant B: a made cell's clumps by layer, shape and rank into its slot of
// the pool texture (four RGBA32F texels a clump: three columns with the
// position, then the rank).
void uploadCell(State &s, Cell &cell) {
    if (s.pool == 0) {
        s.pool = RhiTextures::createData(PoolWidth, PoolRows * PoolSlots, true,
                                         QByteArray(qsizetype(PoolWidth) * PoolRows * PoolSlots * 16, 0));
        s.freeSlots.clear();
        for (int slot = PoolSlots - 1; slot >= 0; --slot)
            s.freeSlots.push_back(slot);
    }
    if (s.pool == 0)
        return;
    if (cell.slot < 0) {
        if (s.freeSlots.empty()) {
            qWarning() << "Ground cover: the pool is full";
            return;
        }
        cell.slot = s.freeSlots.back();
        s.freeSlots.pop_back();
    }
    std::sort(cell.clumps.begin(), cell.clumps.end(), [](const Clump &a, const Clump &b) {
        if (a.layer != b.layer)
            return a.layer < b.layer;
        if (a.shape != b.shape)
            return a.shape < b.shape;
        return a.rank < b.rank;
    });
    if (cell.clumps.size() > size_t(SlotClumps)) {
        qWarning() << "Ground cover: a cell's" << cell.clumps.size() << "clumps cut to" << SlotClumps;
        cell.clumps.resize(size_t(SlotClumps));
    }
    cell.runs.clear();
    cell.low = 1e9f;
    cell.high = -1e9f;
    const int rows = std::max(1, int((cell.clumps.size() * 4 + PoolWidth - 1) / PoolWidth));
    QByteArray data(qsizetype(rows) * PoolWidth * 16, 0);
    float *texels = reinterpret_cast<float *>(data.data());
    for (size_t k = 0; k < cell.clumps.size(); ++k) {
        const Clump &c = cell.clumps[k];
        float *t = texels + k * 16;
        for (int column = 0; column < 3; ++column) {
            t[column * 4 + 0] = c.basis[column * 3 + 0];
            t[column * 4 + 1] = c.basis[column * 3 + 1];
            t[column * 4 + 2] = c.basis[column * 3 + 2];
            t[column * 4 + 3] = c.position[column];
        }
        t[12] = c.rank;
        const quint32 key = quint32(c.layer) << 16 | c.shape;
        auto run = cell.runs.find(key);
        if (run == cell.runs.end())
            cell.runs.insert(key, {int(k), 1});
        else
            run->second++;
        cell.low = std::min(cell.low, c.position[1]);
        cell.high = std::max(cell.high, c.position[1]);
    }
    RhiTextures::updateRegion(s.pool, 0, cell.slot * PoolRows, PoolWidth, rows, data);
}

// The main view's (setMainView): vertical field of view (radians), aspect.
float mainViewFov = 0.0f, mainViewAspect = 1.0f;

// Variant B's draws: per tile, layer, shape and level, the runs of the cells
// in reach (each its first clumps by the share its nearest point keeps).
void pushRecords(State &s, RenderQueue &queue, const float *playerT, const float *playerW, const float *target) {
    // TSRE_COVER_CELL_LOD=1: a cell drawn at one level only, its nearest
    // point's (no band test in the shader; coarser levels): to measure what
    // the shader's band rejection costs.
    static const bool cellLevel = qEnvironmentVariableIntValue("TSRE_COVER_CELL_LOD") == 1;
    // TSRE_COVER_FRUSTUM=1: a cell drawn only within the main view, a cone
    // round its direction as wide as its frustum's corners and a degree
    // holding the cell's box (as world cells' far ones); otherwise every
    // cell not wholly behind the camera. The Deck's B sent 4 to 5 times A's
    // clumps (2026-12-09): this measures the frustum's share. The sun's
    // maps lose the casters outside the view (short shadows of grass and
    // stones at the view's edges).
    static const bool frustum = qEnvironmentVariableIntValue("TSRE_COVER_FRUSTUM") == 1;
    float look[3] = {target[0] - playerW[0], target[1] - playerW[1], target[2] - playerW[2]};
    const float lookLength = std::sqrt(look[0] * look[0] + look[1] * look[1] + look[2] * look[2]);
    const float coneHalf = mainViewFov > 0.0f
            ? std::atan(std::tan(0.5f * mainViewFov) * std::sqrt(1.0f + mainViewAspect * mainViewAspect)) + 0.0175f
            : 0.0f;
    const bool cone = frustum && coneHalf > 0.0f && coneHalf < 1.55f && lookLength > 1e-4f;
    const float cosHalf = std::cos(coneHalf), sinHalf = std::sin(coneHalf);
    if (cone)
        for (float &v : look)
            v /= lookLength;
    qint64 kept = 0, outOfBand = 0, thinned = 0;
    s.draws.clear();
    s.frameCount++;
    for (const LayerUse &use : s.layers)
        for (int id : use.shapeIds) {
            ComplexShape *shape = shapeOf(id);
            if (shape == nullptr || shape->isLoaded() || shape->hasLoadFailed())
                continue;
            auto found = s.shapeStates.find(id);
            if (found == s.shapeStates.end())
                found = s.shapeStates.emplace(id, shape->newState()).first;
            shape->pushRenderItem(queue, 0, found->second);
        }
    if (s.pool == 0)
        return;
    const int cameraTileX = int(playerT[0]), cameraTileZ = int(playerT[1]);
    float fx = target[0] - playerW[0], fz = target[2] - playerW[2];
    const float flat = std::sqrt(fx * fx + fz * fz);
    const bool facing = flat > 1e-4f;
    if (facing) {
        fx /= flat;
        fz /= flat;
    }
    PatternStats stats;
    queue.setCellBaked(true);
    // The cells by tile.
    QHash<quint64, std::vector<const Cell *>> byTile;
    for (const Cell &cell : s.cells)
        if (cell.slot >= 0 && !cell.clumps.empty())
            byTile[(quint64(quint32(cell.tileX)) << 32) | quint32(cell.tileZ)].push_back(&cell);
    for (auto tile = byTile.cbegin(); tile != byTile.cend(); ++tile) {
        const Cell &first = *tile.value().front();
        const int dx = first.tileX - cameraTileX, dz = first.tileZ - cameraTileZ;
        const float x = playerW[0] - float(dx) * TileSize, z = playerW[2] - float(dz) * TileSize;
        queue.pushTransform();
        Mat4::translate(queue.transform(), queue.transform(), float(dx) * TileSize, 0.0f, float(dz) * TileSize);
        const Terrain *terrain = Game::terrainLib->getTerrainByXY(first.tileX, first.tileZ, false);
        for (int layerIndex = 0; layerIndex < s.layers.size(); ++layerIndex) {
            const LayerUse &use = s.layers[layerIndex];
            const GroundCoverLayer &layer = use.layer;
            queue.setShadowCasting(layer.castShadows);
            float groundColor[3] = {1.0f, 1.0f, 1.0f};
            const float tint = terrain != nullptr && terrain->coverGroundColor(use.placed.material, groundColor)
                    ? layer.groundTint : 0.0f;
            for (int shapeIndex = 0; shapeIndex < use.shapeIds.size(); ++shapeIndex) {
                ShapeLevels *levels = levelsOf(s, use.shapeIds[shapeIndex]);
                if (levels == nullptr)
                    continue;
                const quint32 key = quint32(layerIndex) << 16 | quint32(shapeIndex);
                for (size_t level = 0; level < levels->packets.size(); ++level) {
                    const float near = std::max(0.0f, levels->near[level]);
                    const float far = std::min(layer.endDistance, levels->far[level]);
                    if (levels->near[level] < 0.0f || near >= far || levels->packets[level].empty())
                        continue;
                    struct Run { int first, count; const Cell *cell; };
                    std::vector<Run> runs;
                    for (const Cell *cell : tile.value()) {
                        const auto run = cell->runs.constFind(key);
                        if (run == cell->runs.constEnd())
                            continue;
                        const float left = -HalfTile + float(cell->i * CellSize), top = -HalfTile + float(cell->j * CellSize);
                        const float ex = std::max({left - x, 0.0f, x - left - CellSize});
                        const float ez = std::max({top - z, 0.0f, z - top - CellSize});
                        const float cellNear = std::sqrt(ex * ex + ez * ez);
                        const float fxDist = std::max(std::abs(left - x), std::abs(left + CellSize - x));
                        const float fzDist = std::max(std::abs(top - z), std::abs(top + CellSize - z));
                        const float cellFar = std::sqrt(fxDist * fxDist + fzDist * fzDist);
                        if (cellFar < near || cellNear >= far)
                            continue;
                        if (cellLevel && (cellNear < near && level > 0))
                            continue;
                        const float centreX = left + 0.5f * CellSize - x, centreZ = top + 0.5f * CellSize - z;
                        if (facing && centreX * fx + centreZ * fz < -float(CellSize))
                            continue;
                        if (cone) {
                            // The cell's box: its square, its ground's heights
                            // and the shape's height above them.
                            const float top = cell->high + levels->height * layer.scaleMax;
                            const float to[3] = {centreX, 0.5f * (cell->low + top) - playerW[1], centreZ};
                            const float distance = std::sqrt(to[0] * to[0] + to[1] * to[1] + to[2] * to[2]);
                            const float radius = 0.5f * std::sqrt(2.0f * float(CellSize * CellSize)
                                                                  + (top - cell->low) * (top - cell->low));
                            if (distance > radius) {
                                const float sinOwn = radius / distance;
                                const float cosOwn = std::sqrt(1.0f - sinOwn * sinOwn);
                                const float cosTo = (to[0] * look[0] + to[1] * look[1] + to[2] * look[2]) / distance;
                                if (cosTo < cosHalf * cosOwn - sinHalf * sinOwn)
                                    continue;
                            }
                        }
                        const float nearest = std::max(cellNear, near);
                        const float keep = keepShare(layer, nearest);
                        const int count = std::min(run->second, int(std::ceil(run->second * std::max(0.0f, keep))));
                        if (count > 0)
                            runs.push_back({cell->slot * SlotClumps + run->first, count, cell});
                        // What the vertex shader will do with each instance
                        // (GroundCover.glsl, TSRE_COVER_RECORDS): its band,
                        // then its rank against its own distance's share.
                        if (switches().stats)
                            for (int k = 0; k < count; ++k) {
                                const Clump &clump = cell->clumps[size_t(run->first + k)];
                                const float distance = std::hypot(clump.position[0] - x, clump.position[2] - z);
                                const float bandNear = cellLevel ? 0.0f : near;
                                const float bandFar = cellLevel ? layer.endDistance : far;
                                if (distance < bandNear || distance >= bandFar)
                                    outOfBand++;
                                else if (clump.rank >= keepShare(layer, distance))
                                    thinned++;
                                else
                                    kept++;
                            }
                    }
                    for (size_t firstRun = 0; firstRun < runs.size(); firstRun += CoverDraw::MaxCells) {
                        const size_t count = std::min(runs.size() - firstRun, size_t(CoverDraw::MaxCells));
                        s.draws.emplace_back();
                        CoverDraw &draw = s.draws.back();
                        draw.records = true;
                        draw.pattern = s.pool;
                        int instances = 0;
                        float low = 1e9f, high = -1e9f;
                        float minX = 1e9f, maxX = -1e9f, minZ = 1e9f, maxZ = -1e9f;
                        for (size_t k = 0; k < count; ++k) {
                            const Run &run = runs[firstRun + k];
                            draw.cellData[k][0] = float(run.first);
                            draw.cellData[k][1] = float(run.count);
                            draw.cellData[k][2] = float(instances);
                            draw.cellData[k][3] = 0.0f;
                            instances += run.count;
                            low = std::min(low, run.cell->low);
                            high = std::max(high, run.cell->high);
                            minX = std::min(minX, -HalfTile + float(run.cell->i * CellSize));
                            maxX = std::max(maxX, -HalfTile + float((run.cell->i + 1) * CellSize));
                            minZ = std::min(minZ, -HalfTile + float(run.cell->j * CellSize));
                            maxZ = std::max(maxZ, -HalfTile + float((run.cell->j + 1) * CellSize));
                        }
                        draw.cells = int(count);
                        draw.instances = instances;
                        auto set = [&](int k, float a, float b, float c, float d) {
                            draw.values[k][0] = a; draw.values[k][1] = b; draw.values[k][2] = c; draw.values[k][3] = d;
                        };
                        set(0, x, playerW[1], z, float(CellSize));
                        set(1, float(count), 0.0f, float(PoolWidth), 0.0f);
                        if (cellLevel)
                            set(4, 0.0f, layer.endDistance, layer.fullDistance, layer.endDistance);
                        else
                            set(4, near, far, layer.fullDistance, layer.endDistance);
                        set(9, groundColor[0], groundColor[1], groundColor[2], tint);
                        high += levels->height * layer.scaleMax;
                        const float centre[3] = {0.5f * (minX + maxX), 0.5f * (low + high), 0.5f * (minZ + maxZ)};
                        const float radius = 0.5f * std::sqrt((maxX - minX) * (maxX - minX) + (high - low) * (high - low)
                                                              + (maxZ - minZ) * (maxZ - minZ));
                        for (RenderItem *packet : levels->packets[level]) {
                            RenderItem *item = new RenderItem(*packet);
                            item->shared = false;
                            item->cover = &draw;
                            item->setBounds(centre, radius, nullptr);
                            queue.submitFrameItemGrouped(item);
                            stats.draws++;
                        }
                        stats.places += instances;
                    }
                }
            }
        }
        queue.popTransform();
    }
    queue.setShadowCasting(true);
    queue.setCellBaked(false);
    s.report.draws = stats.draws;
    s.report.places = stats.places;
    s.report.kept = kept;
    s.report.outOfBand = outOfBand;
    s.report.thinned = thinned;
}

} // namespace

Mode mode() {
    return switches().mode;
}

void setMainView(float verticalFov, float aspect) {
    mainViewFov = verticalFov;
    mainViewAspect = aspect > 0.0f ? aspect : 1.0f;
}

void frame(Route &route, const float *playerT, const float *playerW) {
    Q_UNUSED(route);
    State &s = state();
    if (switches().mode == Mode::Off)
        return;
    if (!s.setUp) {
        s.setUp = true;
        RhiContext *context = RhiContext::instance();
        s.drawable = Game::renderBackend != QLatin1String("opengl") && context != nullptr && context->rhi() != nullptr;
        if (!s.drawable)
            qInfo() << "Ground cover: off (the OpenGL renderer)";
    }
    if (!s.drawable || Game::terrainLib == nullptr)
        return;
    QElapsedTimer clock;
    clock.start();
    readLayers(s);
    s.report.made = 0;
    s.report.makeMs = 0.0;
    if (s.layers.isEmpty()) {
        s.cells.clear();
        s.report.cells = 0;
        s.report.clumps = 0;
        return;
    }
    const bool shapesKnown = shapeHeights(s);
    // Variants C and D place nothing on the CPU.
    if (switches().mode == Mode::Pattern || switches().mode == Mode::Baked)
        return;
    const bool records = switches().mode == Mode::Records;
    const int cameraTileX = int(playerT[0]), cameraTileZ = int(playerT[1]);
    const float cameraX = playerW[0], cameraZ = playerW[2];
    const float reach = s.reach;
    for (Cell &cell : s.cells)
        cell.seen = false;
    struct Wanted {
        quint64 key;
        float distance;
        Terrain *terrain;
    };
    std::vector<Wanted> wanted;
    for (int dx = -1; dx <= 1; ++dx)
        for (int dz = -1; dz <= 1; ++dz) {
            const int tileX = cameraTileX + dx, tileZ = cameraTileZ + dz;
            // The camera in this tile's coordinates.
            const float x = cameraX - float(dx) * TileSize, z = cameraZ - float(dz) * TileSize;
            if (x < -HalfTile - reach || x > HalfTile + reach || z < -HalfTile - reach || z > HalfTile + reach)
                continue;
            Terrain *terrain = Game::terrainLib->getTerrainByXY(tileX, tileZ, false);
            if (terrain == nullptr || !terrain->loaded || terrain->coverMaterialMap() == nullptr)
                continue;
            const int iFirst = std::max(0, int(std::floor((x - reach + HalfTile) / CellSize)));
            const int iLast = std::min(CellsPerTile - 1, int(std::floor((x + reach + HalfTile) / CellSize)));
            const int jFirst = std::max(0, int(std::floor((z - reach + HalfTile) / CellSize)));
            const int jLast = std::min(CellsPerTile - 1, int(std::floor((z + reach + HalfTile) / CellSize)));
            for (int i = iFirst; i <= iLast; ++i)
                for (int j = jFirst; j <= jLast; ++j) {
                    // The camera's horizontal distance to the cell's square.
                    const float left = -HalfTile + float(i * CellSize), top = -HalfTile + float(j * CellSize);
                    const float ex = std::max({left - x, 0.0f, x - left - CellSize});
                    const float ez = std::max({top - z, 0.0f, z - top - CellSize});
                    const float distance = std::sqrt(ex * ex + ez * ez);
                    if (distance > reach)
                        continue;
                    const quint64 key = cellKey(tileX, tileZ, i, j);
                    auto found = s.cells.find(key);
                    if (found == s.cells.end()) {
                        Cell cell;
                        cell.tileX = tileX;
                        cell.tileZ = tileZ;
                        cell.i = i;
                        cell.j = j;
                        cell.mapRevision = ~quint64(0);
                        found = s.cells.insert(key, cell);
                    }
                    found->seen = true;
                    const bool stale = found->mapRevision != terrain->coverMapRevision()
                            || found->surfaceRevision != terrain->surfaceRevision()
                            || (found->waitingShapes && shapesKnown);
                    if (stale)
                        wanted.push_back({key, distance, terrain});
                }
        }
    // Far ones freed (their pool slots too).
    for (auto it = s.cells.begin(); it != s.cells.end();) {
        if (!it->seen) {
            if (it->slot >= 0)
                s.freeSlots.push_back(it->slot);
            it = s.cells.erase(it);
        } else {
            ++it;
        }
    }
    // Nearest first, within the frame's budget (all after a jump).
    std::sort(wanted.begin(), wanted.end(), [](const Wanted &a, const Wanted &b) { return a.distance < b.distance; });
    QElapsedTimer making;
    making.start();
    for (const Wanted &w : wanted) {
        if (!Game::ignoreLoadLimits && making.nsecsElapsed() / 1e6 > switches().budgetMs)
            break;
        Cell &cell = s.cells[w.key];
        makeCell(s, cell, *w.terrain, *w.terrain->coverMaterialMap(), shapesKnown);
        if (records)
            uploadCell(s, cell);
        s.report.made++;
        s.report.madeTotal++;
    }
    s.report.makeMs = making.nsecsElapsed() / 1e6;
    s.report.cells = s.cells.size();
    qint64 clumps = 0;
    for (const Cell &cell : s.cells)
        clumps += qint64(cell.clumps.size());
    s.report.clumps = clumps;
    Q_UNUSED(clock);
}

void push(RenderQueue &queue, const float *playerT, const float *playerW, const float *target) {
    State &s = state();
    s.report.submitted = 0;
    if ((switches().mode == Mode::Pattern || switches().mode == Mode::Baked || switches().mode == Mode::Records)
            && s.drawable && !s.layers.isEmpty()) {
        QElapsedTimer clock;
        clock.start();
        if (switches().mode == Mode::Records)
            pushRecords(s, queue, playerT, playerW, target);
        else if (switches().mode == Mode::Baked)
            pushBaked(s, queue, playerT, playerW, target);
        else
            pushPattern(s, queue, playerT, playerW, target);
        s.report.pushMs = clock.nsecsElapsed() / 1e6;
        logStats(s);
        return;
    }
    if (switches().mode != Mode::Queue || !s.drawable || s.cells.isEmpty())
        return;
    QElapsedTimer clock;
    clock.start();
    // Out of the cube, reflections and views: cover is the main view's.
    queue.setCellBaked(true);
    const int cameraTileX = int(playerT[0]), cameraTileZ = int(playerT[1]);
    const float cx = playerW[0], cy = playerW[1], cz = playerW[2];
    float fx = target[0] - cx, fz = target[2] - cz;
    const float flat = std::sqrt(fx * fx + fz * fz);
    if (flat > 1e-4f) {
        fx /= flat;
        fz /= flat;
    }
    // A state per shape: its level set before each clump is pushed.
    auto stateOf = [&](int id, ComplexShape &shape) {
        auto found = s.shapeStates.find(id);
        if (found == s.shapeStates.end())
            found = s.shapeStates.emplace(id, shape.newState()).first;
        return found->second;
    };
    // Shapes not loaded yet asked for (pushing one starts its load).
    for (const LayerUse &use : s.layers)
        for (int id : use.shapeIds) {
            ComplexShape *shape = shapeOf(id);
            if (shape != nullptr && !shape->isLoaded() && !shape->hasLoadFailed())
                shape->pushRenderItem(queue, 0, stateOf(id, *shape));
        }
    qint64 submitted = 0;
    float matrix[16] = {0.0f};
    matrix[15] = 1.0f;
    for (const Cell &cell : s.cells) {
        if (cell.clumps.empty())
            continue;
        const float ox = float(cell.tileX - cameraTileX) * TileSize;
        const float oz = float(cell.tileZ - cameraTileZ) * TileSize;
        const float centreX = ox - HalfTile + (float(cell.i) + 0.5f) * CellSize - cx;
        const float centreZ = oz - HalfTile + (float(cell.j) + 0.5f) * CellSize - cz;
        // Wholly behind the camera.
        if (flat > 1e-4f && centreX * fx + centreZ * fz < -float(CellSize))
            continue;
        queue.pushTransform();
        Mat4::translate(queue.transform(), queue.transform(), ox, 0.0f, oz);
        for (const Clump &clump : cell.clumps) {
            const LayerUse &use = s.layers[clump.layer];
            const float dx = ox + clump.position[0] - cx, dz = oz + clump.position[2] - cz;
            const float distance = std::sqrt(dx * dx + dz * dz);
            if (distance > use.layer.endDistance)
                continue;
            // Thinned, and shrinking before it goes.
            const float size = clumpSize(use.layer, clump.rank, distance);
            if (size <= 0.0f)
                continue;
            const int id = clump.shape < use.shapeIds.size() ? use.shapeIds[clump.shape] : -1;
            ComplexShape *shape = shapeOf(id);
            if (shape == nullptr || !shape->isLoaded())
                continue;
            for (int c = 0; c < 3; ++c)
                for (int r = 0; r < 3; ++r)
                    matrix[c * 4 + r] = clump.basis[c * 3 + r] * size;
            matrix[12] = clump.position[0];
            matrix[13] = clump.position[1];
            matrix[14] = clump.position[2];
            const unsigned int stateId = stateOf(id, *shape);
            const float dy = clump.position[1] - cy;
            const ShapeLod::Place place{distance, dy, {-dx, -dy, -dz}, matrix};
            if (!ShapeLod::apply(*shape, stateId, place))
                continue;
            queue.setShadowCasting(use.layer.castShadows);
            queue.pushTransform();
            Mat4::multiply(queue.transform(), queue.transform(), matrix);
            shape->pushRenderItem(queue, 0, stateId);
            queue.popTransform();
            submitted++;
        }
        queue.popTransform();
    }
    queue.setShadowCasting(true);
    queue.setCellBaked(false);
    s.report.submitted = submitted;
    s.report.pushMs = clock.nsecsElapsed() / 1e6;
    logStats(s);
}

void clear() {
    State &s = state();
    s.cells.clear();
    if (s.pool != 0)
        RhiTextures::release(s.pool);
    s.pool = 0;
    s.freeSlots.clear();
    for (TileCover &tile : s.tiles) {
        RhiTextures::release(tile.heights);
        RhiTextures::release(tile.clearance);
    }
    s.tiles.clear();
    if (s.pattern != 0)
        RhiTextures::release(s.pattern);
    s.pattern = 0;
    s.patternRevision = ~quint64(0);
    s.lists.clear();
    s.shapeLevels.clear();
    s.draws.clear();
    for (BakedMesh &mesh : s.baked)
        for (MeshHandle &handle : mesh.levels)
            Meshes::release(handle);
    s.baked.clear();
    s.bakedTiles.clear();
    s.levelVertices.clear();
    s.bakedBytes = 0;
    s.layers.clear();
    s.layersOfMaterial.clear();
    s.shapeStates.clear();
    s.libraryRevision = ~quint64(0);
    s.libraryPath.clear();
    s.report = Report();
}

Report report() {
    return state().report;
}

} // namespace GroundCover
