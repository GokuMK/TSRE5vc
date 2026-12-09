/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/tests/GroundCoverTestSuite.h>

#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QScopedValueRollback>
#include <QSet>
#include <QStringConverter>
#include <QTemporaryDir>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <set>

#include <tsre/Game.h>
#include <tsre/renderer/RenderItem.h>
#include <tsre/shape/GltfShape.h>
#include <tsre/shape/ShapeLib.h>
#include <tsre/tdb/TDB.h>
#include <tsre/tdb/TRnode.h>
#include <tsre/trains/EngLib.h>
#include <tsre/world/GroundCover.h>
#include <tsre/world/Route.h>
#include <tsre/world/Terrain.h>
#include <tsre/world/TerrainLib.h>
#include <tsre/world/TerrainMaterialLibrary.h>
#include <tsre/world/TerrainMaterialMap.h>

namespace {

const char *Log = "[tests:ground-cover]";
int failures = 0;
int checks = 0;

void check(bool ok, const QString &what) {
    checks++;
    if (ok)
        return;
    failures++;
    qWarning().noquote() << Log << "FAIL" << what;
}

bool writeUtf16(const QString &path, const QString &text) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf16LE);
    out.setGenerateByteOrderMark(true);
    out << text;
    out.flush();
    return out.status() == QTextStream::Ok;
}

const char *LibraryText =
        "SIMISA@@@@@@@@@@JINX0t1t______\n\n"
        "TSRE_Terrain_Materials (\n"
        "    Version ( 1 )\n"
        "    NextUiD ( 3 )\n"
        "    Material (\n"
        "        UiD ( 1 )\n"
        "        Name ( \"Meadow\" )\n"
        "        Texture ( \"grass.png\" )\n"
        "        GroundCover (\n"
        "            Shapes ( \"ground-grass-short-a.gltf\" 3 \"ground-grass-tall-a.gltf\" )\n"
        "            Density ( 4 )\n"
        "            Patches ( 6 0.4 )\n"
        "            Distance ( 30 80 )\n"
        "            Clearance ( 2.5 )\n"
        "            FutureField ( 1 2 3 )\n"
        "        )\n"
        "        GroundCover (\n"
        "            Shapes ( \"notashape.ace\" 1 )\n"
        "            Density ( 4 )\n"
        "        )\n"
        "    )\n"
        "    Material (\n"
        "        UiD ( 2 )\n"
        "        Name ( \"Scree\" )\n"
        "        Texture ( \"rock.png\" )\n"
        "        GroundCover (\n"
        "            Shapes ( \"stone-a.gltf\" 1 )\n"
        "            Density ( 3 )\n"
        "            Align ( 1 ) Tilt ( 15 ) Sink ( 0.25 )\n"
        "            Shadows ( Cast )\n"
        "            Seed ( 7 )\n"
        "        )\n"
        "    )\n"
        ")\n";

void libraryChecks() {
    QTemporaryDir route;
    check(route.isValid(), "temporary route");
    check(writeUtf16(route.filePath(TerrainMaterialLibrary::FileName), LibraryText), "library written");
    QScopedValueRollback<bool> write(Game::writeEnabled, true);
    TerrainMaterialLibrary library(route.path());
    check(library.error().isEmpty(), "a library with cover blocks loads: " + library.error());
    const auto *meadow = library.find(1), *scree = library.find(2);
    check(meadow != nullptr && scree != nullptr, "both materials read");
    if (meadow == nullptr || scree == nullptr)
        return;
    check(meadow->cover.size() == 1, "the unusable layer left out, the usable kept");
    check(library.warnings().size() == 2, QString("two warnings (an unknown field, a layer left out): %1")
          .arg(library.warnings().join(" | ")));
    if (!meadow->cover.isEmpty()) {
        const GroundCoverLayer &layer = meadow->cover[0];
        check(layer.shapes.size() == 2 && layer.shapes[0].weight == 3.0f && layer.shapes[1].weight == 1.0f,
              "shapes and weights, the weight optional");
        check(layer.density == 4.0f && layer.patchSize == 6.0f && std::abs(layer.patchAmount - 0.4f) < 1e-6f
              && layer.fullDistance == 30.0f && layer.endDistance == 80.0f && layer.clearance == 2.5f,
              "the layer's numbers");
    }
    check(scree->cover.size() == 1 && scree->cover[0].align == 1.0f && scree->cover[0].tilt == 15.0f
          && scree->cover[0].sink == 0.25f && scree->cover[0].castShadows && scree->cover[0].seed == 7,
          "align, tilt, sink, shadows, seed");
    QString error;
    check(library.save(error), "saved: " + error);
    TerrainMaterialLibrary again(route.path());
    const auto *meadow2 = again.find(1), *scree2 = again.find(2);
    check(again.error().isEmpty() && again.warnings().isEmpty(), "the saved file reads again without warnings");
    check(meadow2 != nullptr && scree2 != nullptr && meadow2->cover.size() == 1 && scree2->cover.size() == 1,
          "the layers saved");
    if (meadow2 != nullptr && scree2 != nullptr && meadow2->cover.size() == 1 && scree2->cover.size() == 1) {
        const GroundCoverLayer &a = meadow->cover[0], &b = meadow2->cover[0];
        check(a.shapes.size() == b.shapes.size() && a.shapes[0].file == b.shapes[0].file
              && a.density == b.density && a.patchAmount == b.patchAmount && a.endDistance == b.endDistance
              && a.clearance == b.clearance, "the meadow's layer the same after saving");
        check(scree2->cover[0].castShadows && scree2->cover[0].seed == 7 && scree2->cover[0].sink == 0.25f,
              "the scree's layer the same after saving");
    }
    // A broken block inside a material never refuses the file.
    QString broken = LibraryText;
    broken.replace("Density ( 3 )", "Density ( many )");
    check(writeUtf16(route.filePath(TerrainMaterialLibrary::FileName), broken), "broken library written");
    TerrainMaterialLibrary third(route.path());
    check(third.error().isEmpty() && third.find(2) != nullptr && third.find(2)->cover.isEmpty(),
          "a bad number leaves the layer out, the material and the file stay");
}

