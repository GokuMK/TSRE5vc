/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef GROUNDCOVER_H
#define GROUNDCOVER_H

#include <QtGlobal>
#include <QVector>
#include <array>
#include <vector>

class RenderQueue;
class Route;
class TerrainMaterialMap;
struct GroundCoverLayer;

// Ground cover (task terrain ground-cover, research): shapes a painted route
// material grows (grass, flowers, stones), its GroundCover layers in
// terrainmaterials.dat. Nothing is saved: placement follows from the tile's
// material map, its heights and a hash of each place, made again when they
// change.
//
// The research draws it more than one way, chosen by TSRE_COVER_MODE (read
// once): off; a (default): each clump submitted to the queue every frame,
// its level picked on the CPU, as Forest draws its trees (the baseline);
// d: a pattern of places shared by every cell, drawn instanced per shape,
// level and tile over the cells in reach, the vertex shader placing and
// rejecting each place (GroundCover.glsl, RenderItem::cover): no clumps on
// the CPU; c: the user's hash levels, 8 m cells baked into meshes (each
// level), a uniformly painted cell sharing one of a layer's four meshes, an
// edge cell a mesh of its own content, drawn instanced over the cells with
// the same mesh, the vertex shader placing each clump on the ground; b: A's
// placement (the clumps kept, on the CPU), each cell's matrices in a pool
// texture by layer, shape and rank, drawn instanced per tile, shape and
// level over runs of cells (the vertex shader finds its run and clump and
// rejects by the band and the thinning only). Cover draws in the main view and the sun's shadow maps only.
// QRhi only: nothing with the OpenGL renderer.
//
// Developer switches, read once: TSRE_COVER_MODE; TSRE_COVER_STATS=1 logs
// cells, clumps and times every 2 s; TSRE_COVER_BUDGET_MS (2) the main
// thread's time a frame for making cells (all at once after a jump).
namespace GroundCover {

enum class Mode { Off, Queue, Pattern, Baked, Records };
Mode mode();

// Cells are squares of a tile, CellSize metres, CellsPerTile a side.
constexpr int CellSize = 32;
constexpr int CellsPerTile = 2048 / CellSize;

// Main thread, once a frame before the gather: cells in reach of the camera
// made (within the budget, nearest first), changed ones made again, far ones
// freed.
void frame(Route &route, const float *playerT, const float *playerW);
// The cover pushed for the main view and its shadows (RENDER_DEFAULT only).
// The camera's place and the point it looks at (metres in its tile).
void push(RenderQueue &queue, const float *playerT, const float *playerW, const float *target);
// The main view's vertical field of view (radians) and aspect, before the
// gather. With TSRE_COVER_FRUSTUM=1 variant B leaves out the cells outside
// a cone holding the main view's frustum (research, the Deck's numbers
// 2026-12-09); otherwise only those wholly behind the camera.
void setMainView(float verticalFov, float aspect);
// Everything freed (the route left).
void clear();

struct Report {
    int cells = 0;            // resident
    qint64 clumps = 0;        // in resident cells
    qint64 submitted = 0;     // last frame, to the queue
    int draws = 0;            // last frame (c, d)
    qint64 places = 0;        // last frame, instances drawn (d)
    int bakedMeshes = 0;      // held (c)
    qint64 bakedBytes = 0;    // their vertices (c)
    int bakes = 0;            // last frame (c)
    double bakeMs = 0.0;      // last frame (c)
    int made = 0;             // cells made last frame
    double makeMs = 0.0;      // last frame
    double pushMs = 0.0;      // last frame
    quint64 madeTotal = 0;    // cells made so far
    // Variant B with TSRE_COVER_STATS, last frame: its instances the vertex
    // shader would keep, and those it rejects by the level's distance band
    // or by the thinning (each clump's rank against the share kept at its
    // own distance), counted on the CPU as the shader tests them.
    qint64 kept = 0, outOfBand = 0, thinned = 0;
};
Report report();

// Placement, the part without the renderer (tests use it directly).
//
// One clump: where it stands in its tile (metres, the tile's render
// coordinates), its rotation times its scale as three columns (the shape's
// x, y and z axes in the tile), the layer and the shape of that layer it
// draws, and its rank (0 to 1) for thinning with distance.
struct Clump {
    float position[3] = {0.0f, 0.0f, 0.0f};
    float basis[9] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    quint16 layer = 0;
    quint16 shape = 0;
    float rank = 0.0f;
};

// A layer as placement uses it: its material and its index in it.
struct PlacedLayer {
    quint32 material = 0;
    int index = 0;
    const GroundCoverLayer *layer = nullptr;
    // Each shape's height (m, 0 unknown) for sinking.
    QVector<float> shapeHeights;
};

// What a cell is placed on: its tile, the tile's material map and the route
// material of each local id (0 none).
struct Ground {
    int tileX = 0, tileZ = 0;
    const TerrainMaterialMap *map = nullptr;
    std::array<quint32, 256> uids{};
    // The ground's height (m) at a place, false where unknown (nothing
    // placed there); null: flat at 0 (tests).
    bool (*height)(const Ground &ground, float x, float z, float &y) = nullptr;
    // Squared horizontal distances of points (x, z pairs) to the nearest
    // track or road centre line, exact within limit metres (larger beyond);
    // bbox: min x, max x, min z, max z. Null: no lines (tests).
    void (*clearance)(const Ground &ground, const float *bbox, float limit,
                      QVector<float> &xz, QVector<float> &squared) = nullptr;
};

// The material weight of a route material at a place (tile render
// coordinates): the bilinear weights of the four nearest map texels that
// carry it, as the terrain shader blends them.
float materialWeight(const Ground &ground, quint32 material, float x, float z);

// Thinning with distance (GroundCover.glsl's coverKeep and coverSize the
// same): the share of a layer's clumps kept at a distance (m), all to its
// full distance, then falling as the square of the distance, so a row of a
// view's pixels across the ground holds about as many clumps as near, and
// that times a straight fall to none at its end distance. A clump is kept
// while its rank is below the share.
float keepShare(const GroundCoverLayer &layer, float distance);
// A kept clump's size (0 to 1): whole until the last quarter of the way to
// the distance its rank is left out at (ShrinkSpan of that distance), then
// shrinking to nothing there, so no clump pops.
constexpr float ShrinkSpan = 0.25f;
float clumpSize(const GroundCoverLayer &layer, float rank, float distance);

// A cell's clumps of the given layers, in layer order (a layer's clumps in
// grid order). Deterministic: the same ground and layers give the same
// clumps, whatever else is resident.
void place(const Ground &ground, int cellI, int cellJ, const QVector<PlacedLayer> &layers,
           std::vector<Clump> &out);

}

#endif
