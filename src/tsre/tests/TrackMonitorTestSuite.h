#pragma once

namespace TsreTests {
// Task explore 07, the track monitor. The core's track ahead on hand-made
// track (a line with home signals, speed posts for both ways, a warning and
// a resume post, a restricted zone, mileposts with a duplicate, a platform
// and a junction diverging left): every item at its distance, the first
// signal beyond the reach, the milepost reading at the front. Open Rails'
// layout (Explore::MonitorLayout): the rails' colours, the markers in km
// and miles, label spacing, the first-label rule, the top edge's signal,
// Static only. The monitor's document (explore-monitor-orts.rml) with its
// data model, its modes and Static only remembered in explore.json, the
// displays' train.ahead, the panels' places saved and placed again. No
// content or GL needed.
int runTrackMonitorSuite(bool verbose);
}
