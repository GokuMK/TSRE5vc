/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef WORLDCELLS_H
#define WORLDCELLS_H

#include <QtGlobal>

class RenderQueue;
class Route;
class Tile;
class WorldObj;

// World cells (renderer task 55): the static world of a square of a tile
// (128 m by default) baked on a worker into one mesh at the level its shapes
// draw at 1,025 m, its textures as layers of a shared texture array
// (128 x 128), so a view draws a cell in one call. The environment cube, the
// water's reflection and the cameras' and mirrors' views draw ready cells in
// place of their objects; the main view those beyond 1,024 m, its objects
// nearer. A cell not ready (baking, uploading, changed) leaves its objects
// drawn as before.
//
// Developer switches, read once: TSRE_CELLS=0 off (on by default, the user
// 2026-12-08, with the QRhi renderer: nothing baked where cells cannot be
// drawn, the OpenGL renderer or no BC3); TSRE_CELL_SIZE (m: 128, 256, 512,
// 1024; 128); TSRE_CELL_MAIN (m; 1,024; 0: the main view draws objects
// only); TSRE_CELL_STATS=1 logs each cell baked (objects, left out and why,
// vertices, layers, time) and a sum every 10 s; TSRE_CELL_DRAW=0 bakes
// without drawing (the bake's cost alone).
namespace WorldCells {

bool enabled();
bool drawn();
int cellSize();

// Main thread. Once a frame, after the world's gather: cells asked for in
// reach of the camera (the farthest a cell-drawing view draws, and a
// margin), baked ones made (their meshes and layers uploaded within a
// budget), far ones freed.
void frame(Route &route, const float *playerT, const float *playerW);
// The ready cells pushed for the views that draw cells (not the shadow
// maps): the secondary views, and the main view those beyond its distance
// (TSRE_CELL_MAIN). Before Tile::pushRenderItems: frame() marks the objects
// those cells draw (WorldObj::cellFar).
// The camera's place and the point it looks at (metres in its tile): the
// main view's far cells outside its view are left out (setMainView).
void push(RenderQueue &queue, const float *playerT, const float *playerW, const float *target);
// The main view's vertical field of view (radians) and aspect, before the
// gather: push() leaves out the far cells outside a cone holding its
// frustum (the main view's alone; the secondary views' cells are pushed
// all round). Not given: those wholly behind the camera only.
void setMainView(float verticalFov, float aspect);
// The alpha a view cuts cells' blended parts at: the secondary views 0.9,
// the main view TSRE_CELL_BLENDED's (above 1: none, their objects draw them).
float blendedCut(bool secondaryView);
// Whether an object is drawn by its ready cell in the views that draw
// cells (Tile::pushRenderItems marks its instances).
bool baked(const WorldObj &object);
// The cell an object of a tile lies in changed (an edit): made again, its
// objects drawn as before meanwhile.
void changed(int tileX, int tileZ, const float *position);
// Everything freed (the route left).
void clear();

// What the cells hold now (tests, logs).
struct Report {
    int cells = 0, baking = 0, baked = 0, ready = 0;
    int objects = 0, bakedObjects = 0;
    qint64 triangles = 0;
    int layers = 0;
    // Night layers held, those in their pages; the cells with night layers,
    // and those drawing them.
    int nightLayers = 0, nightLayersIn = 0, nightCells = 0, nightShown = 0;
    // The ready cells' items, the ready cells with any, and the pages.
    int items = 0, cellsWithItems = 0, pages = 0, nightPages = 0;
    // Bakes asked for so far (a rebake counts again).
    quint64 bakes = 0;
    // Ready cells the main view draws (TSRE_CELL_MAIN), their objects.
    int mainCells = 0, mainObjects = 0;
};
Report report();
// Tests: cells made drawable without a renderer (meshes and items, no
// texture pages), so objects get marked. Before the first frame.
void drawWithoutRenderer(bool on);

}

#endif
