#pragma once

#include <QString>

namespace TsreTests {
// display-render (task scripting 08): a tool, not a test. Displays'
// documents drawn into PNG files outside the game, frame by frame, for
// their authors: `--test-cases <json>` names the documents, their size,
// input and data (`eng`, `cab`, `car`, `train` with its fields, `cars` a
// count, the cars' numbers or each one's {number, name, kind, tags}, `stops`, the clock; `params`, a cab
// description's display's parameters; `sun`, the sun's elevation), and each one's
// frames: its device's power (`on`; `at`: the start's seconds, the real
// device's, played at the template's timescale; `onFor`: simulation
// seconds), its frame keys pressed and released and its touches (document
// pixels) before the frame is drawn, a frame's own `eng` and `cab` values
// over the document's, `sun` its own, `cars` (the document's or a frame's) a list of the
// train's cars' values (train.cars[i].eng). The PNGs go to `out` (relative to the JSON's folder;
// default: its folder), named `<document>-<frame>.png`. A frame's `repeat`
// draws it that many more times first, its clock `step` seconds on at each
// (default 0.05), not saved: with TSRE_DISPLAY_LOG, a document's cost per
// redraw. Exit 1 when a document does not load or a frame is not drawn.
int runDisplayRenderSuite(const QString &casesFile, bool verbose);
}