// A map half one material (local 1, UiD 10), half another (local 2, UiD 20),
// the border between texels 1023 and 1024.
TerrainMaterialMap halfMap() {
    TerrainMaterialMap map;
    map.initialize(1, 2048);
    for (int z = 0; z < 2048; ++z)
        for (int x = 1024; x < 2048; ++x)
            map.ids[z * 2048 + x] = char(2);
    return map;
}

GroundCover::Ground groundOf(const TerrainMaterialMap &map) {
    GroundCover::Ground ground;
    ground.tileX = -6113;
    ground.tileZ = -15060;
    ground.map = &map;
    ground.uids[1] = 10;
    ground.uids[2] = 20;
    return ground;
}

GroundCover::PlacedLayer placed(const GroundCoverLayer &layer, quint32 material = 10) {
    GroundCover::PlacedLayer p;
    p.material = material;
    p.index = 0;
    p.layer = &layer;
    p.shapeHeights = QVector<float>(layer.shapes.size(), 0.0f);
    return p;
}

std::vector<GroundCover::Clump> placeCell(const GroundCover::Ground &ground, int i, int j,
                                          const GroundCoverLayer &layer) {
    std::vector<GroundCover::Clump> out;
    GroundCover::place(ground, i, j, {placed(layer)}, out);
    return out;
}

bool samePlace(const GroundCover::Clump &a, const GroundCover::Clump &b) {
    return a.position[0] == b.position[0] && a.position[1] == b.position[1] && a.position[2] == b.position[2]
            && a.shape == b.shape && a.rank == b.rank;
}

// The line x = 16 m into cell 3's square: distances to it.
float clearLine = 0.0f;
void lineClearance(const GroundCover::Ground &, const float *, float, QVector<float> &xz, QVector<float> &squared) {
    squared.resize(xz.size() / 2);
    for (int k = 0; k < squared.size(); ++k) {
        const float d = xz[k * 2] - clearLine;
        squared[k] = d * d;
    }
}

