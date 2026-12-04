/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef TSRE_TESTS_WORLDTILELOADINGTESTSUITE_H
#define TSRE_TESTS_WORLDTILELOADINGTESTSUITE_H

#include <tsre/tests/TestRunner.h>

namespace TsreTests {

// World tiles read on a worker and made over frames (task world
// tile-streaming), on the route given (--game-root, --route): the route's
// heaviest tiles read on the worker and made in slices equal those loaded at
// once (objects, order, UiDs, saved text); the route's ring asked for ahead
// and made; a tile wanted while it loads finished at once, never twice;
// stopping leaves nothing loading.
int runWorldTileLoadingSuite(const TestRunOptions &opts);

} // namespace TsreTests

#endif // TSRE_TESTS_WORLDTILELOADINGTESTSUITE_H
