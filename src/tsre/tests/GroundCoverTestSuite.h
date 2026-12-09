/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef TSRE_TESTS_GROUNDCOVERTESTSUITE_H
#define TSRE_TESTS_GROUNDCOVERTESTSUITE_H

#include <tsre/tests/TestRunner.h>

namespace TsreTests {

// Ground cover (task terrain ground-cover), no route needed: GroundCover
// blocks read, saved and read again; a block that cannot be used left out
// with a warning, never the file; unknown fields passed over. Placement:
// the same clumps for the same ground, each in its own cell, the density
// asked for, none on other materials, a repaint changing only the clumps
// where it painted, patches, clearance.
int runGroundCoverSuite(const TestRunOptions &opts);

// A developer's tool, not a check: the test scene of the ground cover
// research on the route given (--game-root, --route; a scratch copy, it is
// written). Without TSRE_COVER_FIXTURE_TILES it lists the tiles the track
// crosses by their relief. With TSRE_COVER_FIXTURE_TILES="x,z;x,z" (Route's
// tile keys) it adds the Meadow and Scree materials and their cover layers
// to terrainmaterials.dat, makes those tiles procedural, paints Scree on
// steep ground and Meadow elsewhere, and saves them.
int runGroundCoverFixture(const TestRunOptions &opts);

} // namespace TsreTests

#endif // TSRE_TESTS_GROUNDCOVERTESTSUITE_H