void placementChecks() {
    const TerrainMaterialMap map = halfMap();
    const GroundCover::Ground ground = groundOf(map);
    GroundCoverLayer layer;
    layer.shapes = {{"a.gltf", 3.0f}, {"b.gltf", 1.0f}};
    layer.density = 4.0f;
    layer.scaleMin = 0.8f;
    layer.scaleMax = 1.2f;

    // Material weights as the shader blends them.
    check(GroundCover::materialWeight(ground, 10, -500.0f, 0.0f) == 1.0f
          && GroundCover::materialWeight(ground, 20, -500.0f, 0.0f) == 0.0f, "weight inside one material");
    // Texel centres: 1023.5 (local 1) and 1024.5 (local 2), at x -0.5 and 0.5.
    check(std::abs(GroundCover::materialWeight(ground, 10, 0.0f, 0.0f) - 0.5f) < 1e-4f
          && std::abs(GroundCover::materialWeight(ground, 20, 0.0f, 0.0f) - 0.5f) < 1e-4f,
          "half and half between the border's texel centres");

    const auto first = placeCell(ground, 3, 5, layer);
    const auto again = placeCell(ground, 3, 5, layer);
    check(first.size() == again.size() && std::equal(first.begin(), first.end(), again.begin(), samePlace),
          "the same ground gives the same clumps");
    check(first.size() == 4096, QString("density 4 on a 32 m cell: 4096 clumps, %1").arg(first.size()));
    const float x0 = -1024.0f + 3 * 32.0f, z0 = -1024.0f + 5 * 32.0f;
    bool inside = true, scaled = true, upright = true;
    int shapeA = 0;
    for (const auto &c : first) {
        inside = inside && c.position[0] >= x0 && c.position[0] < x0 + 32.0f && c.position[2] >= z0
                && c.position[2] < z0 + 32.0f;
        const float s = std::sqrt(c.basis[3] * c.basis[3] + c.basis[4] * c.basis[4] + c.basis[5] * c.basis[5]);
        scaled = scaled && s >= 0.8f - 1e-4f && s <= 1.2f + 1e-4f;
        upright = upright && std::abs(c.basis[3]) < 1e-5f && std::abs(c.basis[5]) < 1e-5f;
        shapeA += c.shape == 0 ? 1 : 0;
    }
    check(inside, "every clump in its own cell");
    check(scaled && upright, "scale in its range, upright without align or tilt");
    check(std::abs(float(shapeA) / float(first.size()) - 0.75f) < 0.03f,
          QString("shapes by their weights: %1 of the first").arg(float(shapeA) / float(first.size())));
    check(placeCell(ground, 40, 5, layer).empty(), "nothing on another material");
    const auto border = placeCell(ground, 31, 5, layer), beyond = placeCell(ground, 32, 5, layer);
    check(border.size() > 4000 && border.size() < 4096, QString("the border's cell %1").arg(border.size()));
    check(beyond.size() > 0 && beyond.size() < 100, QString("the blend's half texel past the border %1").arg(beyond.size()));
    // Another tile: other clumps.
    GroundCover::Ground other = ground;
    other.tileX += 1;
    const auto otherTile = placeCell(other, 3, 5, layer);
    check(otherTile.size() == first.size() && !samePlace(otherTile[0], first[0]), "another tile, other places");

    // A repaint changes only the clumps where it painted (and its blend).
    TerrainMaterialMap painted = map;
    // Texels 104..111, 168..175: x -920..-912, z -856..-848 (cell 3, 5).
    for (int z = 168; z < 176; ++z)
        for (int x = 104; x < 112; ++x)
            painted.ids[z * 2048 + x] = char(2);
    GroundCover::Ground repainted = groundOf(painted);
    const auto after = placeCell(repainted, 3, 5, layer);
    std::set<std::tuple<float, float, float>> before;
    for (const auto &c : first)
        before.insert({c.position[0], c.position[1], c.position[2]});
    bool subset = true;
    for (const auto &c : after)
        subset = subset && before.count({c.position[0], c.position[1], c.position[2]}) == 1;
    check(subset, "the clumps left after a repaint stand where they stood");
    std::set<std::tuple<float, float, float>> left;
    for (const auto &c : after)
        left.insert({c.position[0], c.position[1], c.position[2]});
    bool onlyThere = true;
    for (const auto &c : first)
        if (left.count({c.position[0], c.position[1], c.position[2]}) == 0)
            onlyThere = onlyThere && c.position[0] > -920.5f && c.position[0] < -911.5f
                    && c.position[2] > -856.5f && c.position[2] < -847.5f;
    check(onlyThere, "the clumps gone are the repainted square's");
    check(after.size() < first.size() && first.size() - after.size() > 200,
          QString("the 8 m square's clumps gone: %1").arg(first.size() - after.size()));

    // Patches: the same mean density, varying.
    GroundCoverLayer patchy = layer;
    patchy.patchSize = 6.0f;
    patchy.patchAmount = 0.5f;
    qint64 total = 0;
    int lowBlocks = 0, highBlocks = 0;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) {
            const auto cell = placeCell(ground, i, j, patchy);
            total += qint64(cell.size());
            // 8 m blocks of the cell.
            int blocks[16] = {};
            for (const auto &c : cell) {
                const int bx = std::clamp(int((c.position[0] + 1024.0f - i * 32.0f) / 8.0f), 0, 3);
                const int bz = std::clamp(int((c.position[2] + 1024.0f - j * 32.0f) / 8.0f), 0, 3);
                blocks[bz * 4 + bx]++;
            }
            for (int b : blocks) {
                lowBlocks += b < 256 * 0.8 ? 1 : 0;
                highBlocks += b > 256 * 1.2 ? 1 : 0;
            }
        }
    const double mean = double(total) / (16.0 * 32.0 * 32.0);
    check(std::abs(mean - 4.0) < 0.4, QString("patches keep the mean density: %1").arg(mean));
    check(lowBlocks > 10 && highBlocks > 10, QString("patches vary it: %1 thin and %2 dense 8 m blocks")
          .arg(lowBlocks).arg(highBlocks));

    // Clearance: none within 2 m of a line.
    GroundCoverLayer cleared = layer;
    cleared.clearance = 2.0f;
    GroundCover::Ground lined = ground;
    clearLine = x0 + 16.0f;
    lined.clearance = lineClearance;
    const auto clear = placeCell(lined, 3, 5, cleared);
    bool away = true;
    for (const auto &c : clear)
        away = away && std::abs(c.position[0] - clearLine) >= 2.0f;
    check(away && clear.size() < first.size() && clear.size() > first.size() * 3 / 4,
          QString("clear of the line: %1 of %2").arg(clear.size()).arg(first.size()));

    // Align and tilt: up along the ground's normal; a lean within its angle.
    GroundCoverLayer tilted = layer;
    tilted.tilt = 15.0f;
    const auto leaning = placeCell(ground, 3, 5, tilted);
    bool within = true;
    float most = 0.0f;
    for (const auto &c : leaning) {
        const float s = std::sqrt(c.basis[3] * c.basis[3] + c.basis[4] * c.basis[4] + c.basis[5] * c.basis[5]);
        const float angle = std::acos(std::clamp(c.basis[4] / s, -1.0f, 1.0f)) * 180.0f / 3.14159265f;
        within = within && angle <= 15.01f;
        most = std::max(most, angle);
    }
    check(within && most > 10.0f, QString("leans up to the tilt: most %1 degrees").arg(most));

    // Timing (informative): a full cell.
    QElapsedTimer timer;
    timer.start();
    for (int k = 0; k < 20; ++k)
        placeCell(ground, 3, 5, layer);
    qInfo().noquote() << Log << QString("a 32 m cell of density 4, flat test ground: %1 ms")
                         .arg(timer.nsecsElapsed() / 1e6 / 20.0, 0, 'f', 3);
}

