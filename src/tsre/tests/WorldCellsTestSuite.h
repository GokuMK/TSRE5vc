/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef TSRE_TESTS_WORLDCELLSTESTSUITE_H
#define TSRE_TESTS_WORLDCELLSTESTSUITE_H

#include <tsre/tests/TestRunner.h>

namespace TsreTests {

// World cells (renderer task 55) on the route given (--game-root, --route):
// a shape's last level read for a bake; the cells around its heaviest tile
// baked and drawn (without a renderer), their objects marked, one item a
// page (the light kinds in the vertices); night textures' layers asked for
// by day, built by night and drawn by every cell with any; an edited
// object's cell baked again, without it while it is edited, with it once
// settled; a deleted object's cell baked again; cells far away freed, none
// left after clearing.
int runWorldCellsSuite(const TestRunOptions &opts);

} // namespace TsreTests

#endif // TSRE_TESTS_WORLDCELLSTESTSUITE_H
