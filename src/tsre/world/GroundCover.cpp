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
#include <cmath>
#include <unordered_map>

#include <tsre/Game.h>
#include <tsre/math3d/GLMatrix.h>
#include <tsre/math3d/Vector4f.h>
#include <tsre/renderer/RenderQueue.h>
#include <tsre/renderer/rhi/RhiContext.h>
#include <tsre/shape/ComplexShape.h>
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
};

struct State {
    QHash<quint64, Cell> cells;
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
    s.cells.clear();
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
            s.layersOfMaterial[material.uid].push_back(s.layers.size());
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
    qInfo().noquote() << QString("[ground cover] mode a: %1 cells, %2 clumps, %3 submitted, made %4 (%5 ms), push %6 ms, %7 made in all")
                         .arg(r.cells).arg(r.clumps).arg(r.submitted).arg(r.made)
                         .arg(r.makeMs, 0, 'f', 2).arg(r.pushMs, 0, 'f', 2).arg(r.madeTotal);
}

} // namespace

Mode mode() {
    return switches().mode;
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
    // Far ones freed.
    for (auto it = s.cells.begin(); it != s.cells.end();) {
        if (!it->seen)
            it = s.cells.erase(it);
        else
            ++it;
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
    if (switches().mode != Mode::Queue || !s.drawable || s.cells.isEmpty())
        return;
    QElapsedTimer clock;
    clock.start();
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
            if (distance > use.layer.fullDistance) {
                const float keep = 1.0f - (distance - use.layer.fullDistance)
                        / std::max(1e-3f, use.layer.endDistance - use.layer.fullDistance);
                if (clump.rank >= keep)
                    continue;
            }
            const int id = clump.shape < use.shapeIds.size() ? use.shapeIds[clump.shape] : -1;
            ComplexShape *shape = shapeOf(id);
            if (shape == nullptr || !shape->isLoaded())
                continue;
            for (int c = 0; c < 3; ++c)
                for (int r = 0; r < 3; ++r)
                    matrix[c * 4 + r] = clump.basis[c * 3 + r];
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
    s.report.submitted = submitted;
    s.report.pushMs = clock.nsecsElapsed() / 1e6;
    logStats(s);
}

void clear() {
    State &s = state();
    s.cells.clear();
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