// GltfShape::readLevelVertices on tree-gen's short grass (variant C's
// bakes), when TSRE_COVER_TEST_SHAPES names a directory holding it (its
// internal layout: every level in one file): three levels of 288, 144 and
// 72 triangles in the PBR layout, the pivot on the ground.
// Thinning with distance: all kept to the full distance, none from the end,
// falling between; a clump whole well before its cutoff, shrinking to
// nothing at it, never growing as the camera goes away.
void thinningChecks() {
    GroundCoverLayer layer;
    layer.fullDistance = 12.0f;
    layer.endDistance = 70.0f;
    check(GroundCover::keepShare(layer, 5.0f) == 1.0f && GroundCover::keepShare(layer, 12.0f) == 1.0f,
          "thinning: all kept to the full distance");
    check(GroundCover::keepShare(layer, 70.0f) == 0.0f && GroundCover::keepShare(layer, 100.0f) == 0.0f,
          "thinning: none from the end distance");
    bool falling = true, sizesFall = true, sizeAtCut = true;
    float last = 1.0f;
    for (float d = 12.0f; d < 70.0f; d += 0.5f) {
        const float keep = GroundCover::keepShare(layer, d);
        falling = falling && keep <= last && keep >= 0.0f;
        last = keep;
    }
    for (float rank : {0.02f, 0.1f, 0.3f, 0.7f, 0.95f}) {
        float size = 1.0f;
        for (float d = 1.0f; d < 72.0f; d += 0.25f) {
            const float now = GroundCover::clumpSize(layer, rank, d);
            sizesFall = sizesFall && now <= size + 1e-6f;
            if (GroundCover::keepShare(layer, d) <= rank)
                sizeAtCut = sizeAtCut && now == 0.0f;
            size = now;
        }
    }
    check(falling, "thinning: the kept share falls with distance");
    check(sizesFall, "thinning: a clump only shrinks going away");
    check(sizeAtCut, "thinning: a clump is gone where its rank is cut");
    check(GroundCover::clumpSize(layer, 0.5f, 6.0f) == 1.0f && GroundCover::clumpSize(layer, 0.99f, 9.0f) == 1.0f,
          "thinning: whole near the camera");
    // At 24 m a quarter is kept times the straight fall.
    const float at24 = GroundCover::keepShare(layer, 24.0f);
    check(std::abs(at24 - 0.25f * (1.0f - 12.0f / 58.0f)) < 1e-5f, QString("thinning: 24 m keeps %1").arg(at24));
}

void levelVertexChecks() {
    const QString dir = qEnvironmentVariable("TSRE_COVER_TEST_SHAPES");
    if (dir.isEmpty()) {
        qInfo().noquote() << Log << "TSRE_COVER_TEST_SHAPES unset: the glTF level reader not checked";
        return;
    }
    std::vector<std::vector<float>> levels;
    const bool read = GltfShape::readLevelVertices(dir + "/ground-grass-short-a.gltf", dir + "/../TEXTURES", levels);
    check(read && levels.size() == 3, QString("three levels read: %1").arg(levels.size()));
    if (!read || levels.size() != 3)
        return;
    const int triangles[3] = {288, 144, 72};
    for (int level = 0; level < 3; ++level) {
        const size_t floats = levels[size_t(level)].size();
        check(floats == size_t(triangles[level]) * 3 * RenderItem::PBR,
              QString("level %1: %2 triangles").arg(level).arg(double(floats) / (3 * RenderItem::PBR)));
        float low = 1e9f;
        for (size_t at = 1; at < floats; at += RenderItem::PBR)
            low = std::min(low, levels[size_t(level)][at]);
        check(low > -0.01f && low < 0.05f, QString("level %1 stands on the ground: lowest %2 m").arg(level).arg(low));
    }
}

} // namespace

