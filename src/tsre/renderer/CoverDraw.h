/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef COVERDRAW_H
#define COVERDRAW_H

// A ground cover draw (task terrain ground-cover, variant D): a clump's mesh
// drawn once a place of a shared pattern in each of the draw's cells. The
// QRhi renderer's cover program (TSRE_COVER, GroundCover.glsl) places each
// instance in the vertex shader from the pattern, the tile's heights,
// material map and clearance, and these values; a place the material, the
// patches, the slope, the clearance, the draw's distance band or the
// thinning rejects is moved out of the view. Owned by its producer, valid
// until the frame is drawn; a packet points at it (RenderItem::cover).
struct CoverDraw {
    static constexpr int Values = 10;
    static constexpr int MaxCells = 128;
    // Places a cell times cells.
    int instances = 0;
    // RhiTextures handles: the pattern (RGBA32F), the tile's heights
    // (RGBA32F, the height in red), its material map (R8) and clearance
    // (R8, 0.1 m a step).
    unsigned int pattern = 0;
    unsigned int heights = 0;
    unsigned int materialMap = 0;
    unsigned int clearance = 0;
    // GroundCover.glsl's coverValues.
    float values[Values][4] = {};
    // Variant C: the mesh holds the cell's clumps (merged), each vertex its
    // place in the cell (second texture coordinates) and rank and random
    // number (alpha); the material is in the mesh, the cells the instances.
    bool baked = false;
    // Variant B: the clumps were placed on the CPU, their matrices in the
    // pattern texture; cellData holds the draw's runs (TSRE_COVER_RECORDS).
    bool records = false;
    // The cells: their corner in the tile (x, z), their column and row.
    int cells = 0;
    float cellData[MaxCells][4] = {};
};

#endif