int TsreTests::runGroundCoverSuite(const TestRunOptions &opts) {
    Q_UNUSED(opts);
    failures = 0;
    checks = 0;
    libraryChecks();
    placementChecks();
    thinningChecks();
    levelVertexChecks();
    qInfo().noquote() << Log << checks << "checks," << failures << "failures";
    return failures == 0 ? 0 : 1;
}

// The fixture tool.
namespace {

const char *FixtureLog = "[ground-cover-fixture]";

// The route's tiles the track crosses (Route's keys: z as TSRE has it).
QSet<QPair<int, int>> trackTiles() {
    QSet<QPair<int, int>> tiles;
    if (Game::trackDB == nullptr)
        return tiles;
    for (const auto &entry : Game::trackDB->trackNodes) {
        const TRnode *node = entry.second;
        if (node == nullptr || node->trVectorSection == nullptr)
            continue;
        for (int k = 0; k < node->iTrv; ++k)
            tiles.insert({node->trVectorSection[k].tileX, -node->trVectorSection[k].tileZ});
    }
    return tiles;
}

float slopeAt(int tileX, int tileZ, float x, float z, float spacing) {
    TerrainLib *lib = Game::terrainLib;
    const float e = lib->getHeight(tileX, tileZ, x + spacing, z), w = lib->getHeight(tileX, tileZ, x - spacing, z);
    const float s = lib->getHeight(tileX, tileZ, x, z + spacing), n = lib->getHeight(tileX, tileZ, x, z - spacing);
    const float gx = (e - w) / (2.0f * spacing), gz = (s - n) / (2.0f * spacing);
    return std::atan(std::sqrt(gx * gx + gz * gz)) * 180.0f / 3.14159265f;
}

void survey() {
    struct Row {
        int x, z;
        float range, steep;
    };
    QVector<Row> rows;
    for (const auto &tile : trackTiles()) {
        Terrain *terrain = Game::terrainLib->getTerrainByXY(tile.first, tile.second, true);
        if (terrain == nullptr || !terrain->loaded)
            continue;
        float low = 1e9f, high = -1e9f;
        int steep = 0, samples = 0;
        for (float x = -1016.0f; x < 1024.0f; x += 16.0f)
            for (float z = -1016.0f; z < 1024.0f; z += 16.0f) {
                const float h = Game::terrainLib->getHeight(tile.first, tile.second, x, z);
                low = std::min(low, h);
                high = std::max(high, h);
                steep += slopeAt(tile.first, tile.second, x, z, 4.0f) > 20.0f ? 1 : 0;
                samples++;
            }
        rows.push_back({tile.first, tile.second, high - low, 100.0f * float(steep) / float(std::max(1, samples))});
    }
    std::sort(rows.begin(), rows.end(), [](const Row &a, const Row &b) { return a.steep > b.steep; });
    qInfo().noquote() << FixtureLog << rows.size() << "tiles with track; the steepest:";
    for (int k = 0; k < std::min<int>(25, rows.size()); ++k)
        qInfo().noquote() << FixtureLog << QString("tile %1 %2: relief %3 m, %4 % steeper than 20 degrees")
                             .arg(rows[k].x).arg(rows[k].z).arg(rows[k].range, 0, 'f', 0).arg(rows[k].steep, 0, 'f', 1);
}

// A material by name, added from a TERRTEX image if missing.
quint32 material(const QString &name, const QString &texture) {
    auto library = TerrainMaterialLibrary::current();
    for (const auto &m : library->materials())
        if (m.displayName == name)
            return m.uid;
    QString error;
    const quint32 uid = library->addImage(library->textureDirectory() + "/" + texture, error);
    if (uid == 0) {
        qWarning().noquote() << FixtureLog << "cannot add" << texture << error;
        return 0;
    }
    if (!library->rename(uid, name, error))
        qWarning().noquote() << FixtureLog << "cannot rename" << texture << error;
    return uid;
}

QStringList shapesPresent(const QStringList &names) {
    QStringList out;
    const QString dir = Game::root + "/ROUTES/" + Game::route + "/SHAPES/";
    for (const QString &name : names)
        if (QFileInfo::exists(dir + name))
            out << name;
    return out;
}

// The scene's cover layers (the research's starting values).
void coverLayers(quint32 meadow, quint32 scree) {
    auto library = TerrainMaterialLibrary::current();
    QString error;
    QVector<GroundCoverLayer> meadowCover;
    GroundCoverLayer grass;
    for (const QString &v : {"a", "b", "c"}) {
        for (const QString &name : shapesPresent({"ground-grass-short-" + v + ".gltf"}))
            grass.shapes.push_back({name, 3.0f});
        for (const QString &name : shapesPresent({"ground-grass-tall-" + v + ".gltf"}))
            grass.shapes.push_back({name, 1.0f});
    }
    // Dense near the camera, thinned fast (keepShare), the ground's colour
    // taking over with distance.
    grass.density = 8.0f;
    grass.patchSize = 6.0f;
    grass.patchAmount = 0.4f;
    grass.scaleMin = 0.85f;
    grass.scaleMax = 1.15f;
    grass.slopeMax = 40.0f;
    grass.fullDistance = 12.0f;
    grass.endDistance = 70.0f;
    grass.groundTint = 0.9f;
    grass.clearance = 2.5f;
    if (!grass.shapes.isEmpty())
        meadowCover.push_back(grass);
    GroundCoverLayer flowers;
    for (const QString &v : {"a", "b", "c"})
        for (const QString &name : shapesPresent({"ground-daisy-" + v + ".gltf", "ground-buttercup-" + v + ".gltf"}))
            flowers.shapes.push_back({name, 1.0f});
    flowers.density = 0.6f;
    flowers.patchSize = 8.0f;
    flowers.patchAmount = 0.9f;
    flowers.scaleMin = 0.85f;
    flowers.scaleMax = 1.15f;
    flowers.slopeMax = 35.0f;
    flowers.fullDistance = 10.0f;
    flowers.endDistance = 50.0f;
    flowers.groundTint = 0.9f;
    flowers.clearance = 2.5f;
    flowers.seed = 1;
    if (!flowers.shapes.isEmpty())
        meadowCover.push_back(flowers);
    if (!library->setCover(meadow, meadowCover, error))
        qWarning().noquote() << FixtureLog << "meadow's cover:" << error;
    QVector<GroundCoverLayer> screeCover;
    GroundCoverLayer stones;
    for (const QString &v : {"a", "b", "c", "d", "e", "f", "g", "h"})
        for (const QString &name : shapesPresent({"ground-stone-" + v + ".gltf"}))
            stones.shapes.push_back({name, 1.0f});
    stones.density = 3.0f;
    stones.patchSize = 12.0f;
    stones.patchAmount = 0.7f;
    stones.scaleMin = 0.75f;
    stones.scaleMax = 1.25f;
    stones.align = 1.0f;
    stones.tilt = 15.0f;
    stones.sink = 0.25f;
    stones.slopeMax = 50.0f;
    stones.fullDistance = 25.0f;
    stones.endDistance = 120.0f;
    stones.groundTint = 0.5f;
    stones.clearance = 2.5f;
    stones.castShadows = true;
    if (!stones.shapes.isEmpty())
        screeCover.push_back(stones);
    if (!library->setCover(scree, screeCover, error))
        qWarning().noquote() << FixtureLog << "scree's cover:" << error;
    qInfo().noquote() << FixtureLog << "cover layers: meadow" << meadowCover.size() << "scree" << screeCover.size();
}

float fixtureNoise(double x, double z, float size, quint64 seed) {
    auto hash = [&](qint64 cx, qint64 cz) {
        quint64 v = seed ^ (quint64(cx) * 0x9e3779b97f4a7c15ull) ^ (quint64(cz) * 0xc2b2ae3d27d4eb4full);
        v ^= v >> 31;
        v *= 0xbf58476d1ce4e5b9ull;
        v ^= v >> 29;
        return float(v >> 40) / float(1 << 24);
    };
    const double gx = x / size, gz = z / size;
    const double fx = std::floor(gx), fz = std::floor(gz);
    float tx = float(gx - fx), tz = float(gz - fz);
    tx = tx * tx * (3 - 2 * tx);
    tz = tz * tz * (3 - 2 * tz);
    const qint64 ix = qint64(fx), iz = qint64(fz);
    const float a = hash(ix, iz), b = hash(ix + 1, iz), c = hash(ix, iz + 1), d = hash(ix + 1, iz + 1);
    return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * tz;
}

bool paintTile(int tileX, int tileZ, quint32 meadow, quint32 scree) {
    Terrain *terrain = Game::terrainLib->getTerrainByXY(tileX, tileZ, true);
    if (terrain == nullptr || !terrain->loaded) {
        qWarning().noquote() << FixtureLog << "tile" << tileX << tileZ << "did not load";
        return false;
    }
    QString error;
    if (!terrain->usesProceduralMaterial() && !terrain->setProceduralMaterial(true, error, meadow)) {
        qWarning().noquote() << FixtureLog << "tile" << tileX << tileZ << "not made procedural:" << error;
        return false;
    }
    const TerrainMaterialMap *map = terrain->coverMaterialMap();
    if (map == nullptr) {
        qWarning().noquote() << FixtureLog << "tile" << tileX << tileZ << "has no map of route materials";
        return false;
    }
    // Scree on steep ground (the border wavering by noise) and on rocky
    // patches of the moor; Meadow elsewhere. Decided every 1 m.
    const int side = map->side();
    const int step = std::max(1, side / 2048);
    QByteArray ids(side * side, char(1));
    int screeTexels = 0;
    for (int j = 0; j < side; j += step)
        for (int i = 0; i < side; i += step) {
            const float x = (float(i) + 0.5f * step) * 2048.0f / side - 1024.0f;
            const float z = (float(j) + 0.5f * step) * 2048.0f / side - 1024.0f;
            const double wx = double(tileX) * 2048.0 + x, wz = double(tileZ) * 2048.0 + z;
            const float slope = slopeAt(tileX, tileZ, x, z, 1.5f);
            const float waver = 10.0f * (fixtureNoise(wx, wz, 14.0f, 11) - 0.5f) + 4.0f * (fixtureNoise(wx, wz, 3.0f, 12) - 0.5f);
            const bool rocky = fixtureNoise(wx, wz, 45.0f, 13) + 0.15f * fixtureNoise(wx, wz, 6.0f, 14) > 0.85f
                    && slope > 6.0f;
            if (slope + waver > 24.0f || rocky) {
                for (int b = 0; b < step; ++b)
                    for (int a = 0; a < step; ++a)
                        ids[(j + b) * side + i + a] = char(2);
                screeTexels += step * step;
            }
        }
    if (!terrain->replaceProceduralIds(ids, {{1, meadow}, {2, scree}}, error)) {
        qWarning().noquote() << FixtureLog << "tile" << tileX << tileZ << "not painted:" << error;
        return false;
    }
    if (!terrain->save()) {
        qWarning().noquote() << FixtureLog << "tile" << tileX << tileZ << "not saved";
        return false;
    }
    qInfo().noquote() << FixtureLog << QString("tile %1 %2 painted and saved: %3 % scree")
                         .arg(tileX).arg(tileZ).arg(100.0 * screeTexels / (double(side) * side), 0, 'f', 1);
    // Where the scree is: the 64 m blocks with most of it, for views.
    struct Block { float share, x, z; };
    std::vector<Block> blocks;
    const int texelsPerBlock = side / 32;
    for (int bj = 0; bj < 32; ++bj)
        for (int bi = 0; bi < 32; ++bi) {
            int count = 0;
            for (int j = bj * texelsPerBlock; j < (bj + 1) * texelsPerBlock; ++j)
                for (int i = bi * texelsPerBlock; i < (bi + 1) * texelsPerBlock; ++i)
                    count += ids[j * side + i] == char(2) ? 1 : 0;
            blocks.push_back({float(count) / float(texelsPerBlock * texelsPerBlock),
                              -1024.0f + 64.0f * bi + 32.0f, -1024.0f + 64.0f * bj + 32.0f});
        }
    std::sort(blocks.begin(), blocks.end(), [](const Block &a, const Block &b) { return a.share > b.share; });
    for (int k = 0; k < 6; ++k)
        qInfo().noquote() << FixtureLog << QString("  scree block %1 %2 (render x, z), height %3 m: %4 %")
                             .arg(blocks[k].x).arg(blocks[k].z)
                             .arg(Game::terrainLib->getHeight(tileX, tileZ, blocks[k].x, blocks[k].z), 0, 'f', 1)
                             .arg(100.0f * blocks[k].share, 0, 'f', 0);
    return true;
}

// The route's procedural tiles near its start: each material's share and
// the middle of where it lies (render x, z), the tile's heights.
void proceduralTiles(Route *route) {
    Q_UNUSED(route);
    const QString trk = Game::root + "/ROUTES/" + Game::route;
    int startX = 0, startZ = 0;
    // Around every tile with a terrain file loaded on demand: scan a window
    // round the route's start (its .trk).
    QFile file(trk + "/" + Game::route.toLower() + ".trk");
    if (file.open(QIODevice::ReadOnly)) {
        QStringDecoder decode(QStringDecoder::Utf16);
        const QString text = decode(file.readAll());
        const int at = text.indexOf("RouteStart");
        if (at >= 0) {
            const QStringList words = text.mid(at, 80).split(QRegularExpression("[\\s()]+"), Qt::SkipEmptyParts);
            if (words.size() >= 3) {
                startX = words[1].toInt();
                startZ = -words[2].toInt();
            }
        }
    }
    qInfo().noquote() << FixtureLog << "route start tile" << startX << startZ;
    for (int x = startX - 4; x <= startX + 4; ++x)
        for (int z = startZ - 4; z <= startZ + 4; ++z) {
            Terrain *terrain = Game::terrainLib->getTerrainByXY(x, z, true);
            if (terrain == nullptr || !terrain->loaded)
                continue;
            const TerrainMaterialMap *map = terrain->coverMaterialMap();
            if (map == nullptr)
                continue;
            const int side = map->side();
            QMap<quint32, qint64> count;
            QMap<quint32, double> sumX, sumZ;
            for (int j = 0; j < side; j += 4)
                for (int i = 0; i < side; i += 4) {
                    const quint32 uid = terrain->coverMaterialUid(map->at(i, j));
                    count[uid]++;
                    sumX[uid] += (i + 0.5) * 2048.0 / side - 1024.0;
                    sumZ[uid] += (j + 0.5) * 2048.0 / side - 1024.0;
                }
            float low = 1e9f, high = -1e9f;
            for (float px = -1000.0f; px <= 1000.0f; px += 50.0f)
                for (float pz = -1000.0f; pz <= 1000.0f; pz += 50.0f) {
                    const float h = Game::terrainLib->getHeight(x, z, px, pz);
                    low = std::min(low, h);
                    high = std::max(high, h);
                }
            qInfo().noquote() << FixtureLog << QString("procedural tile %1 %2, heights %3 to %4 m").arg(x).arg(z)
                                 .arg(low, 0, 'f', 1).arg(high, 0, 'f', 1);
            const auto library = TerrainMaterialLibrary::current();
            for (auto it = count.cbegin(); it != count.cend(); ++it) {
                const auto *definition = library->find(it.key());
                qInfo().noquote() << FixtureLog << QString("  %1 (%2): %3 %, around %4 %5")
                                     .arg(definition != nullptr ? definition->displayName : QString("?")).arg(it.key())
                                     .arg(100.0 * it.value() / ((side / 4) * (side / 4)), 0, 'f', 1)
                                     .arg(sumX[it.key()] / it.value(), 0, 'f', 0).arg(sumZ[it.key()] / it.value(), 0, 'f', 0);
            }
        }
}

} // namespace

int TsreTests::runGroundCoverFixture(const TestRunOptions &opts) {
    Q_UNUSED(opts);
    if (!Game::checkRoot(Game::root) || !Game::checkRoute(Game::route)) {
        qWarning() << FixtureLog << "a route is needed (--game-root, --route)";
        return 1;
    }
    Game::gui = false;
    Game::loadAllWFiles = false;
    Game::writeEnabled = true;
    if (Game::currentShapeLib == nullptr)
        Game::currentShapeLib = new ShapeLib();
    if (Game::currentEngLib == nullptr)
        Game::currentEngLib = new EngLib();
    Route *route = new Route();
    route->load();
    if (!route->loaded || Game::terrainLib == nullptr) {
        qWarning() << FixtureLog << "the route did not load";
        return 1;
    }
    // Cover for materials a route already has: TSRE_COVER_FIXTURE_MATERIALS=
    // "<meadow UiD>,<scree UiD>"; then its procedural tiles listed.
    // Heights for views: TSRE_COVER_FIXTURE_HEIGHTS="tileX,tileZ,x,z;...".
    for (const QString &point : qEnvironmentVariable("TSRE_COVER_FIXTURE_HEIGHTS").split(';', Qt::SkipEmptyParts)) {
        const QStringList v = point.split(',');
        if (v.size() != 4)
            continue;
        Game::terrainLib->getTerrainByXY(v[0].toInt(), v[1].toInt(), true);
        qInfo().noquote() << FixtureLog << "height at" << point << Game::terrainLib->getHeight(v[0].toInt(), v[1].toInt(),
                                                                                               v[2].toFloat(), v[3].toFloat());
    }
    const QStringList existing = qEnvironmentVariable("TSRE_COVER_FIXTURE_MATERIALS").split(',', Qt::SkipEmptyParts);
    if (existing.size() == 2) {
        coverLayers(existing[0].toUInt(), existing[1].toUInt());
        proceduralTiles(route);
        return 0;
    }
    const QString tiles = qEnvironmentVariable("TSRE_COVER_FIXTURE_TILES");
    if (tiles.isEmpty()) {
        survey();
        return 0;
    }
    const quint32 meadow = material("Meadow", qEnvironmentVariable("TSRE_COVER_FIXTURE_MEADOW", "UKGGrass.ace"));
    const quint32 scree = material("Scree", qEnvironmentVariable("TSRE_COVER_FIXTURE_SCREE", "UKGScrubRock.ace"));
    if (meadow == 0 || scree == 0)
        return 1;
    coverLayers(meadow, scree);
    int failed = 0;
    for (const QString &tile : tiles.split(';', Qt::SkipEmptyParts)) {
        const QStringList xz = tile.split(',');
        bool okX = false, okZ = false;
        const int x = xz.value(0).trimmed().toInt(&okX), z = xz.value(1).trimmed().toInt(&okZ);
        if (!okX || !okZ) {
            qWarning().noquote() << FixtureLog << "not a tile:" << tile;
            failed++;
            continue;
        }
        failed += paintTile(x, z, meadow, scree) ? 0 : 1;
    }
    return failed == 0 ? 0 : 1;
}
