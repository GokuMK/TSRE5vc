#include <tsre/tests/DisplaysTestSuite.h>
#include <tsre/tests/TokenTestSupport.h>
#include <tsre/renderer/OpenGL3Renderer.h>
#include <tsre/renderer/UiDrawList.h>
#include <tsre/renderer/rhi/RhiContext.h>
#include <tsre/renderer/rhi/RhiTextures.h>
#include <tsre/renderer/rhi/RhiUiDrawer.h>
#include <tsre/camera/CameraFree.h>
#include <tsre/camera/DisplayFocus.h>
#include <tsre/shape/SFileDocument.h>
#include <tsre/shape/ShapeControls.h>
#include <tsre/shape/ShapeDisplays.h>
#include <tsre/fileFunctions/FileBuffer.h>
#include <tsre/fileFunctions/ReadFile.h>
#include <tsre/fileFunctions/ParserX.h>
#include <tsre/shape/ShapeMetadata.h>
#include <tsre/sim/RouteBook.h>
#include <tsre/sim/SimulationFrame.h>
#include <tsre/sim/SimulationInput.h>
#include <tsre/tdb/StationPlatforms.h>
#include <tsre/tdb/TDB.h>
#include <tsre/tdb/TRitem.h>
#include <tsre/tdb/TRnode.h>
#include <tsre/tdb/TSection.h>
#include <tsre/tdb/TSectionDAT.h>
#include <tsre/ui/UiDisplay.h>
#include <tsre/ui/UiDeviceStart.h>
#include <tsre/geo/GeoCoordinates.h>
#include <tsre/map/OsmMapLayer.h>
#include <tsre/ui/UiRouteDisplays.h>
#include <tsre/ui/UiShapeDisplays.h>
#include <tsre/ui/UiRenderInterface.h>
#include <tsre/ui/UiRuntime.h>
#include <tsre/ui/UiViewSurfaces.h>
#include <tsre/script/ScriptState.h>
#include <tsre/Game.h>
#include <tsre/math3d/GLMatrix.h>
#include <tsre/ogl/GLUU.h>
#include <tsre/ogl/OglObj.h>

#include <RmlUi/Core.h>
#include <rhi/qrhi.h>
#include <QCoreApplication>
#include <QScopedValueRollback>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QMatrix4x4>
#include <QThread>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QTemporaryDir>
#include <QtMath>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <lua.h>

namespace {

// 64 x 32: red, its top left quarter blue, a bound colour at the bottom
// right (16 x 8).
const char *const Document = R"(<rml>
<head>
<style>
body, div { display: block; }
body { margin: 0; width: 64px; height: 32px; background-color: #ff0000; }
div { position: absolute; }
#corner { left: 0; top: 0; width: 32px; height: 16px; background-color: #0000ff; }
#value { left: 48px; top: 24px; width: 16px; height: 8px; }
</style>
</head>
<body data-model="sample"><div id="corner"></div><div id="value" data-style-background-color="colour"></div></body>
</rml>)";

// The same layout bound to the data model `display`: the corner a train's
// extra by key, the bound colour green while a key it has not reads as
// empty text, magenta once it has it.
const char *const ExtraDocument = R"(<rml>
<head>
<style>
body, div { display: block; }
body { margin: 0; width: 64px; height: 32px; background-color: #ff0000; }
div { position: absolute; }
#corner { left: 0; top: 0; width: 32px; height: 16px; }
#value { left: 48px; top: 24px; width: 16px; height: 8px; }
</style>
</head>
<body data-model="display"><div id="corner" data-style-background-color="departures[0].extra.colour"></div><div id="value" data-style-background-color="departures[0].extra.other == '' ? '#00ff00' : '#ff00ff'"></div></body>
</rml>)";

// The same for a car's display: the corner its train's field `operator`
// (a C++ keyword: bound by name), the bound colour green while its next
// station is Alpha and its stops are Beta, left, and Alpha, magenta else.
const char *const TrainDocument = R"(<rml>
<head>
<style>
body, div { display: block; }
body { margin: 0; width: 64px; height: 32px; background-color: #ff0000; }
div { position: absolute; }
#corner { left: 0; top: 0; width: 32px; height: 16px; }
#value { left: 48px; top: 24px; width: 16px; height: 8px; }
</style>
</head>
<body data-model="display"><div id="corner" data-style-background-color="train.operator"></div><div id="value" data-style-background-color="train.next == 'Alpha' &amp;&amp; train.stops.size == 2 &amp;&amp; train.stops[0].passed &amp;&amp; !train.stops[1].passed &amp;&amp; train.stops[1].station == 'Alpha' ? '#00ff00' : '#ff00ff'"></div></body>
</rml>)";

// The same for a car's own display (Car, task scripting 03): the corner
// blue while its number is 7 and its tags hold `bike` and not `bik` (has),
// the bound colour green while its train has three cars, its own among them
// by its index and the first an engine, magenta else.
const char *const CarDocument = R"(<rml>
<head>
<style>
body, div { display: block; }
body { margin: 0; width: 64px; height: 32px; background-color: #ff0000; }
div { position: absolute; }
#corner { left: 0; top: 0; width: 32px; height: 16px; }
#value { left: 48px; top: 24px; width: 16px; height: 8px; }
</style>
</head>
<body data-model="display"><div id="corner" data-style-background-color="car.number == '7' &amp;&amp; (car.tags | has('bike')) &amp;&amp; !(car.tags | has('bik')) ? '#0000ff' : '#ff00ff'"></div><div id="value" data-style-background-color="train.cars.size == 3 &amp;&amp; train.cars[car.index].number == car.number &amp;&amp; train.cars[0].kind == 'engine' &amp;&amp; train.cars[1].length == 21.5 &amp;&amp; train.cars[1].doors.size == 2 &amp;&amp; train.cars[1].doors[1].side == 'right' &amp;&amp; train.cars[1].doors[0].position == 1.5 &amp;&amp; train.cars[1].maxSpeed == 40 &amp;&amp; train.cars[1].flipped &amp;&amp; !train.cars[0].flipped &amp;&amp; train.reversed ? '#00ff00' : '#ff00ff'"></div></body>
</rml>)";

// The same for a cab's display (Eng, task scripting 07): the corner blue
// while its car's number is 7, its vehicle's pantograph1 flag up and its
// mode text "drive"; the bound colour green while its speed is over 10 and a
// value it has not reads 0, magenta else.
const char *const EngDocument = R"(<rml>
<head>
<style>
body, div { display: block; }
body { margin: 0; width: 64px; height: 32px; background-color: #ff0000; }
div { position: absolute; }
#corner { left: 0; top: 0; width: 32px; height: 16px; }
#value { left: 48px; top: 24px; width: 16px; height: 8px; }
</style>
</head>
<body data-model="display"><div id="corner" data-style-background-color="car.number == '7' &amp;&amp; eng.pantograph1 &amp;&amp; eng.mode == 'drive' ? '#0000ff' : '#ff00ff'"></div><div id="value" data-style-background-color="eng.speed &gt; 10 &amp;&amp; eng.missing == 0 &amp;&amp; params.tex == './a/b' &amp;&amp; params.none == '' &amp;&amp; train.cars[1].eng.brakeCylinder == 150000 &amp;&amp; train.cars[1].eng.missing == 0 ? '#00ff00' : '#ff00ff'"></div></body>
</rml>)";

// A display looked at gets the keys (task scripting 10): X taken (its
// handler stops it, the body turns blue), any other passed on; green till
// then.
const char *const KeysDocument = R"(<rml>
<head>
<style>
body { display: block; margin: 0; width: 64px; height: 32px; background-color: #00ff00; }
body.took { background-color: #0000ff; }
</style>
</head>
<body data-model="display" onkeydown="if event.parameters.key_identifier == rmlui.key_identifier.X then document:SetClass('took', true); event:StopPropagation() end"></body>
</rml>)";

// A device starting (task scripting 08), on TSRE's template: its start's
// steps blue from 0 s, green from 10 s (a red corner from 15 s), its app
// magenta from 20 s (the real device's seconds, played at the template's
// timescale); off, black. A second start's step takes the linux preset with
// its maker, a progress bar and a console line of its own time.
const char *const DeviceDocument = R"(<rml>
<head>
<style>
body { margin: 0; width: 64px; height: 32px; background-color: #ffff00; }
#late { display: block; position: absolute; left: 0; top: 0; width: 8px; height: 8px; background-color: #ff0000; }
#mark { display: block; position: absolute; left: 0; top: 24px; width: 8px; height: 8px; }
</style>
</head>
<body template="tsre-device" data-model="display">
<start end="20">
<step at="0" style="background-color: #0000ff;"></step>
<step at="10" style="background-color: #00ff00;"><div id="late" at="15"></div></step>
</start>
<app style="background-color: #ff00ff;"><div id="mark" data-style-background-color="device.ready &amp;&amp; device.on &amp;&amp; device.on_for &gt; 0 &amp;&amp; device.time &gt; 24 &amp;&amp; device.time &lt; 26 ? '#ff00ff' : '#000000'"></div></app>
</body>
</rml>)";

const char *const PresetDocument = R"(<rml>
<head><style>body { margin: 0; width: 64px; height: 32px; }</style></head>
<body template="tsre-device" data-model="display">
<start end="10">
<step id="splash" at="2" until="6" preset="linux" maker="PESA" text="Loading"><line id="line" at="4">INIT</line><line id="early" until="4">BOOT</line></step>
<step id="cursor" at="6" preset="cursor"></step>
<step id="unknown" at="8" preset="nothing"></step>
</start>
<app id="app"></app>
</body>
</rml>)";

// A device for the template's hidden game (tsre-device.lua): its start 10 s,
// its app filling its screen.
const char *const GameDocument = R"(<rml>
<head><style>body { margin: 0; width: 320px; height: 200px; }
#app-box { display: block; position: absolute; left: 0; top: 0; right: 0; bottom: 0; }</style></head>
<body template="tsre-device" data-model="display">
<start end="10"><step at="0"></step></start>
<app><div id="app-box"></div></app>
</body>
</rml>)";

// A document's own template named as TSRE's: refused, TSRE's kept.
const char *const ImpostorTemplate = R"(<template name="tsre-device" content="impostor-content">
<head></head>
<body><div id="impostor"><div id="impostor-content"></div></div></body>
</template>)";
const char *const ImpostorDocument = R"(<rml>
<head><link type="text/template" href="impostor.rml"/><style>body { width: 64px; height: 32px; }</style></head>
<body template="tsre-device"><app id="app"></app></body>
</rml>)";

// TSRE's functions (step 10), eight cells of 8 x 8 along the top, each
// green when its expressions give what they should, magenta else; drawn at
// 14:00 on Sunday 2026-11-01, a row booked at 14:25, 5 minutes late, with
// no platform. The cycle's cell magenta at 14:00:04 (drawn again: the clock
// is in its expression).
const char *const FunctionsDocument = R"(<rml>
<head>
<style>
body, div { display: block; }
body { margin: 0; width: 64px; height: 32px; background-color: #ff0000; }
div { position: absolute; top: 0; width: 8px; height: 8px; }
.seg.seg-a.seg-b.seg-c { background-color: #00ff00; }
.seg.seg-a.seg-b.seg-c.seg-d { background-color: #ff00ff; }
</style>
</head>
<body data-model="display" surface="paper">
<div style="left: 0px;" data-style-background-color="(departures[0].time | format_time('h:mm AP')) == '2:25 PM' ? '#00ff00' : '#ff00ff'"></div>
<div style="left: 8px;" data-style-background-color="(date | format_date('dd.MM.yyyy')) == '01.11.2026' &amp;&amp; (date | format_date('dddd', 'pl')) == 'niedziela' ? '#00ff00' : '#ff00ff'"></div>
<div style="left: 16px;" data-style-background-color="(day | pad(2)) == '01' &amp;&amp; year == 2026 &amp;&amp; month == 11 &amp;&amp; clock == 50400 ? '#00ff00' : '#ff00ff'"></div>
<div style="left: 24px;" data-style-background-color="(departures[0].platform | default('-')) == '-' &amp;&amp; (departures[0].id | default('-')) == 'T1' ? '#00ff00' : '#ff00ff'"></div>
<div style="left: 32px;" data-style-background-color="(departures[0].time | add_minutes(departures[0].delay)) == '14:30' &amp;&amp; ('23:58' | add_minutes(5)) == '00:03' ? '#00ff00' : '#ff00ff'"></div>
<div style="left: 40px;" data-style-background-color="(departures[0].time | minutes_until(clock)) == 25 &amp;&amp; ('13:59' | minutes_until(clock)) == -1 ? '#00ff00' : '#ff00ff'"></div>
<div style="left: 48px;" data-style-background-color="(clock | cycle(4, true, false)) &amp;&amp; (clock | cycle(9, 'a', 'b', 'c')) == 'c' ? '#00ff00' : '#ff00ff'"></div>
<div style="left: 56px;" data-style-background-color="(departures[0].platform | format_time('HH:mm')) == '' &amp;&amp; (day | pad) == '' &amp;&amp; cycle(4, 'a', 'b') == '' ? '#00ff00' : '#ff00ff'"></div>
<div style="left: 0px; top: 8px;" data-style-background-color="(departures[0].time | countdown(clock)) == '0:25:00' &amp;&amp; ('13:59' | countdown(clock)) == '' &amp;&amp; ('1:59:30' | countdown(clock)) == '11:59:30' ? '#00ff00' : '#ff00ff'"></div>
<div style="left: 8px; top: 8px;" data-style-background-color="(21 | bit(4)) &amp;&amp; (21 | bit(16)) &amp;&amp; !(21 | bit(2)) &amp;&amp; (34 | bit(2)) ? '#00ff00' : '#ff00ff'"></div>
<div style="left: 16px; top: 8px;" data-style-background-color="sun &lt; 0 &amp;&amp; sun &gt; -7 ? '#00ff00' : '#ff00ff'"></div>
<div style="left: 24px; top: 8px;" data-style-background-color="(87 | seven_segment(0, 3)) == '' &amp;&amp; (87.9 | seven_segment(2, 3)) == 'seg-a seg-b seg-c' &amp;&amp; (87 | seven_segment(1, 3)) == 'seg-a seg-b seg-c seg-d seg-e seg-f seg-g' &amp;&amp; ((0 - 5.5) | seven_segment(1, 3)) == 'seg-g' &amp;&amp; (1234 | seven_segment(0, 3)) == 'seg-a seg-b seg-d seg-e seg-g' ? '#00ff00' : '#ff00ff'"></div>
<div style="left: 32px; top: 8px;" data-style-background-color="('12.5' | seven_segment(1, 3)) == 'seg-a seg-b seg-d seg-e seg-g seg-dp' &amp;&amp; ('Err' | seven_segment(0, 3)) == 'seg-a seg-d seg-e seg-f seg-g' &amp;&amp; ('Err' | seven_segment(2, 3)) == 'seg-e seg-g' &amp;&amp; (87 | seven_segment(3, 3)) == '' &amp;&amp; (departures[0].platform | seven_segment(0, 1)) == '' ? '#00ff00' : '#ff00ff'"></div>
<div style="left: 40px; top: 8px;" data-attr-class="'seg ' + (87 | seven_segment(2, 3)) + ''"></div>
</body>
</rml>)";

// The same layout: the corner a picture from the route's TEXTURES (blue),
// the bound colour set by Lua on `displayupdate` (green before noon,
// magenta after).
// Its data model in its Lua as `display` (the review of task maszyna 08):
// green when every value read is the one given, else red.
const char *const LuaDataDocument = R"RML(<rml>
<head>
<style>
body { display: block; margin: 0; width: 64px; height: 32px; background-color: #ff0000; }
</style>
<script>
function luaDataCheck(document)
    local d = display
    local ok = d ~= nil and d.train.stops[2].station == "Alpha" and d.train.stops[1].passed == true
        and d.train.number == "61120" and d.eng.speed == 12.5 and d.eng.doors == true and d.eng.mode == "eco"
        and d.params.tex == "a/b" and d.car.name == "x|y" and d.device.on == true and #d.train.cars == 1
        and d.train.cars[1].eng.speed == 12.5 and d.hours == 12 and d.minutes == 5
        and d.train.cars[1].length == 21.5 and d.train.cars[1].doors[1].position == 1.5
        and d.train.cars[1].doors[1].side == "left" and d.train.reversed == true
        and d.train.cars[1].maxSpeed == 40 and d.car.maxSpeed == 40 and d.car.flipped == true
    -- TSRE's document functions, the expressions' own (tsre.document).
    local f = require "tsre.document"
    ok = ok and f.minutes_until("10:01", 36030, "up") == 1 and f.minutes_until("10:01", 36030) == 0
        and f.pad(5, 2) == "05" and f.cycle(4, 3, "a", "b") == "b" and f.seven_segment(12, 1, 3) == "seg-b seg-c"
        and f.seven_segment(12, 0, 3) == "" and f.default("", "-") == "-" and f.bit(5, 4) == true
    -- A value counting as on (displays.common): the text a vehicle
    -- publishes ("closed", "up") on, other text ("open", "down") off.
    local c = require "displays.common"
    ok = ok and c.on(d.eng.circuitBreaker) and not c.on(d.eng.pantographs) and c.on(" Up ") and c.on(true)
        and c.on(2) and not c.on(0) and not c.on("") and not c.on(nil) and not c.on("eco")
    document.style["background-color"] = ok and "#00ff00" or "#0000ff"
end
</script>
</head>
<body ondisplayupdate="luaDataCheck(document)"></body>
</rml>)RML";

// An Eng display's train's driver's timetable (task explore 09): its Lua
// reads `display.train.book` and the stops' km, and MaSzyna's table
// (displays.maszyna_table) makes its rows of the book's points: the line
// speed's changes in the Km and V columns, the traction (black where it
// changes), the half minutes, the running times.
const char *const BookDataDocument = R"RML(<rml>
<head>
<style>
body { display: block; margin: 0; width: 64px; height: 32px; background-color: #ff0000; }
</style>
<script>
function bookDataCheck(document)
    local d = display
    local b = d and d.train.book
    local ok = b ~= nil and b.known and b.metric and b.at == 1500 and b.current == 5 and #b.rows == 6
    ok = ok and b.rows[1].kind == "train" and b.rows[1].locos == "SM42 ×2" and b.rows[1].mass == 204
        and b.rows[1].length == 70 and b.rows[1].top_speed_text == "108" and not b.rows[1].passed
        and b.rows[2].kind == "station" and b.rows[2].name == "Alpha" and b.rows[2].km_text == "10.000"
        and b.rows[2].speed_text == "80" and b.rows[2].speed_changes and b.rows[2].stop == 1
        and b.rows[2].departs == "08:00" and b.rows[2].passed
        and b.rows[4].kind == "marker" and b.rows[4].passes == "08:01" and b.rows[4].passes_half
        and b.rows[4].estimated and b.rows[4].passed and b.rows[4].passing == 28895
        and b.rows[5].arrives == "08:05" and b.rows[5].departs_half and not b.rows[5].passed
        and b.rows[5].distance == 2000 and d.train.stops[2].km_text == "12.000" and d.train.stops[2].speed_text == "100"
    local tables = require "displays.maszyna_table"
    local t = tables.train()
    local r = t and t.stops or {}
    ok = ok and t.book and #r == 3 and r[1].station == "Alpha" and #r[1].speeds == 2
        and r[1].speeds[1].km == "10.000" and r[1].speeds[1].speed == "80" and r[1].speeds[2].km == "10.500"
        and r[1].speeds[2].speed == "100" and r[1].height == 96 and r[2].height == 48
        and r[1].train_change and not r[2].train_change and r[3].train_change
        and r[1].traction.mass == 204 and r[3].traction.mass == 144 and r[3].traction.locos[1] == "SM42 ×2"
        and r[2].arrives == "" and r[2].departs == "08:01" and r[2].departs_half
        and tables.firstOpen(t) == 3 and tables.rowHeight(1) == 96
    local X = { 0, 45, 125, 210, 500, 577, 617, 677, 737, 797 }
    local rml = tables.rows(t, X, 1, 3, 0, 10000)
    local function has(text) return rml:find(text, 1, true) ~= nil end
    ok = ok and has(">10.500<") and has(">100<") and has(">podg Gamma<") and has(">Beta ; ph<")
        and has(">144<") and has(">1.5<") and has(">3.5<") and has(">12.000<") and has("vertical-align: super")
        and has("color: #696969")
    document.style["background-color"] = ok and "#00ff00" or "#0000ff"
end
</script>
</head>
<body ondisplayupdate="bookDataCheck(document)"></body>
</rml>)RML";

// A camera's view in a picture (task scripting 11): the left half the
// view, the right half black.
const char *const ViewDocument = R"(<rml>
<head>
<style>
body, img { display: block; }
body { margin: 0; width: 64px; height: 32px; background-color: #000000; }
img { position: absolute; left: 0; top: 0; width: 32px; height: 32px; }
</style>
</head>
<body><img src="view:rear"/></body>
</rml>)";

const char *const PictureDocument = R"(<rml>
<head>
<style>
body, div, img { display: block; }
body { margin: 0; width: 64px; height: 32px; background-color: #ff0000; }
img, div { position: absolute; }
#corner { left: 0; top: 0; width: 32px; height: 16px; }
#value { left: 48px; top: 24px; width: 16px; height: 8px; background-color: #000000; }
</style>
</head>
<body data-model="display" ondisplayupdate="document:GetElementById('value').style['background-color'] = event.parameters.time >= 43200 and '#ff00ff' or '#00ff00'"><img id="corner" src="blue.png"/><div id="value"></div></body>
</rml>)";

// Gradients (task scripting 15), 64 x 64 on black: linear red to blue across
// the top band; radial white to black (its middle at 16 32); conic red to
// blue round 48 32 from the top, clockwise; repeating stripes, 4 px black and
// 4 px white, across the bottom band.
const char *GradientDocument = R"RML(<rml>
<head>
<style>
body { width: 64px; height: 64px; background-color: #000000; }
div { display: block; position: absolute; }
#linear { left: 0px; top: 0px; width: 64px; height: 16px; decorator: linear-gradient(to right, #ff0000, #0000ff); }
#radial { left: 0px; top: 16px; width: 32px; height: 32px; decorator: radial-gradient(circle, #ffffff, #000000); }
#conic { left: 32px; top: 16px; width: 32px; height: 32px; decorator: conic-gradient(#ff0000, #0000ff); }
#stripes { left: 0px; top: 48px; width: 64px; height: 16px; decorator: repeating-linear-gradient(to right, #000000 0px, #000000 4px, #ffffff 4px, #ffffff 8px); }
</style>
</head>
<body><div id="linear"></div><div id="radial"></div><div id="conic"></div><div id="stripes"></div></body>
</rml>)RML";

// What the gradient document shows where, its texture's first row its top.
bool gradientsDrawn(const QByteArray &rows, QString &seen) {
    if (rows.size() != 64 * 64 * 4) {
        seen = "no picture";
        return false;
    }
    const auto at = [&rows](int x, int y) {
        const auto *p = reinterpret_cast<const unsigned char *>(rows.constData()) + (size_t(y) * 64 + x) * 4;
        return std::array<int, 4>{p[0], p[1], p[2], p[3]};
    };
    const auto near = [](const std::array<int, 4> &c, int r, int g, int b) {
        return std::abs(c[0] - r) <= 40 && std::abs(c[1] - g) <= 40 && std::abs(c[2] - b) <= 40;
    };
    const auto text = [](const std::array<int, 4> &c) { return QString("(%1 %2 %3)").arg(c[0]).arg(c[1]).arg(c[2]); };
    const auto left = at(2, 8), middle = at(32, 8), right = at(61, 8), centre = at(16, 32), corner = at(1, 17),
               afterTop = at(49, 17), beforeTop = at(46, 17), dark = at(2, 56), light = at(6, 56), dark2 = at(10, 56);
    seen = "linear " + text(left) + text(middle) + text(right) + " radial " + text(centre) + text(corner) + " conic "
            + text(afterTop) + text(beforeTop) + " stripes " + text(dark) + text(light) + text(dark2);
    return near(left, 255, 0, 0) && near(middle, 128, 0, 128) && near(right, 0, 0, 255) && near(centre, 255, 255, 255)
            && corner[0] < 40 && near(afterTop, 255, 0, 0) && near(beforeTop, 0, 0, 255) && near(dark, 0, 0, 0)
            && near(light, 255, 255, 255) && near(dark2, 0, 0, 0);
}

QByteArray readGl(QOpenGLExtraFunctions *f, unsigned int texture, int level, int width, int height);

// Gradients drawn by OpenGL (task scripting 15).
void checkOpenGlGradients(TokenTest::Suite &test, const QString &gradientPath) {
    QOpenGLContext context;
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CompatibilityProfile);
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create()) {
        test.check(false, "OpenGL: an offscreen context (gradients)");
        return;
    }
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface)) {
        test.check(false, "OpenGL: an offscreen context (gradients)");
        return;
    }
    QOpenGLExtraFunctions *f = context.extraFunctions();
    {
        OpenGL3Renderer renderer;
        Ui::Display display(64, 64);
        const bool loaded = display.load(gradientPath);
        display.update();
        const unsigned int texture = display.draw(renderer);
        QString seen;
        const bool drawn = loaded && texture != 0 && gradientsDrawn(readGl(f, texture, 0, 64, 64), seen);
        test.check(drawn, "OpenGL: gradients, linear, radial, conic and repeating: " + seen);
        display.release(renderer);
    }
    context.doneCurrent();
}

// Lua environments (task scripting 13): two documents defining the same
// global function, each handler calling its document's; one sharing a value
// through _G; a handler written later by inner_rml in its document's too.
const char *EnvironmentDocumentA = R"RML(<rml>
<head>
<script>
function whoAmI() return "a" end
_G.sharedFromA = 42
</script>
</head>
<body onload="document:GetElementById('later').inner_rml = '&lt;div id=&quot;written&quot; onenvcheck=&quot;element:SetClass(whoAmI(), true)&quot;&gt;&lt;/div&gt;'" onenvcheck="document:GetElementById('mark'):SetClass(whoAmI(), true)"><div id="mark"></div><div id="later"></div></body>
</rml>)RML";
const char *EnvironmentDocumentB = R"RML(<rml>
<head>
<script>
function whoAmI() return "b" end
</script>
</head>
<body onenvcheck="local mark = document:GetElementById('mark'); mark:SetClass(whoAmI(), true); if sharedFromA == 42 then mark:SetClass('shared', true) end"><div id="mark"></div></body>
</rml>)RML";

// Clip masks (task scripting 12), 64 x 64 on black: a rounded box (green),
// a box turned 45 degrees (red), and a turned box inside a rounded one
// (blue: RmlUi intersects the two masks). Each box's content is larger than
// it, so only a mask keeps it inside.
const char *ClipDocument = R"(<rml>
<head>
<style>
body { width: 64px; height: 64px; background-color: #000000; }
div { display: block; }
#round { position: absolute; left: 0px; top: 0px; width: 16px; height: 16px; border-radius: 8px; overflow: hidden; }
#round div { width: 48px; height: 48px; background-color: #00ff00; }
#turned { position: absolute; left: 24px; top: 24px; width: 24px; height: 24px; overflow: hidden; transform: rotate(45deg); }
#turned div { width: 48px; height: 48px; margin-left: -12px; margin-top: -12px; background-color: #ff0000; }
#outer { position: absolute; left: 40px; top: 0px; width: 24px; height: 20px; border-radius: 10px; overflow: hidden; }
#inner { position: absolute; left: 0px; top: 4px; width: 12px; height: 12px; overflow: hidden; transform: rotate(45deg); }
#inner div { width: 48px; height: 48px; margin-left: -18px; margin-top: -18px; background-color: #0000ff; }
</style>
</head>
<body><div id="round"><div></div></div><div id="turned"><div></div></div><div id="outer"><div id="inner"><div></div></div></div></body>
</rml>)";

// More clip masks than a stencil's values (task scripting 12): 320 rounded
// boxes, 8 x 8 on a 20 x 16 grid (160 x 128), each with larger green
// content; past the 255th mask the stencil is cleared and counted again.
QByteArray manyMasksDocument() {
    QByteArray rml = "<rml><head><style>body { width: 160px; height: 128px; background-color: #000000; }"
                     "div { display: block; } .box { position: absolute; width: 8px; height: 8px; "
                     "border-radius: 4px; overflow: hidden; } .box div { width: 16px; height: 16px; "
                     "margin-left: -4px; margin-top: -4px; background-color: #00ff00; }</style></head><body>";
    for (int i = 0; i < 320; ++i)
        rml += QString("<div class=\"box\" style=\"left: %1px; top: %2px;\"><div></div></div>")
                       .arg(i % 20 * 8).arg(i / 20 * 8).toUtf8();
    return rml + "</body></rml>";
}

// The many boxes' first, the 257th (the stencil cleared before it) and the
// last: corners outside, middles green.
bool manyMasksClipped(const QByteArray &rows, QString &seen) {
    seen.clear();
    bool ok = rows.size() == 160 * 128 * 4;
    for (int box : {0, 256, 319}) {
        const int x = box % 20 * 8, y = box / 20 * 8;
        if (!ok)
            break;
        const auto *p = reinterpret_cast<const unsigned char *>(rows.constData());
        const auto pixel = [&](int px, int py) {
            const unsigned char *q = p + (size_t(py) * 160 + px) * 4;
            return std::array<int, 4>{q[0], q[1], q[2], q[3]};
        };
        const auto c = pixel(x, y), m = pixel(x + 4, y + 4);
        seen += QString("%1: (%2 %3 %4) (%5 %6 %7) ").arg(box).arg(c[0]).arg(c[1]).arg(c[2]).arg(m[0]).arg(m[1]).arg(m[2]);
        ok = ok && c[0] < 40 && c[1] < 40 && c[2] < 40 && m[1] > 215 && m[0] < 40 && m[2] < 40;
    }
    return ok;
}

using Pixel = std::array<int, 4>;

bool looks(const Pixel &pixel, int r, int g, int b) {
    return std::abs(pixel[0] - r) <= 40 && std::abs(pixel[1] - g) <= 40 && std::abs(pixel[2] - b) <= 40
            && pixel[3] >= 215;
}

QString text(const Pixel &pixel) {
    return QString("(%1 %2 %3 %4)").arg(pixel[0]).arg(pixel[1]).arg(pixel[2]).arg(pixel[3]);
}

// A pixel of RGBA8 rows, tightly packed, row 0 first.
Pixel at(const QByteArray &rows, int width, int x, int y) {
    const auto *p = reinterpret_cast<const unsigned char *>(rows.constData()) + (size_t(y) * width + x) * 4;
    return {p[0], p[1], p[2], p[3]};
}

// What the document shows where, the texture's first row its top.
bool laidOut(const QByteArray &rows, int width, int r, int g, int b, QString &seen) {
    const Pixel corner = at(rows, width, 4, 4), right = at(rows, width, 40, 4), low = at(rows, width, 4, 28),
                value = at(rows, width, 60, 28);
    seen = text(corner) + " " + text(right) + " " + text(low) + " " + text(value);
    return looks(corner, 0, 0, 255) && looks(right, 255, 0, 0) && looks(low, 255, 0, 0) && looks(value, r, g, b);
}

struct Sample {
    Rml::String colour = "#00ff00";
    Rml::DataModelHandle handle;
};

bool bind(Ui::Display &display, Sample &sample) {
    if (display.context() == nullptr)
        return false;
    Rml::DataModelConstructor constructor = display.context()->CreateDataModel("sample");
    if (!constructor)
        return false;
    constructor.Bind("colour", &sample.colour);
    sample.handle = constructor.GetModelHandle();
    return true;
}

// Level 0 (or another level) of a GL texture read through a framebuffer.
QByteArray readGl(QOpenGLExtraFunctions *f, unsigned int texture, int level, int width, int height) {
    GLuint framebuffer = 0;
    GLint previous = 0;
    f->glGetIntegerv(GL_FRAMEBUFFER_BINDING, &previous);
    f->glGenFramebuffers(1, &framebuffer);
    f->glBindFramebuffer(GL_FRAMEBUFFER, framebuffer);
    f->glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, level);
    QByteArray rows(width * height * 4, 0);
    f->glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, rows.data());
    f->glBindFramebuffer(GL_FRAMEBUFFER, GLuint(previous));
    f->glDeleteFramebuffers(1, &framebuffer);
    return rows;
}

// Touch on a square (task scripting 07): where a ray meets it, in its
// document's pixels (the texture's left at the mesh's +x, its top at +y; a
// glTF model's square flipped in x), how far along the ray; none off it,
// along its plane or behind the ray.
void checkSquareHits(TokenTest::Suite &test) {
    const QSize size(200, 100);
    QMatrix4x4 msts;
    msts.translate(1.0f, 2.0f, 3.0f);
    msts.scale(2.0f, 1.0f, 1.0f);
    const float origin[3] = {1.5f, 2.25f, 10.0f};
    const float down[3] = {0.0f, 0.0f, -2.0f};
    float distance = 0.0f, x = 0.0f, y = 0.0f;
    const bool hit = Ui::ShapeDisplays::hitSquare(msts, size, origin, down, distance, x, y);
    test.check(hit && std::fabs(distance - 3.5f) < 1e-4f && std::fabs(x - 50.0f) < 1e-3f && std::fabs(y - 25.0f) < 1e-3f,
               QString("a ray meets a square: 50 25 at 3.5 lengths (%1 %2 at %3)").arg(x).arg(y).arg(distance));
    QMatrix4x4 gltf;
    gltf.translate(1.0f, 2.0f, 3.0f);
    gltf.scale(-2.0f, 1.0f, 1.0f);
    const bool flipped = Ui::ShapeDisplays::hitSquare(gltf, size, origin, down, distance, x, y);
    test.check(flipped && std::fabs(x - 150.0f) < 1e-3f && std::fabs(y - 25.0f) < 1e-3f,
               QString("a glTF model's square, flipped in x: 150 25 (%1 %2)").arg(x).arg(y));
    const float off[3] = {3.5f, 2.25f, 10.0f};
    const float along[3] = {1.0f, 0.0f, 0.0f};
    const float away[3] = {0.0f, 0.0f, 1.0f};
    test.check(!Ui::ShapeDisplays::hitSquare(msts, size, off, down, distance, x, y)
                       && !Ui::ShapeDisplays::hitSquare(msts, size, origin, along, distance, x, y)
                       && !Ui::ShapeDisplays::hitSquare(msts, size, origin, away, distance, x, y),
               "none off the square, along its plane, or behind the ray");
}

// An Eng display's values (task scripting 07): its car's in a driven
// train's frame, or a heard one's; none for another train or car.
void checkEngValues(TokenTest::Suite &test) {
    Sim::SimulationFrame frame;
    frame.driven = {3};
    auto driven = std::make_shared<Sim::DrivenFrame>();
    driven->train = 3;
    driven->values.resize(2);
    driven->values[1].insert("speed", 12.5);
    driven->values[1].insert("pantograph1", true);
    driven->values[1].insert("mode", QString("drive"));
    frame.drivenValues = {driven};
    Sim::HeardFrame heard;
    heard.train = 5;
    heard.values.resize(1);
    heard.values[0].insert("speed", 3.0);
    frame.heard = {heard};
    const QVariantHash own = Ui::RouteDisplays::engValues(&frame, 3, 1);
    test.check(own.size() == 3 && own.value("speed").typeId() == QMetaType::Double
                       && own.value("speed").toDouble() == 12.5 && own.value("pantograph1").typeId() == QMetaType::Bool
                       && own.value("mode").toString() == "drive",
               "a cab display's values: its car's in a driven train's frame, by kind");
    // The train's speed and distance from the frame, as the HUD's.
    frame.trains.resize(4);
    frame.trains[3].state.speed = -15.0f;
    frame.trains[3].state.travelled = 1234.5;
    const QVariantHash moving = Ui::RouteDisplays::engValues(&frame, 3, 1);
    test.check(moving.value("speed").toDouble() == 15.0 && moving.value("distance").toDouble() == 1234.5
                       && moving.value("pantograph1").toBool(),
               "and its train's speed (either way) and distance from the frame");
    // Its car's latitude and longitude through the route's projection
    // (MSTS's default, IGH), from its front's place on the track.
    frame.trains[3].fronts.resize(2);
    // PRUDNIK's tile, the editor's convention (z minus MSTS's).
    frame.trains[3].fronts[1].tileX = -5417;
    frame.trains[3].fronts[1].tileZ = -14865;
    std::unique_ptr<GeoWorldCoordinateConverter> converter(GeoWorldCoordinateConverter::Create(GeoProjectionType::InterruptedGoodeHomolosine, nullptr));
    QVariantHash placed;
    {
        const QScopedValueRollback<GeoWorldCoordinateConverter *> route(Game::GeoCoordConverter, converter.get());
        placed = Ui::RouteDisplays::engValues(&frame, 3, 1);
    }
    double latitude = 0.0, longitude = 0.0;
    OsmMapLayer::toLatLon(converter.get(), -5417, -14865, 0.0, 0.0, latitude, longitude);

    test.check(converter != nullptr && placed.contains("latitude") && std::abs(placed.value("latitude").toDouble() - latitude) < 1e-9
                       && std::abs(placed.value("longitude").toDouble() - longitude) < 1e-9 && latitude > 30.0
                       && latitude < 70.0 && !moving.contains("latitude"),
               QString("and its car's latitude and longitude by the route's projection (%1 %2, expected %3 %4); none "
                       "without one").arg(placed.value("latitude").toDouble()).arg(placed.value("longitude").toDouble())
                       .arg(latitude).arg(longitude));
    test.check(Ui::RouteDisplays::engValues(&frame, 5, 0).value("speed").toDouble() == 3.0,
               "and in a heard train's");
    QStringList trainOnly = Ui::RouteDisplays::engValues(&frame, 3, 0).keys();
    trainOnly.sort();
    test.check(trainOnly == QStringList({"distance", "speed"}) && Ui::RouteDisplays::engValues(&frame, 3, 2).isEmpty()
                       && Ui::RouteDisplays::engValues(&frame, 4, 0).isEmpty()
                       && Ui::RouteDisplays::engValues(nullptr, 3, 1).isEmpty(),
               "a car publishing nothing: its train's speed and distance only; none for a car or train not in "
               "the frame, or without a frame");
}

// A cab display's power (task scripting 08): its vehicle's value by name
// (a flag, a number, text), -2 a name it has not, -1 a vehicle without
// values.
void checkPowerValues(TokenTest::Suite &test) {
    Sim::SimulationFrame frame;
    frame.driven = {3};
    auto driven = std::make_shared<Sim::DrivenFrame>();
    driven->train = 3;
    driven->values.resize(2);
    driven->values[1].insert("cabPower", true);
    driven->values[1].insert("converter", false);
    driven->values[1].insert("lineVoltage", 3000.0);
    driven->values[1].insert("mode", QString());
    frame.drivenValues = {driven};
    const auto power = [&](int car, const char *name) { return Ui::RouteDisplays::powerOf(&frame, 3, car, name); };
    test.check(power(1, "cabPower") == 1 && power(1, "converter") == 0 && power(1, "lineVoltage") == 1
                       && power(1, "mode") == 0 && power(1, "battery") == -2 && power(0, "cabPower") == -1
                       && Ui::RouteDisplays::powerOf(nullptr, 3, 1, "cabPower") == -1
                       && QString(Ui::RouteDisplays::DefaultPower) == "cabPower",
               "a cab display's power: its vehicle's value (a flag, a number, text), a name it has not -2, a "
               "vehicle without values -1; cabPower by default");
}

// The device's start in its document (task scripting 08): its steps and
// lines shown in their times, a preset's content, maker and text, a
// progress bar filling over its step, the app at the end; TSRE's template
// kept over a document's own of its name.
void checkDeviceStart(TokenTest::Suite &test, const QString &presetPath, const QString &impostorPath) {
    Ui::Display display(64, 32);
    Rml::DataModelConstructor constructor = display.context() != nullptr
            ? display.context()->CreateDataModel("display") : Rml::DataModelConstructor();
    const bool loaded = constructor && display.load(presetPath);
    Rml::ElementDocument *document = display.document();
    test.check(loaded && document != nullptr, "a device document on TSRE's template loads");
    if (!loaded || document == nullptr)
        return;
    // Its devicestate events, counted.
    struct States final : Rml::EventListener {
        QStringList seen;
        void ProcessEvent(Rml::Event &event) override {
            seen << QString::fromStdString(event.GetParameter<Rml::String>("state", ""));
        }
    } states;
    document->AddEventListener("devicestate", &states);
    Ui::DeviceStart start;
    start.read(document);
    Rml::Element *splash = document->GetElementById("splash");
    Rml::Element *device = document->GetElementById("tsre-device");
    const double scale = start.scale();
    test.check(device != nullptr && std::abs(scale - device->GetAttribute<double>("timescale", 1.0)) < 1e-9
                       && scale > 0.0 && std::abs(start.length() - 10.0 * scale) < 1e-9,
               QString("the template's timescale %1, the start's length %2 s").arg(scale).arg(start.length()));
    Rml::ElementList makers, texts, bars;
    if (splash != nullptr) {
        splash->GetElementsByClassName(makers, "tsre-maker");
        splash->GetElementsByClassName(texts, "tsre-text");
        splash->GetElementsByTagName(bars, "progress");
    }
    test.check(splash != nullptr && splash->IsClassSet("tsre-linux") && makers.size() == 1
                       && makers[0]->GetInnerRML() == "PESA" && texts.size() == 1
                       && texts[0]->GetInnerRML() == "Loading" && bars.size() == 1,
               "a step's preset: the template's content and class, its maker and text");
    const auto shown = [&](const char *id) {
        // Hidden: display none (its style's display otherwise).
        Rml::Element *e = document->GetElementById(id);
        const Rml::Property *display = e != nullptr ? e->GetLocalProperty("display") : nullptr;
        return e != nullptr && (display == nullptr || display->ToString() != "none");
    };
    const auto value = [&]() { return bars.empty() ? -1.0f : bars[0]->GetAttribute<float>("value", -1.0f); };
    const bool readyEarly = start.apply(true, 1.0 * scale);
    const bool before = !shown("splash") && !shown("app") && document->IsClassSet("tsre-starting");
    start.apply(true, 3.0 * scale);
    const bool splashOnly = shown("splash") && !shown("line") && !shown("cursor") && shown("early")
            && std::abs(value() - 0.25f) < 0.01f;
    start.apply(true, 5.0 * scale);
    // A line with only `until` goes then (it was never hidden).
    const bool line = shown("splash") && shown("line") && !shown("early") && std::abs(value() - 0.75f) < 0.01f;
    start.apply(true, 6.5 * scale);
    const bool cursor = !shown("splash") && shown("cursor") && !shown("app");
    const bool ready = start.apply(true, 10.0 * scale);
    const bool app = shown("app") && !shown("cursor") && document->IsClassSet("tsre-ready");
    const bool off = !start.apply(false, 0.0) && !shown("app") && !shown("splash") && document->IsClassSet("tsre-off");
    test.check(!readyEarly && before && splashOnly && line && cursor && ready && app && off,
               QString("its steps in their times, a line in its own (one with only until too), the progress bar over its step, the app at the "
                       "end, off neither: %1 %2 %3 %4 %5 %6 %7").arg(before).arg(splashOnly).arg(line).arg(cursor)
                       .arg(ready && app).arg(off).arg(value()));
    test.check(states.seen == QStringList({"starting", "ready", "off"}),
               "its app told each change of its state (devicestate): " + states.seen.join(' '));
    document->RemoveEventListener("devicestate", &states);
    start.apply(true, 0.2);
    const bool blinkOff = !document->IsClassSet("tsre-blink");
    start.apply(true, 0.7);
    test.check(blinkOff && document->IsClassSet("tsre-blink"), "a cursor's blink: tsre-blink the second half of a second");

    Ui::Display other(64, 32);
    const bool impostor = other.load(impostorPath);
    Rml::ElementDocument *own = other.document();
    test.check(impostor && own != nullptr && own->GetElementById("impostor") == nullptr
                       && own->GetElementById("tsre-device") != nullptr && own->GetElementById("app") != nullptr,
               "a document's own template named tsre-device refused: TSRE's used");
}

// The device template's hidden game (tsre-device.lua; the user, 2026-12-01:
// an easter egg testing a cab screen's touch): a tap on the screen while the
// device starts opens it over the screen, a 9 x 9 field; a tap on a cell
// opens cells; its close button gives the app back; five taps in the
// screen's top-left corner open it again once the device runs, four do not;
// the power off closes it.
void checkDeviceGame(TokenTest::Suite &test, const QString &gamePath) {
    Ui::Display display(320, 200);
    Rml::DataModelConstructor constructor = display.context() != nullptr
            ? display.context()->CreateDataModel("display") : Rml::DataModelConstructor();
    const bool loaded = constructor && display.load(gamePath);
    Rml::ElementDocument *document = display.document();
    Rml::Context *context = display.context();
    test.check(loaded && document != nullptr, "a device document for the template's game loads");
    if (!loaded || document == nullptr)
        return;
    Ui::DeviceStart start;
    start.read(document);
    const auto tapAt = [&](float x, float y) {
        context->Update();
        context->ProcessMouseMove(int(x), int(y), 0);
        context->ProcessMouseButtonDown(0, 0);
        context->ProcessMouseButtonUp(0, 0);
        context->Update();
    };
    // An element's middle (none: off the screen).
    const auto tap = [&](Rml::Element *e) {
        if (e == nullptr)
            return tapAt(-10.0f, -10.0f);
        const Rml::Vector2f at = e->GetAbsoluteOffset(Rml::BoxArea::Border);
        const Rml::Vector2f size = e->GetBox().GetSize(Rml::BoxArea::Border);
        tapAt(at.x + size.x / 2.0f, at.y + size.y / 2.0f);
    };
    const auto opened = [&]() {
        Rml::Element *game = document->GetElementById("tsre-game");
        return game != nullptr && game->IsClassSet("open");
    };
    const auto cells = [&]() {
        Rml::Element *grid = document->GetElementById("tsre-game-grid");
        return grid != nullptr ? grid->GetNumChildren() : 0;
    };
    const auto openCells = [&]() {
        Rml::ElementList open;
        document->GetElementsByClassName(open, "open");
        return int(open.size()) - (opened() ? 1 : 0);
    };
    const auto byClass = [&](const char *name) -> Rml::Element * {
        Rml::ElementList found;
        document->GetElementsByClassName(found, name);
        return found.empty() ? nullptr : found[0];
    };
    start.apply(true, 0.5 * start.scale());
    tapAt(160.0f, 100.0f);
    const bool fromStart = opened() && cells() == 81;
    tap(document->GetElementById("tsre-game-c41"));
    const int dug = openCells();
    tap(byClass("tsre-game-close"));
    const bool closed = !opened() && cells() == 0;
    test.check(document->IsClassSet("tsre-starting") && fromStart && dug > 0 && closed,
               QString("the hidden game: a tap on the starting device opens it (%1), a tap on a cell opens %2 cells, "
                       "its close button closes it (%3)").arg(fromStart).arg(dug).arg(closed));
    start.apply(true, 20.0 * start.scale());
    for (int i = 0; i < 4; ++i)
        tapAt(4.0f + float(i), 6.0f);
    const bool fourNot = !opened();
    tapAt(10.0f, 10.0f);
    const bool five = opened() && cells() == 81;
    start.apply(false, 0.0);
    test.check(document->IsClassSet("tsre-off") && fourNot && five && !opened(),
               QString("the hidden game once the device runs: four taps in the corner do not open it (%1), five do "
                       "(%2), the power off closes it").arg(fourNot).arg(five));
}

// A view surface's pictures with OpenGL (task scripting 11): a renderer's
// texture in a document's picture (view:rear), a document showing its car's
// camera (shown when seen, due again on a new picture), a mirror's
// placeholder drawn and freed.
void checkViewsOpenGl(TokenTest::Suite &test, QOpenGLExtraFunctions *f, const QString &viewPath) {
    OpenGL3Renderer renderer;
    // A renderer's texture: 4 x 4, red.
    GLuint red = 0;
    f->glGenTextures(1, &red);
    f->glBindTexture(GL_TEXTURE_2D, red);
    const std::vector<unsigned char> pixels(4 * 4 * 4, 0);
    std::vector<unsigned char> filled = pixels;
    for (size_t i = 0; i < filled.size(); i += 4) {
        filled[i] = 255;
        filled[i + 3] = 255;
    }
    f->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4, 4, 0, GL_RGBA, GL_UNSIGNED_BYTE, filled.data());
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    f->glBindTexture(GL_TEXTURE_2D, 0);
    {
        Ui::Display display(64, 32);
        display.setViews([red](const QString &name) { return name == "rear" ? unsigned(red) : 0u; });
        const bool loaded = display.load(viewPath);
        display.update();
        const unsigned int texture = display.draw(renderer);
        const QByteArray rows = texture != 0 ? readGl(f, texture, 0, 64, 32) : QByteArray();
        test.check(loaded && texture != 0 && looks(at(rows, 64, 8, 16), 255, 0, 0)
                           && looks(at(rows, 64, 48, 16), 0, 0, 0) && display.viewNames() == QStringList{"rear"},
                   "OpenGL: a picture of a camera's view (view:rear) drawn with the renderer's texture: "
                           + (rows.isEmpty() ? QString("none") : text(at(rows, 64, 8, 16)) + " "
                                                                         + text(at(rows, 64, 48, 16))));
        display.release(renderer);
    }
    {
        // A car's document showing its car's camera: found by its owner in
        // the registry, marked shown when the document is seen, drawn again
        // when the camera has a new picture.
        Ui::ViewSurfaces surfaces;
        ShapeDisplays::Display block;
        block.kind = ShapeDisplays::Display::Kind::Camera;
        block.name = "rear";
        std::shared_ptr<Ui::ViewSurface> camera = surfaces.make(block, {4, 1, -1, nullptr});
        camera->texture = red;
        Ui::DisplayDocument document(viewPath, QSize(64, 32), 0.0f, ShapeDisplays::Display::Input::Car);
        document.setViewOwner({4, 1, -1, nullptr});
        document.setViewSurfaces(&surfaces);
        document.draw(renderer, QDateTime(QDate(2026, 11, 30), QTime(12, 0)), Ui::DisplayDocument::Data());
        const QByteArray rows = document.texture() != 0 ? readGl(f, document.texture(), 0, 64, 32) : QByteArray();
        document.see(7, 2.0f);
        const bool shown = camera->shownFrame == 7;
        const bool quiet = !document.due();
        ++camera->version;
        const bool again = document.due() && document.waiting() >= 0;
        test.check(!rows.isEmpty() && looks(at(rows, 64, 8, 16), 255, 0, 0) && shown && quiet && again,
                   QString("OpenGL: a car's document shows its car's camera (its owner's), marks it shown when seen "
                           "(%1), is not due until the camera's next picture (%2, %3)")
                           .arg(shown).arg(quiet).arg(again));
        document.release(renderer);
    }
    {
        // No placeholder unless asked for (the user 2026-12-01): a mirror's
        // texture none until the renderer's view.
        Ui::ViewSurfaces surfaces;
        ShapeDisplays::Display block;
        block.kind = ShapeDisplays::Display::Kind::Mirror;
        block.name = "left";
        block.size[0] = 0.2f;
        block.size[1] = 0.3f;
        Ui::ViewSurfaces::forceMode(Ui::ViewSurfaces::Mode::Views);
        std::shared_ptr<Ui::ViewSurface> mirror = surfaces.make(block, {});
        surfaces.prepare(renderer);
        test.check(mirror->texture == 0 && !mirror->placeholder && mirror->version == 0,
                   QString("a mirror shows no placeholder by default (texture %1)").arg(mirror->texture));
        mirror.reset();
        surfaces.prepare(renderer);
        Ui::ViewSurfaces::forceMode(std::nullopt);
    }
    {
        // A mirror's placeholder (TSRE_VIEW_SURFACES=placeholder): drawn once
        // at its size (256 pixels along the glass's longer side), its colour
        // bars at the top left, its grey ramp's white at the bottom right;
        // freed when no one holds it.
        Ui::ViewSurfaces surfaces;
        ShapeDisplays::Display block;
        block.kind = ShapeDisplays::Display::Kind::Mirror;
        block.name = "left";
        block.size[0] = 0.2f;
        block.size[1] = 0.3f;
        Ui::ViewSurfaces::forceMode(Ui::ViewSurfaces::Mode::Placeholders);
        std::shared_ptr<Ui::ViewSurface> mirror = surfaces.make(block, {});
        surfaces.prepare(renderer);
        const unsigned int texture = mirror->texture;
        const QSize size = mirror->size;
        const QByteArray rows = texture != 0 ? readGl(f, texture, 0, size.width(), size.height()) : QByteArray();
        const bool drawn = !rows.isEmpty() && mirror->placeholder && mirror->version == 1
                && looks(at(rows, size.width(), 2, 2), 192, 192, 192)
                && looks(at(rows, size.width(), size.width() - 3, size.height() - 3), 255, 255, 255);
        surfaces.prepare(renderer);
        const bool once = mirror->version == 1;
        mirror.reset();
        surfaces.prepare(renderer);
        Ui::ViewSurfaces::forceMode(std::nullopt);
        test.check(size == QSize(171, 256) && drawn && once && surfaces.count() == 0 && !f->glIsTexture(texture),
                   QString("OpenGL: a mirror's placeholder drawn once at its size (%1x%2), freed with its surface: "
                           "%3 %4")
                           .arg(size.width()).arg(size.height())
                           .arg(rows.isEmpty() ? QString("none") : text(at(rows, size.width(), 2, 2)))
                           .arg(rows.isEmpty() ? QString() : text(at(rows, size.width(), size.width() - 3,
                                                                    size.height() - 3))));
    }
    f->glDeleteTextures(1, &red);
}

// An unlit square, half side h, across `axis` at `along` on it, its centre at
// (a, b) on the other two axes in their order (x, y, z without `axis`).
std::unique_ptr<OglObj> viewMarker(int axis, float along, float a, float b, float h, const float *colour) {
    const int first = axis == 0 ? 1 : 0, second = axis == 2 ? 1 : 2;
    const float offsets[4][2] = {{-h, -h}, {h, -h}, {h, h}, {-h, h}};
    std::vector<float> vertices;
    for (int index : {0, 1, 2, 0, 2, 3}) {
        float p[3];
        p[axis] = along;
        p[first] = a + offsets[index][0];
        p[second] = b + offsets[index][1];
        vertices.insert(vertices.end(), p, p + 3);
    }
    auto object = std::make_unique<OglObj>();
    object->setMaterial(colour[0], colour[1], colour[2]);
    object->init(vertices.data(), int(vertices.size()), RenderItem::V, GL_TRIANGLES);
    return object;
}

// The renderer's views (renderer task 53): a camera's and a mirror's request
// drawn into textures (drawViews), each marker at the texel its request's own
// matrices put it (its first row the view's top, its left the view's left; a
// mirror's picture flipped as its projection is).
void checkViewDrawingOpenGl(TokenTest::Suite &test, QOpenGLExtraFunctions *f) {
    GLUU *gluu = GLUU::get();
    gluu->initShader();
    gluu->currentShader = gluu->shaders["StandardFog"];
    QScopedValueRollback<float> fog(gluu->fogDensity, 0.0f);
    QScopedValueRollback<int> shadows(Game::shadowsEnabled, 0);
    gluu->currentShader->bind();
    const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    std::copy(black, black + 4, gluu->skyColor);
    const float red[3] = {1, 0, 0}, green[3] = {0, 1, 0}, blue[3] = {0, 0, 1};
    // The camera at (0, 1, 0) looking along +x, up +y (its right +z): red
    // above ahead, green to its right, blue to its left.
    QMatrix4x4 pose;
    pose.translate(0.0f, 1.0f, 0.0f);
    pose.rotate(90.0f, 0.0f, 1.0f, 0.0f);
    ViewRequest camera;
    Ui::ViewSurfaces::cameraMatrices(pose, 60.0f, 4.0f / 3.0f, 300.0f, camera);
    camera.width = 64;
    camera.height = 48;
    // The mirror: glass 2 x 1 m at (0, 1, 0) facing +z (its texture's left at
    // -x), the eye 3 m in front; red up and to the eye's right in front of
    // it, green low on its left, blue in the middle far off.
    QMatrix4x4 glass;
    glass.translate(0.0f, 1.0f, 0.0f);
    glass.scale(-2.0f, 1.0f, 1.0f);
    const float eye[3] = {0.3f, 1.2f, 3.0f};
    ViewRequest mirror;
    const bool made = Ui::ViewSurfaces::mirrorMatrices(glass, eye, 200.0f, mirror);
    mirror.width = 64;
    mirror.height = 32;
    struct Marker {
        QVector3D centre;
        int axis;
        const float *colour;
    };
    const std::vector<Marker> cameraMarkers = {{{10.0f, 3.0f, 0.0f}, 0, red}, {{10.0f, 1.0f, 2.5f}, 0, green},
                                               {{10.0f, 1.0f, -2.5f}, 0, blue}};
    const std::vector<Marker> mirrorMarkers = {{{1.2f, 1.5f, 6.0f}, 2, red}, {{-1.0f, 0.7f, 5.0f}, 2, green},
                                               {{0.0f, 1.0f, 30.0f}, 2, blue}};
    std::vector<std::unique_ptr<OglObj>> objects;
    for (const auto *markers : {&cameraMarkers, &mirrorMarkers})
        for (const Marker &m : *markers) {
            const float along = m.axis == 0 ? m.centre.x() : m.centre.z();
            const float a = m.axis == 0 ? m.centre.y() : m.centre.x();
            const float b = m.axis == 0 ? m.centre.z() : m.centre.y();
            objects.push_back(viewMarker(m.axis, along, a, b, m.axis == 0 ? 0.6f : 0.15f * (1.0f + m.centre.z() / 10.0f),
                                         m.colour));
        }
    OpenGL3Renderer renderer;
    renderer.resetFrame();
    renderer.setViewPosition(eye);
    Mat4::identity(renderer.transform());
    for (auto &object : objects)
        object->pushRenderItem(renderer);
    Renderer::ViewLimits limits;
    limits.maxDistance = 1000.0f;
    std::vector<ViewRequest> requests = {camera, mirror};
    renderer.drawViews(requests, limits);
    // Where a marker must be: its centre through the request's matrices.
    const auto texel = [](const ViewRequest &r, const QVector3D &p, int &x, int &y) {
        QMatrix4x4 view, projection;
        std::copy(r.view, r.view + 16, view.data());
        std::copy(r.projection, r.projection + 16, projection.data());
        const QVector4D clip = projection * view * QVector4D(p, 1.0f);
        x = std::clamp(int((clip.x() / clip.w() + 1.0f) * 0.5f * r.width), 0, r.width - 1);
        y = std::clamp(int((1.0f - clip.y() / clip.w()) * 0.5f * r.height), 0, r.height - 1);
    };
    for (size_t k = 0; k < requests.size(); ++k) {
        const ViewRequest &r = requests[k];
        const std::vector<Marker> &markers = k == 0 ? cameraMarkers : mirrorMarkers;
        const QByteArray rows = r.drawn && r.texture != 0 ? readGl(f, r.texture, 0, r.width, r.height) : QByteArray();
        bool ok = !rows.isEmpty() && (k == 0 || made);
        QString seen;
        for (const Marker &m : markers) {
            int x = 0, y = 0;
            texel(r, m.centre, x, y);
            const Pixel p = rows.isEmpty() ? Pixel{} : at(rows, r.width, x, y);
            ok = ok && looks(p, int(m.colour[0] * 255), int(m.colour[1] * 255), int(m.colour[2] * 255));
            seen += QString(" at %1,%2 %3").arg(x).arg(y).arg(text(p));
        }
        test.check(ok, QString("OpenGL: a %1's view drawn into its texture, each marker where its matrices put it "
                               "(its top row first, its left left%2):%3")
                               .arg(k == 0 ? "camera" : "mirror").arg(k == 0 ? "" : ", mirrored").arg(seen));
        renderer.releaseUiTexture(r.texture);
    }
    objects.clear();
}

// A document's Lua reads its data model as `display` (the review of task
// maszyna 08): the train's stops and cars, its car, its values, its
// parameters, its device, the clock.
void checkLuaData(TokenTest::Suite &test, QOpenGLExtraFunctions *f, const QString &luaDataPath) {
    OpenGL3Renderer renderer;
    Ui::DisplayDocument document(luaDataPath, QSize(64, 32), 0.0f, ShapeDisplays::Display::Input::Eng);
    Ui::DisplayDocument::Data data;
    data.train.fields[TrainFields::Number] = "61120";
    data.train.stops = {{"Beta", "2", "", "10:00", true}, {"Alpha", "1", "10:10", "", false}};
    data.eng.insert("speed", 12.5);
    data.eng.insert("doors", true);
    data.eng.insert("mode", QString("eco"));
    data.eng.insert("circuitBreaker", QString("closed"));
    data.eng.insert("pantographs", QString("down"));
    Ui::DisplayDocument::Car car;
    car.name = "x|y";
    car.eng = data.eng;
    car.length = 21.5f;
    car.doors = {{1.5f, 1.3f, "left"}};
    car.maxSpeed = 40.0f;
    car.flipped = true;
    data.train.reversed = true;
    data.train.cars = {car};
    data.car = car;
    data.params.insert("tex", "a/b");
    document.draw(renderer, QDateTime(QDate(2026, 11, 30), QTime(12, 5)), data);
    const QByteArray rows = document.texture() != 0 ? readGl(f, document.texture(), 0, 64, 32) : QByteArray();
    test.check(!rows.isEmpty() && looks(at(rows, 64, 32, 16), 0, 255, 0),
               "a document's Lua reads its data as `display` (stops, cars and their values, its car, values, "
               "parameters, device, clock), calls TSRE's document functions (tsre.document; minutes_until "
               "rounding up) and reads published text as on (displays.common: \"closed\" on, \"down\" off): " + (rows.isEmpty() ? QString("none") : text(at(rows, 64, 32, 16))));
    document.release(renderer);
}

// An Eng display's train's book (task explore 09) as its Lua reads it, and
// MaSzyna's table made of it (BookDataDocument).
void checkBookData(TokenTest::Suite &test, QOpenGLExtraFunctions *f, const QString &bookDataPath) {
    OpenGL3Renderer renderer;
    Ui::DisplayDocument document(bookDataPath, QSize(64, 32), 0.0f, ShapeDisplays::Display::Input::Eng);
    auto book = std::make_shared<Sim::RouteBook>();
    book->train = 0;
    // Its rows' references below stay good: room for all.
    book->rows.reserve(8);
    const auto add = [&](Sim::BookRow::Kind kind, const QString &name, double fromStart, double km) -> Sim::BookRow & {
        Sim::BookRow row;
        row.kind = kind;
        row.name = name;
        row.fromStart = fromStart;
        row.km = km;
        row.kmFromPosts = true;
        book->rows.push_back(row);
        return book->rows.back();
    };
    Sim::BookRow &start = add(Sim::BookRow::Train, QString(), 0.0, 10.0);
    start.consist.locos = {QString("SM42 ") + QChar(0x00D7) + "2"};
    start.consist.mass = 204000.0;
    start.consist.length = 70.0;
    start.consist.topSpeed = 30.0f;
    Sim::BookRow &alpha = add(Sim::BookRow::Station, "Alpha", 0.0, 10.0);
    alpha.speed = 80.0f / 3.6f;
    alpha.speedChanges = true;
    alpha.stop = 0;
    alpha.departure = 8 * 3600;
    Sim::BookRow &change = add(Sim::BookRow::Speed, QString(), 500.0, 10.5);
    change.speed = 100.0f / 3.6f;
    change.speedChanges = true;
    Sim::BookRow &gamma = add(Sim::BookRow::Marker, "podg Gamma", 1200.0, 11.2);
    gamma.speed = change.speed;
    gamma.passing = 8 * 3600 + 95;
    gamma.estimated = true;
    Sim::BookRow &beta = add(Sim::BookRow::Stop, "Beta", 2000.0, 12.0);
    beta.speed = change.speed;
    beta.stop = 1;
    beta.arrival = 8 * 3600 + 300;
    beta.departure = 8 * 3600 + 330;
    Sim::BookRow &cut = add(Sim::BookRow::Train, QString(), 2000.0, 12.0);
    cut.consist = start.consist;
    cut.consist.mass = 144000.0;
    cut.consist.length = 30.0;
    Ui::DisplayDocument::Data data;
    data.train.fields[TrainFields::Number] = "TEST 1";
    data.train.stops = {{"Alpha", "1", "", "08:00", true}, {"Beta", "2", "08:05", "08:05", false}};
    data.train.stops[1].km = 12.0;
    data.train.stops[1].kmText = "12.000";
    data.train.stops[1].speed = change.speed;
    data.train.stops[1].speedText = "100";
    data.train.book = book;
    data.train.bookAt = 1500.0;
    document.draw(renderer, QDateTime(QDate(2026, 12, 7), QTime(8, 3)), data);
    const QByteArray rows = document.texture() != 0 ? readGl(f, document.texture(), 0, 64, 32) : QByteArray();
    test.check(!rows.isEmpty() && looks(at(rows, 64, 32, 16), 0, 255, 0),
               "an Eng display's train's book in its Lua (`display.train.book`: rows, km, line speeds, times with "
               "their halves, passed, the traction) and the stops' km; MaSzyna's table of its points (the line "
               "speed's changes in the Km and V columns, a taller row, the traction black where it changes, "
               "running times in halves): " + (rows.isEmpty() ? QString("none") : text(at(rows, 64, 32, 16))));
    document.release(renderer);
}

void checkOpenGl(TokenTest::Suite &test, const QString &path, const QString &extraPath, const QString &trainPath,
                 const QString &functionsPath, const QString &picturePath, const QString &carPath,
                 const QString &engPath, const QString &devicePath, const QString &keysPath,
                 const QString &viewPath, const QString &luaDataPath, const QString &bookDataPath) {
    QOpenGLContext context;
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CompatibilityProfile);
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create()) {
        test.check(false, "OpenGL: an offscreen context");
        return;
    }
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface)) {
        test.check(false, "OpenGL: an offscreen context");
        return;
    }
    QOpenGLExtraFunctions *f = context.extraFunctions();
    checkViewsOpenGl(test, f, viewPath);
    checkViewDrawingOpenGl(test, f);
    checkLuaData(test, f, luaDataPath);
    checkBookData(test, f, bookDataPath);
    {
        OpenGL3Renderer renderer;
        Ui::Display display(64, 32);
        Sample sample;
        const bool loaded = bind(display, sample) && display.load(path);
        display.update();
        const unsigned int texture = display.draw(renderer);
        QString seen;
        const bool first = texture != 0 && laidOut(readGl(f, texture, 0, 64, 32), 64, 0, 255, 0, seen);
        test.check(loaded && first, "OpenGL: the document drawn into a texture, its top row first: " + seen);

        // Its mipmaps: level 1 blue at its top left, red to the right.
        const QByteArray half = readGl(f, texture, 1, 32, 16);
        test.check(texture != 0 && looks(at(half, 32, 2, 2), 0, 0, 255) && looks(at(half, 32, 20, 2), 255, 0, 0),
                   "OpenGL: its mipmaps made: " + text(at(half, 32, 2, 2)) + " " + text(at(half, 32, 20, 2)));

        sample.colour = "#ffff00";
        sample.handle.DirtyVariable("colour");
        display.update();
        const unsigned int again = display.draw(renderer);
        const bool changed = again == texture && laidOut(readGl(f, texture, 0, 64, 32), 64, 255, 255, 0, seen);
        test.check(changed, "OpenGL: a bound colour changed, drawn again into the same texture: " + seen);
        // Its bottom row first (a texture an .e3d model takes, task scripting
        // 07): the blue corner in the last rows.
        display.setBottomRowFirst(true);
        display.update();
        display.draw(renderer);
        const QByteArray flippedRows = readGl(f, texture, 0, 64, 32);
        test.check(looks(at(flippedRows, 64, 4, 27), 0, 0, 255) && looks(at(flippedRows, 64, 4, 4), 255, 0, 0)
                           && looks(at(flippedRows, 64, 60, 3), 255, 255, 0),
                   "OpenGL: drawn bottom row first: " + text(at(flippedRows, 64, 4, 27)) + " "
                           + text(at(flippedRows, 64, 4, 4)) + " " + text(at(flippedRows, 64, 60, 3)));
        display.release(renderer);
        test.check(display.texture() == 0 && !f->glIsTexture(texture), "OpenGL: the texture freed");
    }
    {
        // A board's rows: `row.extra.<key>`, a key a train has not empty.
        OpenGL3Renderer renderer;
        Ui::DisplayDocument document(extraPath, QSize(64, 32), 0.0f, ::ShapeDisplays::Display::Input::Station);
        Ui::DisplayDocument::Data data;
        data.departures.resize(1);
        data.departures[0].extra.insert("colour", "#0000ff");
        const QDateTime now(QDate(2026, 11, 1), QTime(12, 0));
        document.draw(renderer, now, data);
        QString seen;
        const bool missing = document.texture() != 0
                && laidOut(readGl(f, document.texture(), 0, 64, 32), 64, 0, 255, 0, seen);
        data.departures[0].extra.insert("other", "x");
        document.draw(renderer, now, data);
        QString seenAgain;
        const bool set = document.texture() != 0
                && laidOut(readGl(f, document.texture(), 0, 64, 32), 64, 255, 0, 255, seenAgain);
        test.check(missing && set, "OpenGL: a row's train's extras by key (row.extra.colour), a key it has not empty: "
                                           + seen + " | " + seenAgain);
        document.release(renderer);
    }
    {
        // Out of sight a while (RouteDisplays::frame, displayKeepUnseen):
        // its texture freed, its document still loaded and due at once,
        // drawn into a new texture as before. Not seen yet: never out of
        // sight.
        OpenGL3Renderer renderer;
        Ui::DisplayDocument document(extraPath, QSize(64, 32), 0.0f, ::ShapeDisplays::Display::Input::Station);
        Ui::DisplayDocument::Data data;
        data.departures.resize(1);
        data.departures[0].extra.insert("colour", "#0000ff");
        const QDateTime now(QDate(2026, 11, 1), QTime(12, 0));
        const bool unseen = !document.unseenFor(0);
        document.see(1, 10.0f);
        document.draw(renderer, now, data);
        const unsigned int first = document.texture();
        QThread::msleep(30);
        const bool aWhile = document.unseenFor(20) && !document.unseenFor(10000);
        document.see(2, 10.0f);
        const bool seenAgain = !document.unseenFor(20);
        document.release(renderer);
        const bool freed = document.texture() == 0 && !f->glIsTexture(first) && !document.unloaded()
                && document.due();
        document.draw(renderer, now, data);
        QString seen;
        const bool drawn = document.texture() != 0 && !document.due()
                && laidOut(readGl(f, document.texture(), 0, 64, 32), 64, 0, 255, 0, seen);
        test.check(first != 0 && unseen && aWhile && seenAgain && freed && drawn,
                   QString("OpenGL: a document out of sight: its texture freed, the document kept, drawn again "
                           "(%1 %2 %3 %4 %5): ").arg(unseen).arg(aWhile).arg(seenAgain).arg(freed).arg(drawn) + seen);
        document.release(renderer);
    }
    {
        // A car's display (Train): its train's data, a field, its stops.
        OpenGL3Renderer renderer;
        Ui::DisplayDocument document(trainPath, QSize(64, 32), 0.0f, ::ShapeDisplays::Display::Input::Train);
        Ui::DisplayDocument::Data data;
        data.train.next = "Alpha";
        data.train.fields[TrainFields::Operator] = "#0000ff";
        data.train.stops = {{"Beta", "2", "", "10:00", true}, {"Alpha", "1", "10:10", "", false}};
        const QDateTime now(QDate(2026, 11, 1), QTime(12, 0));
        document.draw(renderer, now, data);
        QString seen, seenAgain;
        const bool at = document.texture() != 0 && laidOut(readGl(f, document.texture(), 0, 64, 32), 64, 0, 255, 0, seen);
        data.train.next = "Beta";
        document.draw(renderer, now, data);
        const bool on = document.texture() != 0
                && laidOut(readGl(f, document.texture(), 0, 64, 32), 64, 255, 0, 255, seenAgain);
        test.check(at && on, "OpenGL: a car's display draws its train (train.operator, train.next, train.stops): "
                                     + seen + " | " + seenAgain);
        document.release(renderer);
    }
    {
        // A car's own display (Car, task scripting 03): its car's number
        // and tags, its train's cars, its own among them; a car fewer, the
        // bound colour magenta.
        OpenGL3Renderer renderer;
        Ui::DisplayDocument document(carPath, QSize(64, 32), 0.0f, ::ShapeDisplays::Display::Input::Car);
        Ui::DisplayDocument::Data data;
        data.train.cars = {{0, "", "", "engine", "E1"}, {1, "7", "B bike", "carriage", "W1"},
                           {2, "8", "WR", "carriage", "W2"}};
        // Its length and doors (task maszyna 08), its train reversed.
        data.train.cars[1].length = 21.5f;
        data.train.cars[1].doors = {{1.5f, 1.3f, "left"}, {20.0f, 1.3f, "right"}};
        data.train.cars[1].maxSpeed = 40.0f;
        data.train.cars[1].flipped = true;
        data.train.reversed = true;
        data.car = data.train.cars[1];
        const QDateTime now(QDate(2026, 11, 1), QTime(12, 0));
        document.draw(renderer, now, data);
        QString seen, seenAgain;
        const bool own = document.texture() != 0 && laidOut(readGl(f, document.texture(), 0, 64, 32), 64, 0, 255, 0, seen);
        data.train.cars.removeLast();
        document.draw(renderer, now, data);
        const bool fewer = document.texture() != 0
                && laidOut(readGl(f, document.texture(), 0, 64, 32), 64, 255, 0, 255, seenAgain);
        test.check(own && fewer, "OpenGL: a car's own display draws its car and its train's cars (car.number, "
                                 "car.tags | has, train.cars[car.index], a car's length, doors, "
                                 "top speed and facing, train.reversed): " + seen + " | " + seenAgain);
        document.release(renderer);
    }
    {
        // A cab's display (Eng, task scripting 07): its car and its
        // vehicle's values by name, as a number, a flag and text; a name it
        // has not 0; slower, the bound colour magenta.
        OpenGL3Renderer renderer;
        Ui::DisplayDocument document(engPath, QSize(64, 32), 0.0f, ::ShapeDisplays::Display::Input::Eng);
        Ui::DisplayDocument::Data data;
        data.car = {0, "7", "", "engine", "E1"};
        data.eng.insert("speed", 12.5);
        data.eng.insert("pantograph1", true);
        data.eng.insert("mode", QString("drive"));
        data.params.insert("tex", "./a/b");
        // Its train's other cars' values (train.cars[i].eng).
        data.train.cars.resize(2);
        data.train.cars[1].eng.insert("brakeCylinder", 150000.0);
        const QDateTime now(QDate(2026, 11, 1), QTime(12, 0));
        document.draw(renderer, now, data);
        QString seen, seenAgain;
        const bool fast = document.texture() != 0 && laidOut(readGl(f, document.texture(), 0, 64, 32), 64, 0, 255, 0, seen);
        data.eng.insert("speed", 5.0);
        document.draw(renderer, now, data);
        const bool slow = document.texture() != 0
                && laidOut(readGl(f, document.texture(), 0, 64, 32), 64, 255, 0, 255, seenAgain);
        test.check(fast && slow, "OpenGL: a cab's display draws its vehicle's values (eng.speed, eng.pantograph1, "
                                 "eng.mode; a name it has not 0), another car's (train.cars[1].eng.brakeCylinder) and "
                                 "its parameters (params.tex; one it has not empty): " + seen + " | " + seenAgain);
        document.release(renderer);
    }
    {
        // The keys while its display is looked at (task scripting 10): to
        // its document first, taken only where its handler stops them.
        OpenGL3Renderer renderer;
        Ui::DisplayDocument document(keysPath, QSize(64, 32), 0.0f, ::ShapeDisplays::Display::Input::Eng);
        const QDateTime now(QDate(2026, 11, 1), QTime(12, 0));
        const bool unloaded = !document.keyboard(true, Qt::Key_X, Qt::NoModifier, "x");
        document.draw(renderer, now, Ui::DisplayDocument::Data());
        const auto middle = [&f, &document]() {
            return document.texture() != 0 ? at(readGl(f, document.texture(), 0, 64, 32), 64, 32, 16) : Pixel{};
        };
        const Pixel before = middle();
        const bool green = looks(before, 0, 255, 0);
        const bool other = !document.keyboard(true, Qt::Key_W, Qt::NoModifier, "w")
                && !document.keyboard(false, Qt::Key_W, Qt::NoModifier, "w");
        const bool taken = document.keyboard(true, Qt::Key_X, Qt::NoModifier, "x");
        document.keyboard(false, Qt::Key_X, Qt::NoModifier, "x");
        document.draw(renderer, now, Ui::DisplayDocument::Data());
        const Pixel after = middle();
        const bool blue = looks(after, 0, 0, 255);
        test.check(unloaded && green && other && taken && blue,
                   QString("a display looked at: its document gets the keys, one its handler stops taken (X), "
                           "others passed on (W), none before it loads: %1%2%3%4%5 %6 | %7")
                           .arg(unloaded).arg(green).arg(other).arg(taken).arg(blue).arg(text(before), text(after)));
        document.release(renderer);
    }
    {
        // A device starting (task scripting 08): its steps by its power's
        // time (the template's timescale), the app at the end, off black;
        // due again when its power changes, every StartRefresh while it
        // starts, not while it stays off.
        OpenGL3Renderer renderer;
        Ui::DisplayDocument document(devicePath, QSize(64, 32), 0.0f, ::ShapeDisplays::Display::Input::Eng);
        const QDateTime now(QDate(2026, 11, 1), QTime(12, 0));
        Ui::DisplayDocument::Data data;
        double scale = 0.2;
        {
            Ui::Display probe(64, 32);
            if (probe.load(devicePath)) {
                Ui::DeviceStart start;
                start.read(probe.document());
                scale = start.scale();
            }
        }
        QStringList seen;
        const auto drawn = [&](bool on, double seconds, int r, int g, int b, int cr, int cg, int cb) {
            data.device.on = on;
            data.device.onFor = seconds * scale;
            document.powered(on);
            document.draw(renderer, now, data);
            if (document.texture() == 0)
                return false;
            const QByteArray rows = readGl(f, document.texture(), 0, 64, 32);
            const Pixel middle = at(rows, 64, 40, 12), corner = at(rows, 64, 4, 4);
            seen << text(middle) + text(corner);
            return looks(middle, r, g, b) && looks(corner, cr, cg, cb);
        };
        const bool offFirst = drawn(false, 0.0, 0, 0, 0, 0, 0, 0);
        const bool stayOff = !document.due();
        document.powered(true);
        const bool powerOn = document.due();
        const bool blue = drawn(true, 1.0, 0, 0, 255, 0, 0, 255);
        const bool green = drawn(true, 12.0, 0, 255, 0, 0, 255, 0);
        const bool red = drawn(true, 16.0, 0, 255, 0, 255, 0, 0);
        QThread::msleep(Ui::DisplayDocument::StartRefresh + 20);
        const bool starting = document.due();
        const bool app = drawn(true, 25.0, 255, 0, 255, 255, 0, 255);
        const Pixel mark = at(readGl(f, document.texture(), 0, 64, 32), 64, 4, 28);
        QThread::msleep(Ui::DisplayDocument::StartRefresh + 20);
        const bool readyRests = !document.due();
        document.powered(false);
        const bool powerOff = document.due();
        const bool dark = drawn(false, 0.0, 0, 0, 0, 0, 0, 0);
        test.check(offFirst && stayOff && powerOn && blue && green && red && starting && app
                           && looks(mark, 255, 0, 255) && readyRests && powerOff && dark,
                   QString("OpenGL: a device's start drawn by its power's time (timescale %1): off black, its "
                           "steps, a corner in its own time, the app (device.ready, device.on_for, device.time) at the end; due "
                           "on power changes and while starting, not off: %2 %3").arg(scale)
                           .arg(QString("%1%2%3%4%5%6%7%8%9%10%11").arg(offFirst).arg(stayOff).arg(powerOn).arg(blue)
                                .arg(green).arg(red).arg(starting).arg(app).arg(readyRests).arg(powerOff).arg(dark))
                           .arg(seen.join(' ') + " mark " + text(mark)));
        document.release(renderer);
    }
    {
        // TSRE's functions: each cell green.
        OpenGL3Renderer renderer;
        Ui::DisplayDocument document(functionsPath, QSize(64, 32), 0.0f, ::ShapeDisplays::Display::Input::Station);
        Ui::DisplayDocument::Data data;
        data.departures.resize(1);
        data.departures[0].time = "14:25";
        data.departures[0].id = "T1";
        data.departures[0].delay = "5";
        data.sun = -6.5;
        document.draw(renderer, QDateTime(QDate(2026, 11, 1), QTime(14, 0)), data);
        const QStringList names = {"format_time", "format_date", "pad, year, month, clock", "default", "add_minutes",
                                   "minutes_until", "cycle", "empty in, wrong arguments"};
        QStringList failed;
        const QByteArray rows = document.texture() != 0 ? readGl(f, document.texture(), 0, 64, 32) : QByteArray();
        for (int cell = 0; cell < names.size(); ++cell)
            if (rows.isEmpty() || !looks(at(rows, 64, cell * 8 + 4, 4), 0, 255, 0))
                failed << names[cell] + (rows.isEmpty() ? QString() : " " + text(at(rows, 64, cell * 8 + 4, 4)));
        // countdown (task scripting 08): the second row's first cell.
        if (rows.isEmpty() || !looks(at(rows, 64, 4, 12), 0, 255, 0))
            failed << "countdown" + (rows.isEmpty() ? QString() : " " + text(at(rows, 64, 4, 12)));
        if (rows.isEmpty() || !looks(at(rows, 64, 12, 12), 0, 255, 0))
            failed << "bit" + (rows.isEmpty() ? QString() : " " + text(at(rows, 64, 12, 12)));
        if (rows.isEmpty() || !looks(at(rows, 64, 20, 12), 0, 255, 0))
            failed << "sun" + (rows.isEmpty() ? QString() : " " + text(at(rows, 64, 20, 12)));
        // seven_segment (the Koliber's speed indicators): its values, then
        // its classes on an element (a 7 lit: green; an 8 would be magenta).
        if (rows.isEmpty() || !looks(at(rows, 64, 28, 12), 0, 255, 0))
            failed << "seven_segment numbers" + (rows.isEmpty() ? QString() : " " + text(at(rows, 64, 28, 12)));
        if (rows.isEmpty() || !looks(at(rows, 64, 36, 12), 0, 255, 0))
            failed << "seven_segment text, wrong arguments" + (rows.isEmpty() ? QString() : " " + text(at(rows, 64, 36, 12)));
        if (rows.isEmpty() || !looks(at(rows, 64, 44, 12), 0, 255, 0))
            failed << "seven_segment classes" + (rows.isEmpty() ? QString() : " " + text(at(rows, 64, 44, 12)));
        document.draw(renderer, QDateTime(QDate(2026, 11, 1), QTime(14, 0, 4)), data);
        const QByteArray later = document.texture() != 0 ? readGl(f, document.texture(), 0, 64, 32) : QByteArray();
        if (later.isEmpty() || !looks(at(later, 64, 6 * 8 + 4, 4), 255, 0, 255))
            failed << "cycle at 14:00:04" + (later.isEmpty() ? QString() : " " + text(at(later, 64, 6 * 8 + 4, 4)));
        test.check(document.surface(::ShapeDisplays::Display::Surface::Glass) == ::ShapeDisplays::Display::Surface::Paper,
                   "a document's body declaring its surface (surface=\"paper\") over its display's glass");
        {
            // An .sd's own Surface first (the user, 2026-11-29), the
            // document's where the .sd states none.
            ::ShapeDisplays::Display stated, unstated;
            stated.surface = ::ShapeDisplays::Display::Surface::Glass;
            stated.surfaceStated = true;
            test.check(document.shownSurface(stated, stated.surface) == ::ShapeDisplays::Display::Surface::Glass
                               && document.shownSurface(unstated, unstated.surface)
                                          == ::ShapeDisplays::Display::Surface::Paper,
                       "an .sd's Surface ( Glass ) over the document's surface=\"paper\"; the document's where the "
                       ".sd states none");
        }
        test.check(failed.isEmpty(), "OpenGL: TSRE's functions in a document's expressions (format_time, format_date, "
                                     "pad, default, add_minutes, minutes_until, cycle, countdown, bit, the sun, the next turn "
                                     "drawn again); "
                                     "failed: " + failed.join(", "));
        document.release(renderer);
    }
    {
        // A route's document: its picture from the route's TEXTURES (drawn
        // again until TexLib has loaded it), its Lua on `displayupdate`.
        // TexLib uploads for the backend the app runs (QRhi by default).
        const QScopedValueRollback<QString> backend(Game::renderBackend, QString("opengl"));
        OpenGL3Renderer renderer;
        Ui::DisplayDocument document(picturePath, QSize(64, 32), 0.0f, ::ShapeDisplays::Display::Input::None);
        const QDateTime afternoon(QDate(2026, 11, 1), QTime(14, 0));
        document.draw(renderer, afternoon, Ui::DisplayDocument::Data());
        int draws = 1;
        QElapsedTimer waited;
        waited.start();
        while (waited.elapsed() < 10000 && document.waitsForPictures()) {
            QThread::msleep(50);
            QCoreApplication::processEvents();
            if (document.due()) {
                document.draw(renderer, afternoon, Ui::DisplayDocument::Data());
                ++draws;
            }
        }
        QString seen;
        const bool drawn = document.texture() != 0
                && laidOut(readGl(f, document.texture(), 0, 64, 32), 64, 255, 0, 255, seen);
        test.check(drawn && !document.waitsForPictures() && !document.due(), QString("OpenGL: a picture from the route's TEXTURES (drawn %1 times "
                                                     "until loaded), the Lua's displayupdate: ").arg(draws) + seen);
        document.release(renderer);
    }
    context.doneCurrent();
}

// Each document's Lua in an environment of its own (task scripting 13): both
// loaded before either handler runs, A's handlers (its body's, and one on an
// element its onload wrote) call A's whoAmI, B's B's; B reads A's _G value.
void checkLuaEnvironments(TokenTest::Suite &test, const QString &pathA, const QString &pathB) {
    Ui::Display a(16, 16), b(16, 16);
    const bool loaded = a.load(pathA) && b.load(pathB);
    a.update();
    b.update();
    const auto check = [](Ui::Display &display, const char *id) {
        Rml::Element *element = display.document() != nullptr ? display.document()->GetElementById(id) : nullptr;
        if (element != nullptr)
            element->DispatchEvent("envcheck", Rml::Dictionary());
        return element;
    };
    Rml::Element *markA = loaded ? a.document()->GetElementById("mark") : nullptr;
    if (loaded)
        a.document()->DispatchEvent("envcheck", Rml::Dictionary());
    Rml::Element *written = loaded ? check(a, "written") : nullptr;
    if (loaded)
        b.document()->DispatchEvent("envcheck", Rml::Dictionary());
    Rml::Element *markB = loaded ? b.document()->GetElementById("mark") : nullptr;
    const auto classes = [](Rml::Element *element) {
        return element != nullptr ? QString::fromStdString(element->GetClassNames()) : QString("none");
    };
    test.check(loaded && markA != nullptr && markA->IsClassSet("a") && !markA->IsClassSet("b"),
               "Lua environments: a document's handler calls its own function of a name another document defines "
               "too: " + classes(markA));
    test.check(written != nullptr && written->IsClassSet("a") && !written->IsClassSet("b"),
               "Lua environments: a handler written later by inner_rml runs in its document's: " + classes(written));
    test.check(markB != nullptr && markB->IsClassSet("b") && !markB->IsClassSet("a") && markB->IsClassSet("shared"),
               "Lua environments: the other document's its own, and a value shared through _G read: "
                       + classes(markB));
}

// Clip masks drawn by OpenGL (task scripting 12): a display's texture gets a
// stencil with the first list holding them; content kept inside its rounded
// or turned box, and inside both.
void checkOpenGlClipMasks(TokenTest::Suite &test, const QString &clipPath, const QString &manyPath) {
    QOpenGLContext context;
    QSurfaceFormat format;
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CompatibilityProfile);
    context.setFormat(format);
    QOffscreenSurface surface;
    if (!context.create()) {
        test.check(false, "OpenGL: an offscreen context (clip masks)");
        return;
    }
    surface.setFormat(context.format());
    surface.create();
    if (!context.makeCurrent(&surface)) {
        test.check(false, "OpenGL: an offscreen context (clip masks)");
        return;
    }
    QOpenGLExtraFunctions *f = context.extraFunctions();
    {
        OpenGL3Renderer renderer;
        Ui::Display display(64, 64);
        const bool loaded = display.load(clipPath);
        display.update();
        const unsigned int texture = display.draw(renderer);
        const QByteArray rows = texture != 0 ? readGl(f, texture, 0, 64, 64) : QByteArray();
        const bool ok = loaded && rows.size() == 64 * 64 * 4 && looks(at(rows, 64, 1, 1), 0, 0, 0)
                && looks(at(rows, 64, 26, 26), 0, 0, 0) && looks(at(rows, 64, 56, 10), 0, 0, 0)
                && looks(at(rows, 64, 8, 8), 0, 255, 0) && looks(at(rows, 64, 36, 36), 255, 0, 0)
                && looks(at(rows, 64, 46, 10), 0, 0, 255);
        Ui::Display many(160, 128);
        const bool manyLoaded = many.load(manyPath);
        many.update();
        const unsigned int manyTexture = many.draw(renderer);
        QString manySeen;
        const bool manyClipped = manyLoaded && manyTexture != 0
                && manyMasksClipped(readGl(f, manyTexture, 0, 160, 128), manySeen);
        test.check(manyClipped, "OpenGL: 320 clip masks, past the stencil's 255 values (cleared, counted again): "
                                        + manySeen);
        many.release(renderer);
        test.check(ok, "OpenGL: clip masks, content kept inside a rounded box, a turned box and a turned box in a "
                       "rounded one (outside, then the middles): "
                               + (rows.isEmpty() ? QString("no texture")
                                                 : text(at(rows, 64, 1, 1)) + " " + text(at(rows, 64, 26, 26)) + " "
                                                           + text(at(rows, 64, 56, 10)) + " | "
                                                           + text(at(rows, 64, 8, 8)) + " "
                                                           + text(at(rows, 64, 36, 36)) + " "
                                                           + text(at(rows, 64, 46, 10))));
        display.release(renderer);
    }
    context.doneCurrent();
}

// Gradients drawn by QRhi (task scripting 15).
void checkRhiGradients(TokenTest::Suite &test, QRhi *rhi, const QString &gradientPath) {
    const QString backend = QString::fromLatin1(rhi->backendName());
    Ui::Display display(64, 64);
    const bool loaded = display.load(gradientPath);
    const unsigned int handle = RhiTextures::createTarget(64, 64);
    QRhiTexture *texture = RhiTextures::texture(handle);
    std::unique_ptr<QRhiTextureRenderTarget> target(
            texture != nullptr ? rhi->newTextureRenderTarget({QRhiColorAttachment(texture)}) : nullptr);
    std::unique_ptr<QRhiRenderPassDescriptor> pass(target ? target->newCompatibleRenderPassDescriptor() : nullptr);
    if (target) {
        target->setRenderPassDescriptor(pass.get());
        target->create();
    }
    auto drawer = std::make_unique<RhiUiDrawer>(rhi);
    QByteArray rows;
    bool drawn = false;
    display.update();
    UiDrawList &list = display.render();
    QRhiCommandBuffer *cb = nullptr;
    if (target && rhi->beginOffscreenFrame(&cb) == QRhi::FrameOpSuccess) {
        QRhiResourceUpdateBatch *batch = rhi->nextResourceUpdateBatch();
        drawer->prepare(list, batch, pass.get(), QSize(64, 64), [](int, bool &) { return nullptr; }, true);
        cb->beginPass(target.get(), QColor::fromRgbF(0.0f, 0.0f, 0.0f, 0.0f), {1.0f, 0}, batch);
        drawer->record(cb);
        cb->endPass();
        rhi->endOffscreenFrame();
        drawn = RhiTextures::readBack(handle, rows) == RhiTextures::Contents::Rgba8;
    }
    QString seen;
    const bool ok = loaded && drawn && gradientsDrawn(rows, seen);
    test.check(ok, "QRhi " + backend + ": gradients, linear, radial, conic and repeating: " + seen);
    drawer.reset();
    target.reset();
    pass.reset();
    RhiTextures::release(handle);
}

// Clip masks drawn by QRhi (task scripting 12): with a stencil the content
// stays inside its rounded or turned box (and inside both, nested); without
// one, as before the task, it does not (the check tells the two apart).
void checkRhiClipMasks(TokenTest::Suite &test, QRhi *rhi, const QString &clipPath, const QString &manyPath) {
    const QString backend = QString::fromLatin1(rhi->backendName());
    Ui::Display display(64, 64);
    const bool loaded = display.load(clipPath);
    const QSize size(64, 64);
    const unsigned int handle = RhiTextures::createTarget(64, 64);
    QRhiTexture *texture = RhiTextures::texture(handle);
    std::unique_ptr<QRhiRenderBuffer> depthStencil(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, size));
    depthStencil->create();
    std::unique_ptr<QRhiTextureRenderTarget> target(
            texture != nullptr ? rhi->newTextureRenderTarget(QRhiTextureRenderTargetDescription(
                                         QRhiColorAttachment(texture), depthStencil.get()))
                               : nullptr);
    std::unique_ptr<QRhiRenderPassDescriptor> pass(target ? target->newCompatibleRenderPassDescriptor() : nullptr);
    if (target) {
        target->setRenderPassDescriptor(pass.get());
        target->create();
    }
    auto drawer = std::make_unique<RhiUiDrawer>(rhi);
    const auto draw = [&](bool stencil, QByteArray &rows) {
        display.update();
        UiDrawList &list = display.render();
        QRhiCommandBuffer *cb = nullptr;
        if (!target || rhi->beginOffscreenFrame(&cb) != QRhi::FrameOpSuccess)
            return false;
        QRhiResourceUpdateBatch *batch = rhi->nextResourceUpdateBatch();
        drawer->prepare(list, batch, pass.get(), size, [](int, bool &) { return nullptr; }, true, stencil);
        cb->beginPass(target.get(), QColor::fromRgbF(0.0f, 0.0f, 0.0f, 0.0f), {1.0f, 0}, batch);
        drawer->record(cb);
        cb->endPass();
        rhi->endOffscreenFrame();
        return RhiTextures::readBack(handle, rows) == RhiTextures::Contents::Rgba8 && list.clipMasks;
    };
    // Outside the rounded corner; outside the turned box (inside its
    // unturned square); inside the outer box, outside the inner turned one;
    // and the middles.
    const auto describe = [](const QByteArray &rows) {
        return text(at(rows, 64, 1, 1)) + " " + text(at(rows, 64, 26, 26)) + " " + text(at(rows, 64, 56, 10)) + " | "
                + text(at(rows, 64, 8, 8)) + " " + text(at(rows, 64, 36, 36)) + " " + text(at(rows, 64, 46, 10));
    };
    QByteArray rows;
    const bool masked = draw(true, rows);
    const bool middles = looks(at(rows, 64, 8, 8), 0, 255, 0) && looks(at(rows, 64, 36, 36), 255, 0, 0)
            && looks(at(rows, 64, 46, 10), 0, 0, 255);
    const bool clipped = looks(at(rows, 64, 1, 1), 0, 0, 0) && looks(at(rows, 64, 26, 26), 0, 0, 0)
            && looks(at(rows, 64, 56, 10), 0, 0, 0);
    test.check(loaded && masked && middles && clipped,
               "QRhi " + backend + ": clip masks, content kept inside a rounded box, a turned box and a turned box "
                                   "in a rounded one (outside, then the middles): " + describe(rows));
    QByteArray plain;
    const bool unmasked = draw(false, plain) && looks(at(plain, 64, 1, 1), 0, 255, 0)
            && looks(at(plain, 64, 26, 26), 255, 0, 0) && looks(at(plain, 64, 56, 10), 0, 0, 255);
    test.check(unmasked, "QRhi " + backend + ": the same without a stencil, unclipped (as before task 12): "
                                 + describe(plain));
    drawer.reset();
    target.reset();
    pass.reset();
    depthStencil.reset();
    RhiTextures::release(handle);
    {
        // More masks than the stencil's values.
        Ui::Display many(160, 128);
        const bool manyLoaded = many.load(manyPath);
        const QSize manySize(160, 128);
        const unsigned int manyHandle = RhiTextures::createTarget(160, 128);
        QRhiTexture *manyTexture = RhiTextures::texture(manyHandle);
        std::unique_ptr<QRhiRenderBuffer> manyStencil(rhi->newRenderBuffer(QRhiRenderBuffer::DepthStencil, manySize));
        manyStencil->create();
        std::unique_ptr<QRhiTextureRenderTarget> manyTarget(
                manyTexture != nullptr ? rhi->newTextureRenderTarget(QRhiTextureRenderTargetDescription(
                                                 QRhiColorAttachment(manyTexture), manyStencil.get()))
                                       : nullptr);
        std::unique_ptr<QRhiRenderPassDescriptor> manyPass(manyTarget ? manyTarget->newCompatibleRenderPassDescriptor()
                                                                      : nullptr);
        bool drawn = false;
        QByteArray manyRows;
        auto manyDrawer = std::make_unique<RhiUiDrawer>(rhi);
        if (manyTarget) {
            manyTarget->setRenderPassDescriptor(manyPass.get());
            manyTarget->create();
            many.update();
            UiDrawList &list = many.render();
            QRhiCommandBuffer *cb = nullptr;
            if (rhi->beginOffscreenFrame(&cb) == QRhi::FrameOpSuccess) {
                QRhiResourceUpdateBatch *batch = rhi->nextResourceUpdateBatch();
                manyDrawer->prepare(list, batch, manyPass.get(), manySize, [](int, bool &) { return nullptr; }, true,
                                    true);
                cb->beginPass(manyTarget.get(), QColor::fromRgbF(0.0f, 0.0f, 0.0f, 0.0f), {1.0f, 0}, batch);
                manyDrawer->record(cb);
                cb->endPass();
                rhi->endOffscreenFrame();
                drawn = RhiTextures::readBack(manyHandle, manyRows) == RhiTextures::Contents::Rgba8;
            }
        }
        QString manySeen;
        const bool manyClipped = manyLoaded && drawn && manyMasksClipped(manyRows, manySeen);
        test.check(manyClipped, "QRhi " + backend + ": 320 clip masks, past the stencil's 255 values (cleared, "
                                                     "counted again): " + manySeen);
        manyDrawer.reset();
        manyTarget.reset();
        manyPass.reset();
        manyStencil.reset();
        RhiTextures::release(manyHandle);
    }
}

void checkRhi(TokenTest::Suite &test, const QString &path, const QString &viewPath, const QString &clipPath,
              const QString &manyPath, const QString &gradientPath) {
    // On OpenGL (core.rendering.rhiApi=opengl) QRhi takes GLSL 330 shaders,
    // TSRE's, only from a core profile context; the default format the app
    // sets asks for none.
    QSurfaceFormat format = QSurfaceFormat::defaultFormat();
    format.setVersion(3, 3);
    format.setProfile(QSurfaceFormat::CoreProfile);
    QSurfaceFormat::setDefaultFormat(format);
    RhiContext *rhiContext = RhiContext::instance();
    QRhi *rhi = rhiContext != nullptr ? rhiContext->rhi() : nullptr;
    if (rhi == nullptr || rhi->backend() == QRhi::Null) {
        qInfo().noquote() << "[tests:displays] no QRhi to draw with: its checks skipped";
        return;
    }
    const QString backend = QString::fromLatin1(rhi->backendName());
    Ui::Display display(64, 32);
    Sample sample;
    const bool loaded = bind(display, sample) && display.load(path);
    const unsigned int handle = RhiTextures::createTarget(64, 32);
    QRhiTexture *texture = RhiTextures::texture(handle);
    std::unique_ptr<QRhiTextureRenderTarget> target(
            texture != nullptr ? rhi->newTextureRenderTarget({QRhiColorAttachment(texture)}) : nullptr);
    std::unique_ptr<QRhiRenderPassDescriptor> pass(target ? target->newCompatibleRenderPassDescriptor() : nullptr);
    if (target) {
        target->setRenderPassDescriptor(pass.get());
        target->create();
    }
    auto drawer = std::make_unique<RhiUiDrawer>(rhi);
    // Drawn as the QRhi renderer draws one (drawUiTextures), then read back.
    const auto draw = [&](QByteArray &rows) {
        display.update();
        UiDrawList &list = display.render();
        QRhiCommandBuffer *cb = nullptr;
        if (!target || rhi->beginOffscreenFrame(&cb) != QRhi::FrameOpSuccess)
            return false;
        if (QRhiResourceUpdateBatch *textures = RhiTextures::takeUpdates())
            cb->resourceUpdate(textures);
        QRhiResourceUpdateBatch *batch = rhi->nextResourceUpdateBatch();
        drawer->prepare(list, batch, pass.get(), QSize(64, 32), [](int, bool &) { return nullptr; }, true);
        cb->beginPass(target.get(), QColor::fromRgbF(0.0f, 0.0f, 0.0f, 0.0f), {1.0f, 0}, batch);
        drawer->record(cb);
        cb->endPass();
        QRhiResourceUpdateBatch *mipmaps = rhi->nextResourceUpdateBatch();
        mipmaps->generateMips(texture);
        cb->resourceUpdate(mipmaps);
        rhi->endOffscreenFrame();
        return RhiTextures::readBack(handle, rows) == RhiTextures::Contents::Rgba8;
    };
    QByteArray rows;
    QString seen;
    const bool first = draw(rows) && laidOut(rows, 64, 0, 255, 0, seen);
    test.check(loaded && first, "QRhi " + backend + ": the document drawn into a texture, its top row first: " + seen);
    sample.colour = "#ffff00";
    sample.handle.DirtyVariable("colour");
    const bool changed = draw(rows) && laidOut(rows, 64, 255, 255, 0, seen);
    test.check(changed, "QRhi " + backend + ": a bound colour changed, drawn again: " + seen);
    // Its bottom row first (a texture an .e3d model takes, task scripting
    // 07): the blue corner in the last rows.
    display.setBottomRowFirst(true);
    const bool flipped = draw(rows) && looks(at(rows, 64, 4, 27), 0, 0, 255) && looks(at(rows, 64, 4, 4), 255, 0, 0)
            && looks(at(rows, 64, 60, 3), 255, 255, 0);
    test.check(flipped, "QRhi " + backend + ": drawn bottom row first: " + text(at(rows, 64, 4, 27)) + " "
                                + text(at(rows, 64, 4, 4)) + " " + text(at(rows, 64, 60, 3)));
    // A picture of a camera's view (task scripting 11): a renderer's
    // texture, red (a target cleared so).
    const unsigned int viewHandle = RhiTextures::createTarget(4, 4);
    QRhiTexture *viewTexture = RhiTextures::texture(viewHandle);
    std::unique_ptr<QRhiTextureRenderTarget> viewTarget(
            viewTexture != nullptr ? rhi->newTextureRenderTarget({QRhiColorAttachment(viewTexture)}) : nullptr);
    std::unique_ptr<QRhiRenderPassDescriptor> viewPass(viewTarget ? viewTarget->newCompatibleRenderPassDescriptor()
                                                                   : nullptr);
    bool cleared = false;
    if (viewTarget) {
        viewTarget->setRenderPassDescriptor(viewPass.get());
        viewTarget->create();
        QRhiCommandBuffer *cb = nullptr;
        if (rhi->beginOffscreenFrame(&cb) == QRhi::FrameOpSuccess) {
            cb->beginPass(viewTarget.get(), QColor::fromRgbF(1.0f, 0.0f, 0.0f, 1.0f), {1.0f, 0});
            cb->endPass();
            QRhiResourceUpdateBatch *mipmaps = rhi->nextResourceUpdateBatch();
            mipmaps->generateMips(viewTexture);
            cb->resourceUpdate(mipmaps);
            rhi->endOffscreenFrame();
            cleared = true;
        }
    }
    {
        Ui::Display viewDisplay(64, 32);
        viewDisplay.setViews([viewHandle](const QString &name) { return name == "rear" ? viewHandle : 0u; });
        const bool viewLoaded = viewDisplay.load(viewPath);
        viewDisplay.update();
        UiDrawList &list = viewDisplay.render();
        QRhiCommandBuffer *cb = nullptr;
        bool drawnView = false;
        if (cleared && target && rhi->beginOffscreenFrame(&cb) == QRhi::FrameOpSuccess) {
            QRhiResourceUpdateBatch *batch = rhi->nextResourceUpdateBatch();
            auto viewDrawer = std::make_unique<RhiUiDrawer>(rhi);
            viewDrawer->prepare(list, batch, pass.get(), QSize(64, 32), [](int, bool &) { return nullptr; }, true);
            cb->beginPass(target.get(), QColor::fromRgbF(0.0f, 0.0f, 0.0f, 0.0f), {1.0f, 0}, batch);
            viewDrawer->record(cb);
            cb->endPass();
            rhi->endOffscreenFrame();
            drawnView = RhiTextures::readBack(handle, rows) == RhiTextures::Contents::Rgba8;
        }
        test.check(viewLoaded && drawnView && looks(at(rows, 64, 8, 16), 255, 0, 0)
                           && looks(at(rows, 64, 48, 16), 0, 0, 0),
                   "QRhi " + backend + ": a picture of a camera's view (view:rear) drawn with the renderer's "
                                       "texture: " + text(at(rows, 64, 8, 16)) + " " + text(at(rows, 64, 48, 16)));
    }
    viewTarget.reset();
    viewPass.reset();
    RhiTextures::release(viewHandle);
    drawer.reset();
    target.reset();
    pass.reset();
    RhiTextures::release(handle);
    checkRhiClipMasks(test, rhi, clipPath, manyPath);
    checkRhiGradients(test, rhi, gradientPath);
}

// Cameras and mirrors (task scripting 11): their .sd blocks (both readers),
// a View display; a camera's and a mirror's matrices, by what they show;
// the registry's names and owners; the frame's budget; view: sources.
// Which displays share a document (task scripting 14): Share read by both
// .sd readers; the pooling key with and without it.
void checkShare(TokenTest::Suite &test, const QString &root) {
    using Share = ShapeDisplays::Display::Share;
    using Input = ShapeDisplays::Display::Input;
    const QString shapes = root + "/ROUTES/R/SHAPES";
    QDir().mkpath(shapes);
    QFile file(shapes + "/share.sd");
    file.open(QIODevice::WriteOnly);
    QString text = "SIMISA@@@@@@@@@@JINX0t1t______\r\n\r\nShape ( share.s\r\n\tESD_Detail_Level ( 0 )\r\n";
    for (const char *scope : {"Object", "station", "PLATFORM", "Train", "Car", "Route", "Somewhere"})
        text += QString("\tESD_TSREDisplay ( Document ( \"d.rml\" ) Image ( \"s.ace\" ) Share ( %1 ) )\r\n").arg(scope);
    text += "\tESD_TSREDisplay ( Document ( \"d.rml\" ) Image ( \"s.ace\" ) )\r\n)\r\n";
    QByteArray bytes("\xff\xfe", 2);
    bytes += QByteArray(reinterpret_cast<const char *>(text.utf16()), text.size() * 2);
    file.write(bytes);
    file.close();
    const QVector<ShapeDisplays::Display> read = ShapeDisplays::read(shapes + "/share.s");
    SFileDetail::Document document;
    QStringList problems;
    const QVector<ShapeDisplays::Display> parsed = document.read(shapes + "/share.sd")
            ? ShapeDisplays::read(document.root, &problems) : QVector<ShapeDisplays::Display>();
    const QVector<Share> expected = {Share::Object, Share::Station, Share::Platform, Share::Train, Share::Car,
                                     Share::Route, Share::Default, Share::Default};
    const auto shares = [](const QVector<ShapeDisplays::Display> &list) {
        QStringList out;
        for (const ShapeDisplays::Display &d : list)
            out << QString::number(int(d.share));
        return out.join(" ");
    };
    const auto matches = [&](const QVector<ShapeDisplays::Display> &list) {
        if (list.size() != expected.size())
            return false;
        for (int i = 0; i < list.size(); ++i)
            if (list[i].share != expected[i])
                return false;
        return true;
    };
    test.check(matches(read) && matches(parsed),
               "Share read (Object, Station, Platform, Train, Car, Route; any case; a wrong one and none: as "
               "before) by both .sd readers: " + shares(read) + " | " + shares(parsed));

    // The key: a clock display at two ticket machines, two stations; a
    // station's board; a car's.
    using Platform = Ui::RouteDisplays::Platform;
    Platform settle, settle2, horton;
    settle.start = 10;
    settle.station = "Settle";
    settle2.start = 11;
    settle2.station = "Settle";
    horton.start = 20;
    horton.station = "Horton";
    ShapeDisplays::Display d;
    d.document = "nebula.rml";
    d.input = Input::Clock;
    const QSize size(1280, 800);
    const auto key = [&](const ShapeDisplays::Display &display, const Platform &platform, const QString &object,
                         int train = -1, int car = -1) {
        return Ui::RouteDisplays::documentKey(display, "x/nebula.rml", size, platform, train, car, -1, object, false);
    };
    const bool plain = key(d, settle, "1 2 10") == key(d, horton, "3 4 11");
    ShapeDisplays::Display object = d;
    object.share = Share::Object;
    const bool own = key(object, settle, "1 2 10") != key(object, settle, "1 2 11")
            && key(object, settle, "1 2 10") == key(object, settle2, "1 2 10");
    ShapeDisplays::Display station = d;
    station.share = Share::Station;
    const bool byStation = key(station, settle, "1 2 10") == key(station, settle2, "1 2 11")
            && key(station, settle, "1 2 10") != key(station, horton, "1 2 10");
    ShapeDisplays::Display platform = d;
    platform.share = Share::Platform;
    const bool byPlatform = key(platform, settle, "a") != key(platform, settle2, "a");
    ShapeDisplays::Display board = d;
    board.input = Input::Station;
    board.share = Share::Route;
    const bool splitsOnly = key(board, settle, "a") != key(board, horton, "a")
            && key(board, settle, "a") == key(board, settle2, "b");
    ShapeDisplays::Display coach = d;
    coach.input = Input::Train;
    coach.share = Share::Object;
    const bool cars = key(coach, Platform(), QString(), 7, 0) != key(coach, Platform(), QString(), 7, 1)
            && key(coach, Platform(), QString(), 7, 1) == key(coach, Platform(), QString(), 7, 1);
    ShapeDisplays::Display perTrain = d;
    perTrain.share = Share::Train;
    const bool trains = key(perTrain, Platform(), QString(), 7, 0) == key(perTrain, Platform(), QString(), 7, 3)
            && key(perTrain, Platform(), QString(), 7, 0) != key(perTrain, Platform(), QString(), 8, 0);
    test.check(plain && own && byStation && byPlatform && splitsOnly && cars && trains,
               QString("which displays share a document: a clock display without Share one for all; Object one per "
                       "placed object; Station one per station; Platform one per platform line; a station's board "
                       "with Share ( Route ) still one per station (Share only splits); a car's Object one per "
                       "car; Train one per train: %1%2%3%4%5%6%7")
                       .arg(plain).arg(own).arg(byStation).arg(byPlatform).arg(splitsOnly).arg(cars).arg(trains));
}

void checkViewSurfaces(TokenTest::Suite &test, const QString &root) {
    using Kind = ShapeDisplays::Display::Kind;
    const QString shapes = root + "/ROUTES/R/SHAPES";
    QDir().mkpath(shapes);
    QFile file(shapes + "/v.sd");
    file.open(QIODevice::WriteOnly);
    const QString text = "SIMISA@@@@@@@@@@JINX0t1t______\r\n\r\nShape ( v.s\r\n\tESD_Detail_Level ( 0 )\r\n"
            "\tESD_TSRECamera ( Name ( \"rear-left\" ) ShapeHierarchy ( \"LUSTERKO_L\" ) Position ( -1.6 2.9 0.4 )\r\n"
            "\t\tRotation ( 0 180 0 ) Fov ( 50 ) Resolution ( 320 240 ) RefreshRate ( 0.1 ) Far ( 300 ) )\r\n"
            "\tESD_TSREMirror ( Name ( left ) ShapeHierarchy ( szybka ) Position ( 0 0 0.002 ) Size ( 0.22 0.33 0 ) Far ( 200 )\r\n"
            "\t\tOutline ( -0.5 -0.5 0.5 -0.5 0.5 0.3 0.3 0.5 -0.5 0.5 ) Aim ( 3 -2.5 ) )\r\n"
            "\tESD_TSREDisplay ( View ( \"rear-left\" ) Image ( \"monitor.ace\" ) )\r\n"
            "\tESD_TSREDisplay ( View ( rear-left ) Position ( 0 1 0 ) Size ( 0.3 0.2 0 ) )\r\n"
            "\tESD_TSRECamera ( Position ( 0 0 0 ) )\r\n"
            "\tESD_TSRECamera ( Name ( lost ) )\r\n"
            "\tESD_TSREMirror ( Name ( flat ) Position ( 0 0 0 ) )\r\n"
            "\tESD_TSREDisplay ( View ( nowhere ) )\r\n)\r\n";
    QByteArray bytes("\xff\xfe", 2);
    bytes += QByteArray(reinterpret_cast<const char *>(text.utf16()), text.size() * 2);
    file.write(bytes);
    file.close();
    const QVector<ShapeDisplays::Display> read = ShapeDisplays::read(shapes + "/v.s");
    SFileDetail::Document document;
    QStringList problems;
    const QVector<ShapeDisplays::Display> parsed = document.read(shapes + "/v.sd")
            ? ShapeDisplays::read(document.root, &problems) : QVector<ShapeDisplays::Display>();
    const auto describe = [](const QVector<ShapeDisplays::Display> &list) {
        QStringList out;
        for (const ShapeDisplays::Display &d : list)
            out << QString("%1 %2 %3 %4 %5 %6x%7 %8 %9 %10 %11 %12 %13 %14")
                           .arg(int(d.kind)).arg(d.name, d.view, d.hierarchy, d.image).arg(d.resolution[0])
                           .arg(d.resolution[1]).arg(double(d.fov)).arg(double(d.farthest))
                           .arg(double(d.refreshSeconds)).arg(d.square).arg(d.outline.size())
                           .arg(double(d.aim[0])).arg(double(d.aim[1]));
        return out.join(" | ");
    };
    bool fields = read.size() == 4;
    if (fields) {
        const ShapeDisplays::Display &camera = read[0], &mirror = read[1], &onImage = read[2], &onSquare = read[3];
        fields = camera.kind == Kind::Camera && camera.name == "rear-left" && camera.hierarchy == "LUSTERKO_L"
                && camera.square && camera.size[0] == 1.0f && camera.size[1] == 1.0f && camera.fov == 50.0f
                && camera.farthest == 300.0f && std::abs(camera.refreshSeconds - 0.1f) < 1e-6f
                && camera.resolution[0] == 320 && std::abs(camera.rotation[1] - 180.0f) < 1e-5f
                && mirror.kind == Kind::Mirror && mirror.name == "left" && mirror.square
                && std::abs(mirror.size[0] - 0.22f) < 1e-6f && mirror.farthest == 200.0f
                && mirror.outline.size() == 10 && std::abs(mirror.outline[5] - 0.3f) < 1e-6f
                && mirror.aim[0] == 3.0f && mirror.aim[1] == -2.5f && camera.aim[0] == 0.0f
                && camera.outline.isEmpty()
                && onImage.kind == Kind::View && onImage.view == "rear-left" && onImage.image == "monitor.ace"
                && !onImage.square && onSquare.kind == Kind::View && onSquare.square
                && !ShapeDisplays::showsPicture(camera) && !ShapeDisplays::showsPicture(mirror)
                && ShapeDisplays::showsPicture(onImage);
    }
    test.check(fields && describe(read) == describe(parsed) && problems.size() == 4,
               QString("cameras, mirrors and View displays read from the .sd (both readers; a camera without a Name "
                       "or a Position, a mirror without a Size, a View without a place left out and told: %1): ")
                       .arg(problems.join("; ")) + describe(read));

    // A mirror's outline as triangles (the user's 2026-11-30: an analog
    // mirror's shape): the same area, either way round; an L (concave)
    // without a triangle outside it; three points one; fewer none.
    // The triangles' area, each counter-clockwise (a clockwise one counts
    // against it).
    const auto area = [](const QVector<float> &triangles) {
        double sum = 0.0;
        for (int i = 0; i + 5 < triangles.size(); i += 6)
            sum += ((triangles[i + 2] - triangles[i]) * (triangles[i + 5] - triangles[i + 1])
                    - (triangles[i + 3] - triangles[i + 1]) * (triangles[i + 4] - triangles[i])) / 2.0;
        return sum;
    };
    const QVector<float> squareOutline = {-0.5f, -0.5f, 0.5f, -0.5f, 0.5f, 0.5f, -0.5f, 0.5f};
    const QVector<float> lShape = {0, 0, 2, 0, 2, 1, 1, 1, 1, 2, 0, 2};
    QVector<float> lBackwards;
    for (int i = int(lShape.size()) - 2; i >= 0; i -= 2)
        lBackwards << lShape[i] << lShape[i + 1];
    const QVector<float> lTriangles = ShapeDisplays::triangulate(lShape);
    bool lInside = true;
    for (int i = 0; i + 5 < lTriangles.size(); i += 6) {
        const float cx = (lTriangles[i] + lTriangles[i + 2] + lTriangles[i + 4]) / 3.0f;
        const float cy = (lTriangles[i + 1] + lTriangles[i + 3] + lTriangles[i + 5]) / 3.0f;
        lInside = lInside && !(cx > 1.0f && cy > 1.0f);
    }
    test.check(std::abs(area(ShapeDisplays::triangulate(squareOutline)) - 1.0) < 1e-6
                       && ShapeDisplays::triangulate(squareOutline).size() == 12
                       && std::abs(area(lTriangles) - 3.0) < 1e-6 && lTriangles.size() == 4 * 6 && lInside
                       && std::abs(area(ShapeDisplays::triangulate(lBackwards)) - 3.0) < 1e-6
                       && std::abs(area(ShapeDisplays::triangulate({-0.5f, -0.5f, 0.5f, -0.5f, 0.5f, 0.3f, 0.3f, 0.5f,
                                                                    -0.5f, 0.5f})) - 0.98) < 1e-6
                       && ShapeDisplays::triangulate({0, 0, 1, 0, 0, 1}).size() == 6
                       && ShapeDisplays::triangulate({0, 0, 1, 0}).isEmpty(),
               "a mirror's outline as triangles: a square two, an L (concave) four inside it, either way round "
               "(counter-clockwise as the square's mesh), a cut corner's area");

    // A camera at (0, 1, 0) looking along +x (turned about y), up +y: a
    // point ahead in the middle, one above higher up, one to its right
    // (its look x its up) to the right.
    const auto project = [](const ViewRequest &r, const QVector3D &p) {
        QMatrix4x4 view, projection;
        std::copy(r.view, r.view + 16, view.data());
        std::copy(r.projection, r.projection + 16, projection.data());
        const QVector4D clip = projection * view * QVector4D(p, 1.0f);
        return QVector3D(clip.x() / clip.w(), clip.y() / clip.w(), clip.w());
    };
    QMatrix4x4 pose;
    pose.translate(0.0f, 1.0f, 0.0f);
    pose.rotate(90.0f, 0.0f, 1.0f, 0.0f);
    ViewRequest camera;
    Ui::ViewSurfaces::cameraMatrices(pose, 60.0f, 4.0f / 3.0f, 300.0f, camera);
    const QVector3D ahead = project(camera, QVector3D(10.0f, 1.0f, 0.0f));
    const QVector3D above = project(camera, QVector3D(10.0f, 3.0f, 0.0f));
    const QVector3D look(1.0f, 0.0f, 0.0f), up(0.0f, 1.0f, 0.0f);
    const QVector3D right = project(camera, QVector3D(0.0f, 1.0f, 0.0f) + 10.0f * look + 2.0f * QVector3D::crossProduct(look, up));
    test.check(std::abs(ahead.x()) < 1e-4f && std::abs(ahead.y()) < 1e-4f && ahead.z() > 0.0f && above.y() > 0.1f
                       && right.x() > 0.1f && !camera.flipped && camera.farthest == 300.0f
                       && std::abs(camera.eye[1] - 1.0f) < 1e-5f,
               QString("a camera's view: ahead in the middle (%1 %2), above up (%3), its right right (%4)")
                       .arg(ahead.x()).arg(ahead.y()).arg(above.y()).arg(right.x()));

    // A mirror: its glass 2 m wide and 1 m high at (0, 1, 0), facing +z,
    // its texture's left at -x (as an S file's root makes a square: x
    // mirrored), the eye 3 m in front. What a texel shows: the point a ray
    // from the eye reflected in the glass meets through the texel's place
    // on the glass. A point the eye sees in the glass lands where the line
    // from the reflected eye to it crosses the glass, read through the
    // square's texture coordinates.
    QMatrix4x4 glass;
    glass.translate(0.0f, 1.0f, 0.0f);
    glass.scale(-2.0f, 1.0f, 1.0f);
    const float eye[3] = {0.3f, 1.2f, 3.0f};
    ViewRequest mirror;
    const bool made = Ui::ViewSurfaces::mirrorMatrices(glass, eye, 200.0f, mirror);
    const QVector3D reflected(0.3f, 1.2f, -3.0f);
    bool lands = made;
    QString where;
    for (const QVector3D &p : {QVector3D(1.5f, 0.5f, 6.0f), QVector3D(-2.0f, 2.0f, 1.0f), QVector3D(0.0f, 1.0f, 20.0f)}) {
        const QVector3D ndc = project(mirror, p);
        // Its texel: u from the left, v from the top; on the square (its
        // texture's left at +x, its top at +y: squareMesh).
        const float u = (ndc.x() + 1.0f) * 0.5f, v = (1.0f - ndc.y()) * 0.5f;
        const QVector3D onGlass = glass.map(QVector3D(0.5f - u, 0.5f - v, 0.0f));
        const float t = -reflected.z() / (p.z() - reflected.z());
        const QVector3D crossing = reflected + t * (p - reflected);
        lands = lands && (onGlass - crossing).length() < 1e-3f && ndc.z() > 0.0f;
        where += QString(" (%1 %2 %3 / %4 %5 %6)").arg(onGlass.x()).arg(onGlass.y()).arg(onGlass.z())
                         .arg(crossing.x()).arg(crossing.y()).arg(crossing.z());
    }
    // A corner of the glass: the texture's top left; the near plane the
    // glass's (3 m from the reflected eye).
    const QVector3D corner = project(mirror, glass.map(QVector3D(0.5f, 0.5f, 0.0f)));
    const float behind[3] = {0.0f, 1.0f, -2.0f};
    ViewRequest none;
    // The same projection from its frustum at distance 1 (a band's); its
    // plane keeps the side the eye is on.
    const auto rebuilt = [](const ViewRequest &r) {
        QMatrix4x4 m;
        m.frustum(r.frustum[0] * r.nearest, r.frustum[1] * r.nearest, r.frustum[2] * r.nearest,
                  r.frustum[3] * r.nearest, r.nearest, r.farthest);
        bool same = true;
        for (int i = 0; i < 16; ++i)
            same = same && std::abs(m.constData()[i] - r.projection[i]) < 1e-4f;
        return same;
    };
    const bool bands = rebuilt(mirror) && rebuilt(camera) && mirror.clips && !camera.clips
            && mirror.plane[0] * eye[0] + mirror.plane[1] * eye[1] + mirror.plane[2] * eye[2] + mirror.plane[3] > 0.0f
            && std::abs(mirror.plane[2] - 1.0f) < 1e-5f && std::abs(mirror.plane[3]) < 1e-5f;
    test.check(bands, "a camera's and a mirror's frustum at distance 1 make their projections again (a band's); a "
                      "mirror's glass plane keeps the eye's side");
    test.check(lands && std::abs(corner.x() + 1.0f) < 1e-4f && std::abs(corner.y() - 1.0f) < 1e-4f
                       && std::abs(mirror.nearest - 3.0f) < 1e-4f && std::abs(mirror.eye[2] + 3.0f) < 1e-4f
                       && mirror.flipped && !Ui::ViewSurfaces::mirrorMatrices(glass, behind, 200.0f, none),
               QString("a mirror's view: each texel shows what the eye sees through its place on the glass, a "
                       "corner the texture's corner (%1 %2), the near plane the glass's, the picture flipped; none "
                       "from behind:").arg(corner.x()).arg(corner.y()) + where);

    // The glass turned 10 degrees in its housing (Aim): the eye reflected in
    // the turned plane, the picture still on the glass. Its centre shows the
    // ray from the eye reflected there (turned 20 degrees from the glass's
    // own); a point lands where the line from that reflected eye crosses
    // the glass; the near plane and the clip the glass's own.
    const float turn = qDegreesToRadians(10.0f);
    const QVector3D aimed(std::sin(turn), 0.0f, std::cos(turn));
    const QVector3D centre(0.0f, 1.0f, 0.0f), eyeAt(eye[0], eye[1], eye[2]);
    const QVector3D turnedEye = eyeAt - 2.0f * QVector3D::dotProduct(eyeAt - centre, aimed) * aimed;
    ViewRequest turned;
    bool turnedLands = Ui::ViewSurfaces::mirrorMatrices(glass, eye, 200.0f, turned, &aimed);
    const QVector3D incoming = (centre - eyeAt).normalized();
    const QVector3D outgoing = incoming - 2.0f * QVector3D::dotProduct(incoming, aimed) * aimed;
    const QVector3D middle = project(turned, centre + 50.0f * outgoing);
    for (const QVector3D &p : {QVector3D(1.5f, 0.5f, 6.0f), QVector3D(-2.0f, 2.0f, 1.0f)}) {
        const QVector3D ndc = project(turned, p);
        const float u = (ndc.x() + 1.0f) * 0.5f, v = (1.0f - ndc.y()) * 0.5f;
        const QVector3D onGlass = glass.map(QVector3D(0.5f - u, 0.5f - v, 0.0f));
        const float t = -turnedEye.z() / (p.z() - turnedEye.z());
        turnedLands = turnedLands && (onGlass - (turnedEye + t * (p - turnedEye))).length() < 1e-3f;
    }
    const bool turnedAway = std::acos(std::clamp(QVector3D::dotProduct(outgoing, (centre - reflected).normalized()),
                                                 -1.0f, 1.0f)) > qDegreesToRadians(19.0f);
    test.check(turnedLands && turnedAway && std::abs(middle.x()) < 1e-3f && std::abs(middle.y()) < 1e-3f
                       && (QVector3D(turned.eye[0], turned.eye[1], turned.eye[2]) - turnedEye).length() < 1e-4f
                       && std::abs(turned.nearest + turnedEye.z()) < 1e-4f && std::abs(turned.plane[2] - 1.0f) < 1e-5f,
               QString("a mirror's glass turned 10 degrees in its housing (Aim): its centre shows the ray reflected "
                       "in the turned glass (%1 %2), each texel still on the glass, the near plane and the clip the "
                       "glass's").arg(middle.x()).arg(middle.y()));

    // The registry: a camera by name, its owner's first, then its train's
    // nearest car's; a Train display's (car -1) its first car's; a placed
    // object's only its own; mirrors not; gone when no one holds them.
    Ui::ViewSurfaces surfaces;
    ShapeDisplays::Display block;
    block.kind = Kind::Camera;
    block.name = "Rear";
    const int marker = 0;
    auto first = surfaces.make(block, {1, 0, -1, nullptr});
    auto fourth = surfaces.make(block, {1, 3, -1, nullptr});
    auto placed = surfaces.make(block, {-1, -1, -1, &marker});
    block.kind = Kind::Mirror;
    block.name = "glass";
    auto glassSurface = surfaces.make(block, {1, 0, -1, nullptr});
    const bool found = surfaces.find({1, 0, -1, nullptr}, "rear") == first
            && surfaces.find({1, 2, -1, nullptr}, "rear") == fourth
            && surfaces.find({1, -1, -1, nullptr}, "rear") == first
            && surfaces.find({-1, -1, -1, &marker}, "rear") == placed
            && surfaces.find({2, 0, -1, nullptr}, "rear") == nullptr
            && surfaces.find({1, 0, -1, nullptr}, "glass") == nullptr
            && surfaces.find({1, 3, 2, nullptr}, "rear") == nullptr;
    const QSize sizes[] = {first->size, glassSurface->size};
    fourth.reset();
    test.check(found && surfaces.count() == 3 && sizes[0] == QSize(512, 384) && sizes[1] == QSize(512, 384)
                       && Ui::ViewSurfaces::mode() == Ui::ViewSurfaces::Mode::Views,
               "cameras found by name for an owner (its own, its train's nearest car, a Train display's first, "
               "a placed object's own; not a mirror); a camera's size 512 x 384 by default; held ones only");

    // The frame's views: the longest overdue first, within the budget; not
    // due ones left out.
    test.check(Ui::ViewSurfaces::pick({5, -1, 40, 40, 7}, 2) == std::vector<int>({2, 3})
                       && Ui::ViewSurfaces::pick({-1, -2}, 1).empty() && Ui::ViewSurfaces::pick({3}, 0).empty(),
               "the views a frame draws: the longest overdue first, at most the budget, none not due");
    QString name;
    test.check(Ui::RenderInterface::viewName("view:rear-left", &name) && name == "rear-left"
                       && Ui::RenderInterface::viewName("VIEW: x", &name) && name == "x"
                       && !Ui::RenderInterface::viewName("views/a.png") && !Ui::RenderInterface::viewName("a.png"),
               "a picture's source naming a view: view:<name>");
}

// A shape's .sd blocks (ShapeDisplays::read): a texture replaced and a
// square, a block without a document left out, a surface only where given;
// both MSTS headers; the same from the parsed .sd (the complex backend's);
// the documents' folders.
// A camera that rides something (its place and turn as an object gives
// them), for CameraFree::ownOf.
class RidingCamera : public CameraFree {
public:
    void ride(float x, float y, float z, float yaw, float pitch) {
        relativePos[0] = x;
        relativePos[1] = y;
        relativePos[2] = z;
        relativeRot[0] = yaw;
        relativeRot[1] = pitch;
        relativeRot[2] = 0.0f;
    }
};

// A closer look at a display (task scripting 10): its face, where the camera
// looks from, the view a matrix draws, one view in two spaces, the way in,
// out and back, the camera's own place and look.
void checkDisplayFocus(TokenTest::Suite &test) {
    const auto near = [](const float *v, float x, float y, float z) {
        return std::fabs(v[0] - x) < 1e-3f && std::fabs(v[1] - y) < 1e-3f && std::fabs(v[2] - z) < 1e-3f;
    };
    const auto length = [](const float *v) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); };
    {
        // A square: moved, turned a quarter about y, 0.4 by 0.3.
        QMatrix4x4 m;
        m.translate(1.0f, 2.0f, 3.0f);
        m.rotate(90.0f, 0.0f, 1.0f, 0.0f);
        m.scale(0.4f, 0.3f, 1.0f);
        const DisplayFocus::Face square = DisplayFocus::squareFace(m.constData());
        // A texture: 2 m across u, 1 m up v, the point's texture the second
        // one along u (a texture repeated).
        const float corners[9] = {0.0f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f};
        const float uvs[6] = {0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f};
        const float first[2] = {0.3f, 0.4f}, second[2] = {1.3f, 0.4f};
        const float flat[6] = {0.0f, 0.0f, 1.0f, 0.0f, 2.0f, 0.0f};
        DisplayFocus::Face a, b, none;
        const bool faces = DisplayFocus::textureFace(corners, uvs, first, a)
                && DisplayFocus::textureFace(corners, uvs, second, b)
                && !DisplayFocus::textureFace(corners, flat, first, none);
        test.check(near(square.centre, 1.0f, 2.0f, 3.0f) && std::fabs(length(square.across) - 0.4f) < 1e-4f
                           && std::fabs(length(square.up) - 0.3f) < 1e-4f && near(square.up, 0.0f, 0.3f, 0.0f)
                           && faces && near(a.centre, 1.0f, 0.5f, 0.0f) && near(a.across, 2.0f, 0.0f, 0.0f)
                           && near(a.up, 0.0f, 1.0f, 0.0f) && near(b.centre, 3.0f, 0.5f, 0.0f),
                   "a display's face: a square's from its matrix, a replaced texture's from the triangle met (its "
                   "texture's plane; the repeat holding the point); none for texture coordinates without area");
    }
    {
        DisplayFocus::View view;
        view.tanAcross = 1.0f;
        view.tanUp = 0.75f;
        DisplayFocus::Face wide;
        wide.centre[2] = -2.0f;
        wide.across[0] = 0.6f;
        wide.up[1] = 0.3f;
        DisplayFocus::Face tall = wide;
        tall.across[0] = 0.3f;
        tall.up[1] = 1.2f;
        DisplayFocus::Face small = wide;
        small.across[0] = 0.1f;
        small.up[1] = 0.05f;
        float eye[3], forward[3], tallEye[3], tallForward[3], smallEye[3], smallForward[3], backEye[3], backForward[3];
        float wideZoom = 0.0f, smallZoom = 0.0f;
        DisplayFocus::View behind = view;
        behind.eye[2] = -5.0f;
        const bool all = DisplayFocus::lookAt(wide, view, eye, forward, &wideZoom)
                && DisplayFocus::lookAt(tall, view, tallEye, tallForward)
                && DisplayFocus::lookAt(small, view, smallEye, smallForward, &smallZoom)
                && DisplayFocus::lookAt(wide, behind, backEye, backForward);
        // 0.1 m wide: 60 % from 0.083 m, so from 0.25 m zoomed to a third.
        const float smallNeeded = 0.1f / (2.0f * DisplayFocus::WidthShare * 1.0f);
        // 0.6 m wide: 0.5 m away for 60 % of the view's width (tan 1).
        const float tallDistance = 1.2f / (2.0f * DisplayFocus::HeightShare * 0.75f);
        test.check(all && near(eye, 0.0f, 0.0f, -1.5f) && near(forward, 0.0f, 0.0f, -1.0f)
                           && near(tallEye, 0.0f, 0.0f, -2.0f + tallDistance)
                           && near(smallEye, 0.0f, 0.0f, -2.0f + DisplayFocus::NearShare * view.nearPlane)
                           && wideZoom == 1.0f
                           && std::fabs(smallZoom - smallNeeded / (DisplayFocus::NearShare * view.nearPlane)) < 1e-4f
                           && near(backEye, 0.0f, 0.0f, -2.5f) && near(backForward, 0.0f, 0.0f, 1.0f),
                   QString("where to look at a display from: 60 %% of the view's width (0.5 m for 0.6 m), a tall "
                           "one by 85 %% of its height (%1 m), never nearer than its view's near plane allows "
                           "(%2 m: a smaller one zoomed, %3), from the side the view is on")
                           .arg(tallDistance).arg(DisplayFocus::NearShare * 0.2f).arg(smallZoom));
    }
    {
        // A display lying flat on a desk (a cab radio): its top towards -z,
        // the eye above it. Looked at from 89 degrees, heading towards its
        // top (not straight down: the camera has no roll); one on a ceiling
        // from below, heading away from its top.
        DisplayFocus::View view;
        view.eye[1] = 1.0f;
        DisplayFocus::Face desk;
        desk.across[0] = 0.2f;
        desk.up[2] = -0.1f;
        DisplayFocus::Face ceiling = desk;
        ceiling.centre[1] = 2.0f;
        float eye[3], forward[3], ceilingEye[3], ceilingForward[3];
        const bool both = DisplayFocus::lookAt(desk, view, eye, forward)
                && DisplayFocus::lookAt(ceiling, view, ceilingEye, ceilingForward);
        const float c = std::cos(DisplayFocus::MostSteep), s = std::sin(DisplayFocus::MostSteep);
        test.check(both && eye[1] > 0.0f && near(forward, 0.0f, -s, -c) && ceilingEye[1] < 2.0f
                           && near(ceilingForward, 0.0f, s, c),
                   "a display lying flat looked at from 89 degrees, heading towards its top (from above) or away "
                   "from it (from below): upright in a view without roll");
    }
    {
        // A view-projection's view: from (1, 2, 3) towards -z, 60 degrees
        // up, 1.5 wide.
        QMatrix4x4 projection, look;
        projection.perspective(60.0f, 1.5f, 0.2f, 1000.0f);
        look.lookAt(QVector3D(1.0f, 2.0f, 3.0f), QVector3D(1.0f, 2.0f, 2.0f), QVector3D(0.0f, 1.0f, 0.0f));
        const QMatrix4x4 vp = projection * look;
        DisplayFocus::View view;
        const bool made = DisplayFocus::viewOf(vp.constData(), view);
        const float tanUp = std::tan(float(M_PI) / 6.0f);
        // One view in two spaces: the second turned a quarter and moved
        // 10 m along x: a point 2 m ahead is 2 m ahead in both.
        const float eyeA[3] = {0.0f, 0.0f, 0.0f}, atA[3] = {0.0f, 0.0f, -1.0f}, upA[3] = {0.0f, 1.0f, 0.0f};
        const float eyeB[3] = {10.0f, 0.0f, 0.0f}, atB[3] = {11.0f, 0.0f, 0.0f};
        const DisplayFocus::View a = DisplayFocus::viewFrom(eyeA, atA, upA, 1.0f, 1.0f, 0.2f);
        const DisplayFocus::View b = DisplayFocus::viewFrom(eyeB, atB, upA, 1.0f, 1.0f, 0.2f);
        DisplayFocus::Face face;
        face.centre[2] = -2.0f;
        face.across[0] = 0.5f;
        face.up[1] = 0.25f;
        const DisplayFocus::Face moved = DisplayFocus::moved(face, a, b);
        test.check(made && near(view.eye, 1.0f, 2.0f, 3.0f) && near(view.forward, 0.0f, 0.0f, -1.0f)
                           && near(view.right, 1.0f, 0.0f, 0.0f) && std::fabs(view.tanUp - tanUp) < 1e-3f
                           && std::fabs(view.tanAcross - 1.5f * tanUp) < 1e-3f && std::fabs(view.nearPlane - 0.2f) < 1e-3f
                           && near(moved.centre, 12.0f, 0.0f, 0.0f)
                           && near(moved.up, 0.0f, 0.25f, 0.0f) && std::fabs(length(moved.across) - 0.5f) < 1e-4f,
                   QString("the view a view-projection draws (its eye, axes, field of view: tan %1 up, %2 across, "
                           "near plane), a display seen in another space of the same view")
                           .arg(view.tanUp).arg(view.tanAcross));
    }
    {
        // The way: in (0.35 s), out with E held (half way in 0.75 s held,
        // however long the frames); let go
        // past OutCommit (0.3) of the way, on out to the head; let go before,
        // back to the display; back on Esc; the yaw the short way round.
        DisplayFocus focus;
        DisplayFocus::Pose head, target, pose;
        head.look[0] = 3.0f;
        target.position[2] = -1.0f;
        target.look[0] = -3.0f;
        target.zoom = 0.5f;
        focus.begin(head, head, target);
        const bool going = focus.active() && !focus.on() && focus.step(0.2f, pose);
        const bool in = focus.step(0.2f, pose) && focus.on() && std::fabs(pose.position[2] + 1.0f) < 1e-5f
                && std::fabs(pose.look[0] - head.look[0] - std::remainder(-6.0f, float(2.0 * M_PI))) < 1e-4f;
        focus.out(true);
        focus.outHeld(0.75f);
        const bool out = focus.goingOut() && focus.step(5.0f, pose) && std::fabs(pose.position[2] + 0.5f) < 1e-4f
                && std::fabs(pose.zoom - 0.75f) < 1e-4f;
        // Let go half way: on out to the head (as Esc), none of it resting.
        focus.out(false);
        const bool onOut = focus.active() && !focus.goingOut() && focus.step(0.1f, pose)
                && pose.position[2] > -0.5f && !focus.step(0.1f, pose) && !focus.active()
                && pose.position[2] == 0.0f && pose.look[0] == head.look[0] && pose.zoom == 1.0f;
        // Let go a fifth of the way out (0.3 s of 1.5): back to the display.
        focus.begin(head, head, target);
        focus.step(0.4f, pose);
        focus.out(true);
        // A slow frame (2 s) does not carry it further: out by E's time.
        focus.outHeld(0.3f);
        focus.step(2.0f, pose);
        const bool fifth = pose.position[2] > -0.999f && pose.position[2] < -0.5f && !focus.on();
        focus.out(false);
        const bool returns = fifth && focus.step(0.1f, pose) && focus.on() && std::fabs(pose.position[2] + 1.0f) < 1e-5f
                && std::fabs(pose.zoom - 0.5f) < 1e-5f;
        focus.back();
        const bool back = focus.step(0.2f, pose) && !focus.step(0.2f, pose) && !focus.active()
                && pose.position[2] == 0.0f && pose.look[0] == head.look[0] && pose.zoom == 1.0f;
        test.check(going && in && out && onOut && returns && back,
                   QString("looking at a display: in, eased, the short way round; out while E is held; let go half "
                           "way, on out to the head; let go a fifth of the way, back to the display; back on Esc to "
                           "the head's place and look: %1%2%3%4%5%6")
                           .arg(going).arg(in).arg(out).arg(onOut).arg(returns).arg(back));
    }
    {
        // The camera's own place and look for a place and a direction in
        // its view's space, riding something turned and moved.
        RidingCamera camera;
        camera.ride(100.0f, 5.0f, -20.0f, 0.7f, 0.05f);
        const float place[3] = {101.0f, 6.5f, -22.0f};
        const float forward[3] = {0.6f, 0.0f, -0.8f};
        float position[3], look[2];
        camera.ownOf(place, forward, position, look);
        camera.setOwnPose(position, look);
        camera.holdForFocus(true);
        float back[3], backLook[2];
        camera.ownPose(back, backLook);
        const float *at = camera.getPos();
        const float seen[3] = {at[0], at[1], at[2]};
        const float *target = camera.getTarget();
        const float way[3] = {target[0] - seen[0], target[1] - seen[1], target[2] - seen[2]};
        test.check(near(seen, place[0], place[1], place[2]) && near(way, forward[0], forward[1], forward[2])
                           && camera.heldForFocus() && near(back, position[0], position[1], position[2]),
                   "the camera's own place and look for a place and a direction in its view's space, as what it "
                   "rides lies (its getPos and getTarget give them back)");
    }
}

void checkSdBlocks(TokenTest::Suite &test, const QString &root) {
    const QString shapes = root + "/ROUTES/R/SHAPES";
    QDir().mkpath(shapes);
    const auto writeSd = [](const QString &path, const QString &header) {
        QFile file(path);
        file.open(QIODevice::WriteOnly);
        QString text = header + "\r\n\r\nShape ( d.s\r\n\tESD_Detail_Level ( 0 )\r\n"
                "\tESD_TSREDisplay (\r\n\t\tDocument ( \"a.rml\" )\r\n\t\tImage ( \"Screen.ACE\" )\r\n"
                "\t\tRefreshRate ( 1 )\r\n\t\tInput ( Platform )\r\n\t)\r\n"
                "\tESD_TSREDisplay (\r\n\t\tDocument ( \"b.rml\" )\r\n\t\tShapeHierarchy ( \"MAIN\" )\r\n"
                "\t\tPosition ( -0.2 0.4 0.001 )\r\n\t\tRotation ( 8.4 -90 0 )\r\n\t\tSize ( 1.389 0.67 0 )\r\n"
                "\t\tResolution ( 512 256 )\r\n\t\tSurface ( Paper )\r\n\t)\r\n"
                "\tESD_TSREDisplay ( Image ( \"x.ace\" ) )\r\n"
                "\tESD_TSREDisplay ( Document ( \"c.rml\" ) Image ( \"Other.ace\" ) Surface ( glass ) Input ( train ) )\r\n"
                "\tESD_TSREDisplay ( Document ( \"d.rml\" ) Image ( \"Car.ace\" ) Input ( Car ) )\r\n"
                "\tESD_TSREDisplay ( Document ( \"e.rml\" ) Name ( screen ) Image ( \"Eng.ace\" ) Input ( ENG ) Power ( converter ) )\r\n"
                "\tESD_TSREControlAlias ( screen.confirm pixy_8 )\r\n"
                "\tESD_TSREControlAlias ( windowLeft \"okno l\" universal11 )\r\n"
                "\tESD_TSREControlAlias ( lonely )\r\n)\r\n";
        QByteArray bytes("\xff\xfe", 2);
        bytes += QByteArray(reinterpret_cast<const char *>(text.utf16()), text.size() * 2);
        file.write(bytes);
    };
    // Every value, to compare the two readers.
    const auto values = [](const QVector<ShapeDisplays::Display> &displays) {
        QStringList out;
        for (const ShapeDisplays::Display &d : displays)
            out << QString("%1 %2 %3 %4,%5,%6 %7,%8,%9 %10,%11,%12 %13x%14 %15 %16 %17 %18 %19 %20 %21")
                           .arg(d.document, d.image, d.hierarchy).arg(d.position[0]).arg(d.position[1])
                           .arg(d.position[2]).arg(d.rotation[0]).arg(d.rotation[1]).arg(d.rotation[2])
                           .arg(d.size[0]).arg(d.size[1]).arg(d.size[2]).arg(d.resolution[0]).arg(d.resolution[1])
                           .arg(int(d.surface)).arg(double(d.refreshSeconds)).arg(int(d.input)).arg(d.square)
                           .arg(d.name, d.power).arg(d.surfaceStated);
        return out.join(" | ");
    };
    bool read = true, parsed = true;
    QString seen;
    for (const QString &header : {QString("SIMISA@@@@@@@@@@JINX0t1t______"), QString("SIMISA@@@@@@@@@@JINX0s1t______")}) {
        writeSd(shapes + "/d.sd", header);
        const QVector<ShapeDisplays::Display> displays = ShapeDisplays::read(shapes + "/d.s");
        seen += QString(" %1").arg(displays.size());
        SFileDetail::Document document;
        const QVector<ShapeDisplays::Display> fromTree = document.read(shapes + "/d.sd")
                ? ShapeDisplays::read(document.root) : QVector<ShapeDisplays::Display>();
        parsed = parsed && !displays.isEmpty() && values(fromTree) == values(displays);
        if (values(fromTree) != values(displays))
            qWarning() << "[tests:displays] parsed .sd:" << values(fromTree) << "read:" << values(displays);
        read = read && displays.size() == 5;
        if (displays.size() != 5)
            continue;
        const ShapeDisplays::Display &a = displays[0], &b = displays[1], &c = displays[2];
        read = read && a.document == "a.rml" && a.image == "Screen.ACE" && !a.square && a.refreshSeconds == 1.0f
                && a.input == ShapeDisplays::Display::Input::Platform && a.surface == ShapeDisplays::Display::Surface::Shape
                && !a.surfaceStated && b.surfaceStated && c.surfaceStated
                && c.document == "c.rml" && c.surface == ShapeDisplays::Display::Surface::Glass
                && c.input == ShapeDisplays::Display::Input::Train
                && b.document == "b.rml" && b.square && b.hierarchy == "MAIN" && std::abs(b.position[0] + 0.2f) < 1e-5f
                && std::abs(b.rotation[0] - 8.4f) < 1e-5f && std::abs(b.rotation[1] + 90.0f) < 1e-5f
                && std::abs(b.size[0] - 1.389f) < 1e-5f && b.size[2] == 0.0f && b.resolution[0] == 512
                && b.resolution[1] == 256 && b.surface == ShapeDisplays::Display::Surface::Paper
                && b.refreshSeconds == 0.0f && b.input == ShapeDisplays::Display::Input::None
                && displays[3].input == ShapeDisplays::Display::Input::Car
                && displays[4].input == ShapeDisplays::Display::Input::Eng && displays[4].name == "screen"
                && displays[4].power == "converter" && a.power.isEmpty()
                && ShapeDisplays::displayName(displays[4]) == "screen" && ShapeDisplays::displayName(displays[3]) == "d";
    }
    // Its names for its cab's controls (task scripting 07): name, part,
    // control; a line without a part left out and told; a display's key by
    // its first dot.
    // Read with the shape's other .sd blocks (ShapeMetadata); the legacy S
    // file reader's token reader gives the same.
    ShapeMetadata metadata;
    ShapeMetadata::read(shapes + "/d.s", metadata);
    const QVector<ShapeControls::Alias> &aliases = metadata.controlAliases;
    const QStringList &aliasProblems = metadata.controlAliasProblems;
    QVector<ShapeControls::Alias> byTokens;
    QStringList tokenProblems;
    {
        QFile sd(shapes + "/d.sd");
        sd.open(QIODevice::ReadOnly);
        FileBuffer *data = ReadFile::read(&sd);
        data->toUtf16();
        data->skipBOM();
        QString sh;
        while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
            if (sh != "shape")
                continue;
            ParserX::GetString(data);
            while (!((sh = ParserX::NextTokenInside(data).toLower()) == "")) {
                ShapeControls::Alias alias;
                if (sh == "esd_tsrecontrolalias" && ShapeControls::readLine(data, alias, &tokenProblems))
                    byTokens.push_back(alias);
                ParserX::SkipToken(data);
            }
            ParserX::SkipToken(data);
        }
        delete data;
    }
    bool sameByTokens = byTokens.size() == aliases.size() && tokenProblems.size() == aliasProblems.size();
    for (int i = 0; sameByTokens && i < aliases.size(); ++i)
        sameByTokens = byTokens[i].name == aliases[i].name && byTokens[i].part == aliases[i].part
                && byTokens[i].control == aliases[i].control;
    test.check(sameByTokens, "ESD_TSREControlAlias by the legacy reader's tokens the same as the parsed .sd's");
    QString display, key;
    test.check(aliases.size() == 2 && aliases[0].name == "screen.confirm" && aliases[0].part == "pixy_8"
                       && aliases[0].control.isEmpty() && aliases[1].name == "windowLeft" && aliases[1].part == "okno l"
                       && aliases[1].control == "universal11" && aliasProblems.size() == 1
                       && ShapeControls::displayKey(aliases[0].name, display, key) && display == "screen"
                       && key == "confirm" && !ShapeControls::displayKey(aliases[1].name, display, key),
               "ESD_TSREControlAlias lines read (name part [control]), one without a part told; a display's key");
    test.check(read, "the .sd's displays read, a texture and a square, the inputs Car and Eng (task scripting 03; "
                     "both headers):" + seen);
    test.check(parsed, "the parsed .sd's displays the same (the complex backend's)");
    {
        // Shared documents (the user, 2026-11-29, as the humans): the
        // user's assets/displays first, then TSRE's appdata (the timetable
        // book); by a plain name only, absolute.
        QTemporaryDir shared;
        const QString assets = shared.filePath("assets"), tsre = shared.filePath("tsre");
        for (const QString &file : {assets + "/x.rml", assets + "/both.rml", tsre + "/both.rml", tsre + "/y.rml"}) {
            QDir().mkpath(QFileInfo(file).path());
            QFile made(file);
            made.open(QIODevice::WriteOnly);
        }
        const QStringList folders = {assets, tsre};
        const QStringList found = {ShapeDisplays::sharedDocument("x", folders),
                                   ShapeDisplays::sharedDocument("both", folders),
                                   ShapeDisplays::sharedDocument("y", folders)};
        const bool none = ShapeDisplays::sharedDocument("z", folders).isEmpty()
                && ShapeDisplays::sharedDocument("../tsre/y", folders).isEmpty()
                && ShapeDisplays::sharedDocument("tsre/y", folders).isEmpty()
                && ShapeDisplays::sharedDocument("", folders).isEmpty();
        const bool linked = QFile::link(assets, shared.filePath("linked"));
        const bool inside = ShapeDisplays::isShared(assets + "/x.rml", folders)
                && linked && ShapeDisplays::isShared(shared.filePath("linked/x.rml"), folders)
                && ShapeDisplays::isShared(assets + "/x.rml", {shared.filePath("linked"), tsre})
                && ShapeDisplays::isShared(tsre + "/sub/q.rml", folders)
                && ShapeDisplays::isShared(assets + "/", folders)
                && !ShapeDisplays::isShared(shared.filePath("assets2/x.rml"), folders)
                && !ShapeDisplays::isShared(shared.filePath("x.rml"), folders);
        const QString book = ShapeDisplays::sharedDocument("timetable");
        test.check(found == QStringList{assets + "/x.rml", assets + "/both.rml", tsre + "/y.rml"} && none && inside
                           && ShapeDisplays::sharedFolders()
                                      == QStringList{"assets/displays",
                                                     QString("appdata/") + Game::AppDataVersion + "/ui/displays"}
                           && QFileInfo(book).isAbsolute() && QFileInfo(book).isFile()
                           && book.endsWith("/displays/timetable.rml") && ShapeDisplays::isShared(book)
                           && !ShapeDisplays::isShared("/g/TRAINS/TRAINSET/T/DISPLAYS/t.rml"),
                   "shared display documents by name: the assets' first, then TSRE's (appdata's ui/displays: the "
                   "timetable book); none for a missing name or a path; which documents are shared: "
                           + found.join(", ") + " " + book);
    }
    test.check(ShapeDisplays::documentsFolder("/g/ROUTES/PRUDNIK/SHAPES/x.s") == "/g/ROUTES/PRUDNIK/DISPLAYS"
                       && ShapeDisplays::documentsFolder("/g/TRAINS/TRAINSET/CD130/CABVIEW3D/c.s")
                               == "/g/TRAINS/TRAINSET/CD130/DISPLAYS"
                       && ShapeDisplays::documentsFolder("/g/GLOBAL/SHAPES/y.s").isEmpty(),
               "documents in the route's or the trainset's DISPLAYS folder");
    test.check(ShapeDisplays::picturesFolder("/g/ROUTES/PRUDNIK/DISPLAYS/odjazdy.rml") == "/g/ROUTES/PRUDNIK/TEXTURES"
                       && ShapeDisplays::picturesFolder("/g/ROUTES/PRUDNIK/DISPLAYS/boards/a.rml")
                               == "/g/ROUTES/PRUDNIK/TEXTURES"
                       && ShapeDisplays::picturesFolder("/g/TRAINS/TRAINSET/KS_EN75/DISPLAYS/en75.rml")
                               == "/g/TRAINS/TRAINSET/KS_EN75"
                       && ShapeDisplays::picturesFolder("/g/appdata/ui/hud.rml").isEmpty()
                       && ShapeDisplays::isPicture("a/Logo.PNG") && ShapeDisplays::isPicture("x.ace")
                       && !ShapeDisplays::isPicture("z.lua") && !ShapeDisplays::isPicture("s.rcss"),
               "a document's pictures in its asset's texture folder (the route's TEXTURES, the trainset's own)");
}

// Two platform lines on two tracks (TdbEditingTestSuite's way: straight
// 10 m sections), Alpha's and Beta's: 5 m to 25 m along each.
class Database : public TDB {
public:
    using TDB::TDB;
    using TDB::addItemToTrNode;
};

struct Tracks {
    TSectionDAT definitions{false, false};
    TSection straight{10, 0, 10.0f, 0.0f};
    Database db{&definitions, false};
    int nodes[2] = {-1, -1};
    Tracks() {
        definitions.sekcja[10] = &straight;
        line(0, 0.0f, 1, "Alpha", "1");
        line(1, 200.0f, 3, "Beta", "2");
    }
    // A place on a track's node (x, z, MSTS's).
    bool place(int node, float distance, double *out) {
        float p[7];
        if (!db.getDrawPositionOnTrNode(p, node, distance))
            return false;
        out[0] = double(p[5]) * 2048.0 + p[0];
        out[1] = double(p[6]) * 2048.0 + p[2];
        return true;
    }
    void line(int index, float at, int id, const QString &station, const QString &platform) {
        float position[3] = {at, 0.0f, at};
        float frame[3] = {0.0f, 0.0f, 0.0f};
        int ends[2] = {0, 1};
        int last = db.newTrack(0, 0, position, frame, ends, 20, 10, 100 + id * 10);
        const int vector = db.trackNodes[last]->pins[0].link;
        for (int i = 1; i < 3; ++i)
            last = db.appendTrack(last, ends, 20, 10, 100 + id * 10 + i);
        nodes[index] = vector;
        for (int k = 0; k < 2; ++k) {
            TRitem *item = TRitem::newPlatformItem(id + k, k == 0 ? 5.0f : 25.0f);
            item->platformTrItemData[1] = unsigned(id + 1 - k);
            item->stationName = station;
            item->platformName = platform;
            float p[7];
            db.getDrawPositionOnTrNode(p, vector, item->getTrackPosition());
            item->trItemRData = new float[5]{p[0], p[1], p[2], p[5], p[6]};
            db.trackItems[id + k] = item;
            db.iTRitems = std::max(db.iTRitems, id + k + 1);
            db.addItemToTrNode(vector, id + k);
        }
    }
};

// A route's displays (step 4): the platform line nearest a display along
// its track, within its reach; the departures and arrivals at a station
// from the trains' plans, a stop passed left out by its booked time or by
// the train's state, the delays; a platform's trains (task 03).
// A car's doors as documents get them (task maszyna 08): from its end that
// leads, its sides as the driver's; a car turned round (or its train
// reversed) mirrored, ordered from the leading end.
void checkCarDoors(TokenTest::Suite &test) {
    const std::vector<float> z{9.0f, -9.0f}, x{1.4f, -1.4f}, width{1.3f, 1.2f};
    const auto ahead = Ui::RouteDisplays::doorsOnCar(z, x, width, 20.0f, 1);
    const auto turned = Ui::RouteDisplays::doorsOnCar(z, x, width, 20.0f, -1);
    const auto near = [](float a, float b) { return std::fabs(a - b) < 1e-4f; };
    const bool aheadOk = ahead.size() == 2 && near(ahead[0].position, 1.0f) && ahead[0].side == "left"
            && near(ahead[0].width, 1.3f) && near(ahead[1].position, 19.0f) && ahead[1].side == "right";
    const bool turnedOk = turned.size() == 2 && near(turned[0].position, 1.0f) && turned[0].side == "left"
            && near(turned[0].width, 1.2f) && near(turned[1].position, 19.0f) && turned[1].side == "right";
    test.check(aheadOk && turnedOk,
               QString("a car's doors from its leading end, the driver's sides; turned round mirrored: %1 %2 %3, "
                       "turned %4 %5 %6")
                       .arg(ahead.isEmpty() ? -1.0f : ahead[0].position).arg(ahead.isEmpty() ? QString() : ahead[0].side)
                       .arg(ahead.size()).arg(turned.isEmpty() ? -1.0f : turned[0].position)
                       .arg(turned.isEmpty() ? QString() : turned[0].side).arg(turned.size()));
}

void checkRouteData(TokenTest::Suite &test) {
    Tracks tracks;
    Ui::RouteDisplays &displays = Ui::RouteDisplays::instance();
    double a[2], b[2];
    const bool placed = tracks.place(tracks.nodes[0], 15.0f, a) && tracks.place(tracks.nodes[1], 15.0f, b);
    const Ui::RouteDisplays::Platform nearA = displays.nearestPlatform(tracks.db, a[0] + 2.0, a[1]);
    const Ui::RouteDisplays::Platform nearB = displays.nearestPlatform(tracks.db, b[0], b[1] - 3.0);
    const Ui::RouteDisplays::Platform none = displays.nearestPlatform(tracks.db, a[0] - 500.0, a[1] - 500.0);
    test.check(placed && nearA.start == 1 && nearA.end == 2 && nearA.station == "Alpha" && nearA.name == "1"
                       && nearB.start == 3 && nearB.station == "Beta" && none.start == -1,
               QString("the nearest platform line along its track, none beyond 300 m: %1 %2 %3")
                       .arg(nearA.start).arg(nearB.start).arg(none.start));

    // R 1 leaves Alpha at 10:00 for Beta; R 2 comes from Beta at 10:10 and
    // leaves at 10:12 for Beta; R 3 ends at Alpha at 11:00, from elsewhere.
    Sim::SimulationInput in;
    auto stop = [](int item, int arrival, int departure) {
        Sim::StopPlan s;
        s.platformItem = item;
        s.arrival = arrival;
        s.departure = departure;
        return s;
    };
    in.trains.resize(3);
    in.trains[0].service = "R 1";
    in.trains[0].fields[TrainFields::Number] = "46140";
    in.trains[0].extra.insert("kind", "aglo");
    in.trains[0].startTime = 36000;
    in.trains[0].stops = {stop(1, -1, 36000), stop(3, 37000, -1)};
    in.trains[1].service = "R 2";
    in.trains[1].startTime = 34000;
    in.trains[1].stops = {stop(4, -1, 35000), stop(2, 36600, 36720), stop(3, 38000, -1)};
    in.trains[2].service = "R 3";
    in.trains[2].startTime = 38000;
    in.trains[2].stops = {stop(1, 39600, -1)};
    using Input = ::ShapeDisplays::Display::Input;
    auto rows = [](const QVector<Ui::DisplayDocument::Row> &list) {
        QStringList text;
        for (const Ui::DisplayDocument::Row &row : list)
            text << row.time + " " + row.id + " " + row.fields[TrainFields::Origin] + ">"
                            + row.fields[TrainFields::Destination] + " " + row.platform
                            + (row.delay.isEmpty() ? QString() : " +" + row.delay);
        return text.join(", ");
    };
    const Ui::DisplayDocument::Data ten = Ui::RouteDisplays::data(Input::Station, nearA, tracks.db, &in, nullptr, 36000);
    test.check(ten.station == "Alpha" && ten.platform.isEmpty() && ten.trains.isEmpty()
                       && rows(ten.departures) == "10:00 R 1 >Beta 1, 10:12 R 2 Beta>Beta 1"
                       && rows(ten.arrivals) == "10:10 R 2 Beta>Beta 1, 11:00 R 3 > 1",
               "a station's departures and arrivals at 10:00, by time: " + rows(ten.departures) + " | "
                       + rows(ten.arrivals));
    test.check(ten.departures.size() == 2 && ten.departures[0].fields[TrainFields::Number] == "46140"
                       && ten.departures[0].extra.value("kind") == "aglo" && ten.departures[0].extra.size() == 1
                       && ten.departures[1].fields[TrainFields::Number].isEmpty() && ten.departures[1].extra.isEmpty(),
               "a row has its train's fields (#tsre.<field>) and extras (#tsre.extra.<key>)");
    // R 2 at Alpha (its second stop of three): Beta after it; R 3 ends
    // there: none.
    const QVector<Ui::DisplayDocument::Stop> &after = ten.departures.size() == 2 ? ten.departures[1].stops
                                                                                 : QVector<Ui::DisplayDocument::Stop>();
    test.check(after.size() == 1 && after[0].station == "Beta" && after[0].arrives == "10:33"
                       && after[0].departs.isEmpty() && ten.arrivals.size() == 2 && ten.arrivals[1].stops.isEmpty(),
               "a row has its train's stops after this one");
    // Timetable trains ending at Alpha: IR 4 booked to leave it (two times:
    // it runs on beyond the route), a departure there, its own destination
    // Opole; R 5 one time, an arrival only, its own origin Delta.
    Sim::SimulationInput onward;
    onward.trains.resize(2);
    onward.trains[0].service = "IR 4";
    onward.trains[0].timetableTrain = true;
    onward.trains[0].startTime = 36000;
    onward.trains[0].stops = {stop(3, -1, 36000), stop(1, 37000, 37120)};
    onward.trains[0].fields[TrainFields::Destination] = "Opole";
    onward.trains[1].service = "R 5";
    onward.trains[1].timetableTrain = true;
    onward.trains[1].startTime = 36000;
    onward.trains[1].stops = {stop(3, -1, 36000), stop(1, 37200, 37200)};
    onward.trains[1].fields[TrainFields::Origin] = "Delta";
    const Ui::DisplayDocument::Data runsOn = Ui::RouteDisplays::data(Input::Station, nearA, tracks.db, &onward, nullptr, 36000);
    test.check(rows(runsOn.departures) == "10:18 IR 4 Beta>Opole 1"
                       && rows(runsOn.arrivals) == "10:16 IR 4 Beta>Opole 1, 10:20 R 5 Delta> 1",
               "a timetable's train booked to leave its last stop a departure there; a train's own origin and "
               "destination before its stops': " + rows(runsOn.departures) + " | " + rows(runsOn.arrivals));
    const Ui::DisplayDocument::Data later = Ui::RouteDisplays::data(Input::Station, nearA, tracks.db, &in, nullptr, 36700);
    test.check(rows(later.departures) == "10:12 R 2 Beta>Beta 1" && rows(later.arrivals) == "11:00 R 3 > 1",
               "without a simulation, a stop passed by its booked time: " + rows(later.departures) + " | "
                       + rows(later.arrivals));
    // At 10:16:40, R 1 gone on, R 2 still standing at Alpha (4 minutes
    // late leaving), R 3 on its way.
    Sim::SimulationFrame frame;
    frame.trains.resize(3);
    frame.trains[0].state.status = Sim::TrainStatus::Running;
    frame.trains[0].state.nextStop = 1;
    frame.trains[1].state.status = Sim::TrainStatus::Stopped;
    frame.trains[1].state.stoppedAt = Sim::StopKind::Station;
    frame.trains[1].state.nextStop = 2;
    frame.trains[2].state.status = Sim::TrainStatus::Running;
    const Ui::DisplayDocument::Data standing = Ui::RouteDisplays::data(Input::Station, nearA, tracks.db, &in, &frame, 37000);
    test.check(rows(standing.departures) == "10:12 R 2 Beta>Beta 1 +4" && rows(standing.arrivals) == "11:00 R 3 > 1",
               "with a simulation, by the trains' states: a train standing late, one arrived, one gone: "
                       + rows(standing.departures) + " | " + rows(standing.arrivals));
    // A car's train (Train): R 2 from Beta by Alpha to Beta, its own
    // destination Opole. Without a simulation no state, its first stop
    // next; waiting to start; standing at Alpha 4 minutes late; running on
    // to Beta, 1000 m away, then 300 m (approaching); its stops, those left
    // marked; no train, nothing.
    in.trains[1].fields[TrainFields::Line] = "S1";
    in.trains[1].fields[TrainFields::Destination] = "Opole";
    in.trains[1].stops[2].front = 2000.0;
    const auto train = [&](const Sim::SimulationFrame *state, double now) {
        const Ui::DisplayDocument::Train t = Ui::RouteDisplays::trainData(1, tracks.db, &in, state, now).train;
        QStringList stops;
        for (const Ui::DisplayDocument::Stop &s : t.stops)
            stops << s.station + (s.passed ? "*" : "");
        return QString("%1 %2>%3 [%4] at %5 next %6 prev %7 p%8 dep %9 arr %10 d%11 +%12 %13 (%14)")
                .arg(t.id, t.fields[TrainFields::Origin], t.fields[TrainFields::Destination], t.state, t.at, t.next,
                     t.previous, t.platform, t.departs)
                .arg(t.arrives, t.distance, t.delay, t.fields[TrainFields::Line], stops.join(" "));
    };
    Sim::SimulationFrame waiting = frame, running = frame;
    waiting.trains[1].state.status = Sim::TrainStatus::Waiting;
    waiting.trains[1].state.nextStop = 0;
    running.trains[1].state.status = Sim::TrainStatus::Running;
    running.trains[1].state.front = 1000.0;
    Sim::SimulationFrame closing = running;
    closing.trains[1].state.front = 1700.0;
    const QStringList seen = {train(nullptr, 34000), train(&waiting, 34100), train(&frame, 37000),
                              train(&running, 37000), train(&closing, 37000)};
    const QStringList expected = {
        "R 2 Beta>Opole [] at  next Beta prev  p2 dep 09:43 arr  d + S1 (Beta Alpha Beta)",
        "R 2 Beta>Opole [waiting] at  next Beta prev  p2 dep 09:43 arr  d +1 S1 (Beta Alpha Beta)",
        "R 2 Beta>Opole [standing] at Alpha next Beta prev Beta p1 dep 10:12 arr 10:33 d +4 S1 (Beta* Alpha Beta)",
        "R 2 Beta>Opole [running] at  next Beta prev Alpha p2 dep  arr 10:33 d1000 + S1 (Beta* Alpha* Beta)",
        "R 2 Beta>Opole [approaching] at  next Beta prev Alpha p2 dep  arr 10:33 d300 + S1 (Beta* Alpha* Beta)"};
    const Ui::DisplayDocument::Train standingTrain = Ui::RouteDisplays::trainData(1, tracks.db, &in, &frame, 37000).train;
    const bool stopTimes = standingTrain.stops.size() == 3 && standingTrain.stops[1].platform == "1"
            && standingTrain.stops[1].arrives == "10:10" && standingTrain.stops[1].departs == "10:12"
            && standingTrain.stops[0].arrives.isEmpty() && standingTrain.stops[2].departs.isEmpty();
    const Ui::DisplayDocument::Train noTrain = Ui::RouteDisplays::trainData(7, tracks.db, &in, &frame, 37000).train;
    test.check(seen == expected && stopTimes && noTrain.id.isEmpty(),
               "a car's train: its own destination before its stops', its state, where it stands, its next and "
               "previous stops, their booked times, the distance, its delay, its fields, its stops (left marked, "
               "their platforms and times): " + seen.join(" | "));
    // Its cars (task scripting 03): its plan's, else as a frame has them
    // now (a car coupled), their numbers, tags and kinds; a Car display's
    // car among them by its place (none past the last); a standing train's
    // car alone, no train.
    Sim::Vehicle loco(20.0f, false, 4), coach(25.0f, false, 1);
    loco.number = "0";
    coach.number = "7";
    coach.tags = "B bike";
    Sim::Vehicle restaurant = coach;
    restaurant.number = "8";
    restaurant.tags = "WR";
    in.trains[1].vehicles = {loco, coach};
    Sim::SimulationFrame coupled = frame;
    coupled.trains[1].vehicles =
            std::make_shared<const std::vector<Sim::Vehicle>>(std::vector<Sim::Vehicle>{loco, coach, restaurant});
    Sim::SimulationFrame standingCars = frame;
    Sim::StandingFrame cutOff;
    cutOff.vehicles = {restaurant};
    standingCars.standing =
            std::make_shared<const std::vector<Sim::StandingFrame>>(std::vector<Sim::StandingFrame>{cutOff});
    const auto cars = [](const QVector<Ui::DisplayDocument::Car> &list) {
        QStringList out;
        for (const Ui::DisplayDocument::Car &c : list)
            out << QString("%1:%2:%3:%4").arg(c.index).arg(c.number, c.tags, c.kind);
        return out.join(" ");
    };
    const Ui::DisplayDocument::Data planned = Ui::RouteDisplays::carData(1, 1, -1, tracks.db, &in, nullptr, 37000);
    const Ui::DisplayDocument::Data now = Ui::RouteDisplays::carData(1, 2, -1, tracks.db, &in, &coupled, 37000);
    const Ui::DisplayDocument::Data past = Ui::RouteDisplays::carData(1, 5, -1, tracks.db, &in, &coupled, 37000);
    const Ui::DisplayDocument::Data alone = Ui::RouteDisplays::carData(-1, 0, 0, tracks.db, &in, &standingCars, 37000);
    test.check(cars(planned.train.cars) == "0:0::engine 1:7:B bike:carriage" && planned.car.number == "7"
                       && planned.train.id == "R 2"
                       && cars(now.train.cars) == "0:0::engine 1:7:B bike:carriage 2:8:WR:carriage"
                       && now.car.index == 2 && now.car.number == "8" && past.car.number.isEmpty()
                       && alone.train.id.isEmpty() && alone.train.cars.isEmpty() && alone.car.number == "8"
                       && alone.car.tags == "WR" && alone.car.kind == "carriage",
               "a train's cars (its plan's, else the frame's now), a Car display's car among them, a standing "
               "train's car alone: " + cars(planned.train.cars) + " | " + cars(now.train.cars) + " | "
                       + cars({alone.car}));
    // A platform's trains (task 03): each once, by its next time there (its
    // arrival until it arrives, then its departure), its booked arrival and
    // departure there; the first two with their cars, the rest none; no
    // departures or arrivals lists. A station's rows have no cars.
    in.trains[0].vehicles = {loco};
    in.trains[2].vehicles = {coach};
    const auto trains = [&cars](const QVector<Ui::DisplayDocument::Row> &list) {
        QStringList text;
        for (const Ui::DisplayDocument::Row &row : list)
            text << row.time + " " + row.id + " " + row.arrives + "-" + row.departs
                            + (row.delay.isEmpty() ? QString() : " +" + row.delay) + " [" + cars(row.cars) + "]";
        return text.join(", ");
    };
    const Ui::DisplayDocument::Data atTen = Ui::RouteDisplays::data(Input::Platform, nearA, tracks.db, &in, nullptr, 36000);
    const Ui::DisplayDocument::Data atStanding =
            Ui::RouteDisplays::data(Input::Platform, nearA, tracks.db, &in, &frame, 37000);
    const Ui::DisplayDocument::Data stationTen = Ui::RouteDisplays::data(Input::Station, nearA, tracks.db, &in, nullptr, 36000);
    test.check(atTen.platform == "1" && atTen.departures.isEmpty() && atTen.arrivals.isEmpty()
                       && trains(atTen.trains) == "10:00 R 1 -10:00 [0:0::engine], "
                                                  "10:10 R 2 10:10-10:12 [0:0::engine 1:7:B bike:carriage], "
                                                  "11:00 R 3 11:00- []"
                       && trains(atStanding.trains) == "10:12 R 2 10:10-10:12 +4 [0:0::engine 1:7:B bike:carriage], "
                                                       "11:00 R 3 11:00- [0:7:B bike:carriage]"
                       && !stationTen.departures.isEmpty() && stationTen.departures[0].cars.isEmpty()
                       && stationTen.departures[1].arrives == "10:10" && stationTen.departures[1].departs == "10:12",
               "a platform's trains, each once in the order they come, the next two with their cars; a station's "
               "rows without: " + trains(atTen.trains) + " | " + trains(atStanding.trains));
    const Ui::DisplayDocument::Data station = Ui::RouteDisplays::data(Input::Station, nearB, tracks.db, &in, nullptr, 36000);
    const Ui::DisplayDocument::Data clock = Ui::RouteDisplays::data(Input::Clock, nearB, tracks.db, &in, nullptr, 36000);
    test.check(station.station == "Beta" && station.platform.isEmpty() && station.departures.isEmpty()
                       && rows(station.arrivals) == "10:16 R 1 Alpha> 2, 10:33 R 2 Beta>Opole 2"
                       && clock.departures.isEmpty() && clock.arrivals.isEmpty(),
               "a station's lists (none for a clock): " + rows(station.departures) + " | " + rows(station.arrivals));
}

// The redraws of a frame (step 5): at most the budget and one load, never
// drawn first, then the longest overdue, a farther display as if due later.
void checkRedraws(TokenTest::Suite &test) {
    using Due = Ui::RouteDisplays::Due;
    const qint64 never = std::numeric_limits<qint64>::max() / 2;
    const std::vector<Due> due = {{100, 0.0f, false}, {never, 300.0f, true}, {500, 10.0f, false},
                                  {1500, 200.0f, false}, {never, 20.0f, true}};
    const std::vector<int> two = Ui::RouteDisplays::redraws(due, 2);
    const std::vector<int> all = Ui::RouteDisplays::redraws(due, 10);
    test.check(two == std::vector<int>{4, 2} && all == std::vector<int>{4, 2, 0, 3},
               "a frame's redraws: the budget, one load (the nearer), the overdue, the nearer");
}

}

// The documents' paths (task scripting 02's file access, the user's
// 2026-11-03): down from their folder or from a root, no `..`; the files
// documents may read; fonts only TSRE's; Lua's rmlui without LoadFontFace
// and CreateContext.
void checkPaths(TokenTest::Suite &test, const QString &root) {
    const auto make = [](const QString &path) {
        QDir().mkpath(QFileInfo(path).path());
        QFile file(path);
        if (file.open(QIODevice::WriteOnly))
            file.write("body { }\n");
    };
    const QString route = root + "/ROUTES/R", trainset = root + "/TRAINS/TRAINSET";
    make(route + "/DISPLAYS/a.rml");
    make(route + "/DISPLAYS/sub/b.rcss");
    make(route + "/secret.rcss");
    make(trainset + "/COMMON/DISPLAYS/c.rml");
    make(trainset + "/T/DISPLAYS/t.rml");
    const QString routeShape = route + "/SHAPES/s.s", carShape = trainset + "/T/t.s";
    const SimisDocument::Roots routeRoots = ShapeDisplays::roots(routeShape), carRoots = ShapeDisplays::roots(carShape);
    test.check(routeRoots.game == root && routeRoots.vehicle.isEmpty() && carRoots.game == root
                       && carRoots.vehicle == trainset + "/T" && carRoots.route == Game::routeFolder(),
               "a display's roots: its game folder, a trainset's folder for [[Vehicle]], the route for [[Route]]");

    const auto document = [&root](const QString &shape, const QString &written) {
        QString problem;
        const QString path = ShapeDisplays::documentFile(shape, written, &problem);
        return path.isEmpty() ? "refused: " + problem : path.mid(root.size());
    };
    const QStringList documents = {document(routeShape, "a.rml"), document(routeShape, "sub/b.rcss"),
                                   document(routeShape, "[[Here]]/a.rml"),
                                   document(routeShape, "[[Trainset]]/COMMON/DISPLAYS/c.rml"),
                                   document(carShape, "[[Vehicle]]/DISPLAYS/t.rml")};
    test.check(documents == QStringList{"/ROUTES/R/DISPLAYS/a.rml", "/ROUTES/R/DISPLAYS/sub/b.rcss",
                                        "/ROUTES/R/DISPLAYS/a.rml", "/TRAINS/TRAINSET/COMMON/DISPLAYS/c.rml",
                                        "/TRAINS/TRAINSET/T/DISPLAYS/t.rml"},
               "the .sd's Document: in its DISPLAYS folder and down, or from a root: " + documents.join(", "));
    const QStringList refused = {document(routeShape, "../secret.rcss"), document(routeShape, "sub/../a.rml"),
                                 document(routeShape, route + "/DISPLAYS/a.rml"),
                                 document(routeShape, "[[Vehicle]]/DISPLAYS/t.rml"),
                                 document(routeShape, "[[SameName]]")};
    test.check(refused[0].contains("'..'") && refused[1].contains("'..'") && refused[2].contains("absolute")
                       && refused[3].contains("no vehicle") && refused[4].contains("unknown root"),
               "the .sd's Document refused: `..`, an absolute path, [[Vehicle]] for a route's shape, [[SameName]]: "
                       + refused.join(" | "));
    QString noRoute;
    const QString routed = SimisDocument::resolve(u"[[Route]]/DISPLAYS/a.rml", route + "/DISPLAYS/x.rml",
                                                  {root, {}, route}, nullptr, SimisDocument::Rule::Documents);
    const bool unrouted = SimisDocument::resolve(u"[[Route]]/a.rml", route + "/DISPLAYS/x.rml", {root, {}, {}},
                                                 &noRoute, SimisDocument::Rule::Documents)
                                  .isEmpty();
    test.check(routed == route + "/DISPLAYS/a.rml" && unrouted && noRoute.contains("no route")
                       && SimisDocument::resolve(u"../secret.rcss", route + "/DISPLAYS/x.rml", {root, {}, {}})
                                  == route + "/secret.rcss",
               "[[Route]] in a document's path, told without a route; the includes keep `..`: " + noRoute);

    // Shared documents (the user, 2026-11-29): an .sd's plain name its
    // shape's folder lacks, or on a shape with no such folder (GLOBAL); the
    // shape's own first; their roots the game being run's.
    const QString book = ShapeDisplays::sharedDocument("timetable");
    make(trainset + "/U/DISPLAYS/timetable.rml");
    const QString globalShape = root + "/GLOBAL/SHAPES/g.s";
    QString noFolder;
    const QStringList sharedFiles = {ShapeDisplays::documentFile(carShape, "timetable.rml"),
                                     ShapeDisplays::documentFile(routeShape, " timetable.rml"),
                                     ShapeDisplays::documentFile(globalShape, "timetable.rml"),
                                     ShapeDisplays::documentFile(trainset + "/U/u.s", "timetable.rml"),
                                     ShapeDisplays::documentFile(carShape, "sub/timetable.rml"),
                                     ShapeDisplays::documentFile(carShape, "[[Here]]/timetable.rml"),
                                     ShapeDisplays::documentFile(globalShape, "none.rml", &noFolder)};
    const SimisDocument::Roots bookRoots = ShapeDisplays::roots(book);
    test.check(!book.isEmpty() && sharedFiles[0] == book && sharedFiles[1] == book && sharedFiles[2] == book
                       && sharedFiles[3] == trainset + "/U/DISPLAYS/timetable.rml"
                       && sharedFiles[4] == trainset + "/T/DISPLAYS/sub/timetable.rml"
                       && sharedFiles[5] == trainset + "/T/DISPLAYS/timetable.rml" && sharedFiles[6].isEmpty()
                       && noFolder.contains("no DISPLAYS folder") && bookRoots.game == Game::root
                       && bookRoots.vehicle.isEmpty() && bookRoots.route == Game::routeFolder(),
               "the .sd's Document by a plain name: the shape's own, else a shared one (a GLOBAL shape's too); a "
               "path or a root never shared; a shared one's roots the game being run's: " + sharedFiles.join(", "));

    // RmlUi's paths, the files read.
    Ui::Runtime *runtime = Ui::Runtime::get();
    QTemporaryDir elsewhere;
    make(elsewhere.filePath("x.rcss"));
    const bool before = !runtime->reads(route + "/DISPLAYS/a.rml");
    runtime->loadsFrom(route + "/DISPLAYS/a.rml");
    const auto joined = [](const QString &document, const QString &written) {
        Rml::String out;
        Rml::GetSystemInterface()->JoinPath(out, document.toStdString(), written.toStdString());
        return QString::fromStdString(out);
    };
    const QString doc = route + "/DISPLAYS/a.rml";
    const QStringList joins = {joined(doc, "sub/b.rcss"), joined(doc, "[[Trainset]]/COMMON/DISPLAYS/c.rml"),
                               joined(doc, "blue.png"), joined(doc, route + "/DISPLAYS/sub/b.rcss")};
    test.check(joins == QStringList{route + "/DISPLAYS/sub/b.rcss", trainset + "/COMMON/DISPLAYS/c.rml",
                                    route + "/TEXTURES/blue.png", route + "/DISPLAYS/sub/b.rcss"},
               "a document's paths joined: down from it, from a root, a picture from TEXTURES, an absolute path "
               "where documents read: " + joins.join(", "));
    const QStringList outside = {joined(doc, "../secret.rcss"), joined(doc, "../TEXTURES/blue.png"),
                                 joined(doc, elsewhere.filePath("x.rcss"))};
    test.check(std::all_of(outside.cbegin(), outside.cend(), [](const QString &path) { return path.isEmpty(); }),
               "a document's paths refused: `..`, a picture's `..`, an absolute path elsewhere: " + outside.join(", "));
    // A shared document's: its own folder's, the game being run's roots.
    const QString savedRoot = Game::root;
    Game::root = root;
    const QString bookFolder = QFileInfo(book).absolutePath();
    const QStringList sharedJoins = {joined(book, "timetable.lua"), joined(book, "timetable-paper.png"),
                                     joined(book, "[[Textures]]/k/p.png"), joined(book, "../displays/timetable.lua"),
                                     joined(book, "[[Vehicle]]/p.png"), joined(bookFolder + "/", "[[Textures]]/k/p.png")};
    Game::root = savedRoot;
    test.check(sharedJoins[0] == bookFolder + "/timetable.lua" && sharedJoins[1] == bookFolder + "/timetable-paper.png"
                       && sharedJoins[2] == root + "/TEXTURES/k/p.png" && sharedJoins[3].isEmpty()
                       && sharedJoins[4].isEmpty() && sharedJoins[5] == root + "/TEXTURES/k/p.png",
               "a shared document's paths: down from its folder (its pictures too), a root in the game being run "
               "(from its folder too: RmlUi's base for pictures); no `..`, no [[Vehicle]]: " + sharedJoins.join(", "));

    QFile::copy(runtime->folder() + "/fonts/NotoSans-Regular.ttf", route + "/DISPLAYS/f.ttf");
    Rml::FileInterface *files = Rml::GetFileInterface();
    const auto opens = [files](const QString &path) {
        const Rml::FileHandle handle = files->Open(path.toStdString());
        if (handle)
            files->Close(handle);
        return handle != 0;
    };
    test.check(before && runtime->reads(trainset + "/T/DISPLAYS/t.rml") && opens(route + "/DISPLAYS/sub/b.rcss")
                       && opens(runtime->folder() + "/base.rcss") && !opens(elsewhere.filePath("x.rcss")),
               "files read in a loaded document's game folder and TSRE's UI folder, not elsewhere (Lua's "
               "context:LoadDocument's too)");
    // A link the user put in the game folder (task scripting 07: MaSzyna's
    // dynamic/ in TRAINS/TRAINSET): read through it as the game's, its
    // target not around it.
    QDir(elsewhere.path()).mkpath("pkp/DISPLAYS");
    make(elsewhere.filePath("pkp/DISPLAYS/x.rml"));
    const QString link = trainset + "/pkp";
    const bool linked = QFile::link(elsewhere.filePath("pkp"), link);
    test.check(linked && runtime->reads(link + "/DISPLAYS/x.rml") && opens(link + "/DISPLAYS/x.rml")
                       && !opens(elsewhere.filePath("pkp/DISPLAYS/x.rml")) && !opens(elsewhere.filePath("x.rcss"))
                       && joined(link + "/DISPLAYS/x.rml", "../../../../secret.rcss").isEmpty(),
               "a link in the game folder read through, as the game's; its target not around it, no `..`");
    // A font only as TSRE loads it (Runtime::loadFont; its own, the same
    // face again here): not opened otherwise, as an @font-face does.
    const QString own = runtime->folder() + "/fonts/NotoSans-Regular.ttf";
    test.check(!opens(own) && !opens(route + "/DISPLAYS/f.ttf") && !Rml::LoadFontFace(own.toStdString())
                       && runtime->loadFont(own),
               "font files opened only while TSRE loads them: not by a document (@font-face), its own or content's");

    lua_State *L = runtime->lua().lua();
    lua_getglobal(L, "rmlui");
    lua_getfield(L, -1, "LoadFontFace");
    const bool noFonts = lua_isnil(L, -1);
    lua_pop(L, 1);
    lua_getfield(L, -1, "CreateContext");
    const bool noContexts = lua_isnil(L, -1);
    lua_pop(L, 1);
    lua_getfield(L, -1, "RegisterTag");
    const bool tags = lua_isfunction(L, -1);
    lua_pop(L, 2);
    test.check(noFonts && noContexts && tags, "Lua's rmlui without LoadFontFace and CreateContext, RegisterTag kept");
}

namespace {

// Platform numbers and edges read from platform names (PRUDNIK's forms):
// the first number the platform's, the second its edge.
void checkPlatformNumbers(TokenTest::Suite &test) {
    struct Case {
        const char *name, *platform, *edge;
    };
    const Case cases[] = {
        {"Zawiercie p3t7", "3", "7"},
        {"Myslowice p3_t4", "3", "4"},
        {"Opole Gl Peron 2 Tor 2", "2", "2"},
        {"Dytmarow Peron 1", "1", ""},
        {"Kedzierzyn-Kozle Peron 1A", "1A", ""},
        {"JSA tor 26", "26", ""},
        {"Dabrowa Z Towarowa tor105", "105", ""},
        {"Zawiercie Tow tor 4d", "4d", ""},
        {"Sosnowiec Jezor t3", "3", ""},
        {"Prudnik Towarowy 3", "3", ""},
        {"Raszowa Peron", "", ""},
    };
    QStringList wrong;
    for (const Case &c : cases) {
        const StationPlatforms::Numbers n = StationPlatforms::numbers(QString::fromUtf8(c.name));
        if (n.platform != QLatin1String(c.platform) || n.edge != QLatin1String(c.edge))
            wrong << QString("%1: %2/%3").arg(c.name, n.platform, n.edge);
    }
    test.check(wrong.isEmpty(), "platform numbers and edges read from platform names " + wrong.join(", "));
}

}

int TsreTests::runDisplaysSuite(bool verbose) {
    TokenTest::Suite test{"[tests:displays]", verbose};
    const QString folder = QDir::current().filePath(QString("appdata/") + Game::AppDataVersion + "/ui");
    const bool started = Ui::Runtime::start(folder);
    test.check(started, "RmlUi starts with TSRE's UI folder");
    if (!started)
        return test.finish();
    QTemporaryDir temporary;
    const QString path = temporary.filePath("display.rml");
    QFile file(path);
    file.open(QIODevice::WriteOnly);
    file.write(Document);
    file.close();
    const QString extraPath = temporary.filePath("extra.rml");
    QFile extraFile(extraPath);
    extraFile.open(QIODevice::WriteOnly);
    extraFile.write(ExtraDocument);
    extraFile.close();
    const QString trainPath = temporary.filePath("train.rml");
    QFile trainFile(trainPath);
    trainFile.open(QIODevice::WriteOnly);
    trainFile.write(TrainDocument);
    trainFile.close();
    const QString functionsPath = temporary.filePath("functions.rml");
    QFile functionsFile(functionsPath);
    functionsFile.open(QIODevice::WriteOnly);
    functionsFile.write(FunctionsDocument);
    functionsFile.close();
    const QString carPath = temporary.filePath("car.rml");
    QFile carFile(carPath);
    carFile.open(QIODevice::WriteOnly);
    carFile.write(CarDocument);
    carFile.close();
    const QString engPath = temporary.filePath("eng.rml");
    QFile engFile(engPath);
    engFile.open(QIODevice::WriteOnly);
    engFile.write(EngDocument);
    engFile.close();
    const auto write = [&](const QString &name, const char *content) {
        const QString file = temporary.filePath(name);
        QFile out(file);
        out.open(QIODevice::WriteOnly);
        out.write(content);
        return file;
    };
    const QString devicePath = write("device.rml", DeviceDocument);
    const QString keysPath = write("keys.rml", KeysDocument);
    const QString viewPath = write("view.rml", ViewDocument);
    const QString luaDataPath = write("lua-data.rml", LuaDataDocument);
    const QString bookDataPath = write("book-data.rml", BookDataDocument);
    const QString presetPath = write("preset.rml", PresetDocument);
    const QString gamePath = write("game.rml", GameDocument);
    const QString clipPath = write("clip.rml", ClipDocument);
    const QString gradientPath = write("gradients.rml", GradientDocument);
    const QString environmentPathA = write("environment-a.rml", EnvironmentDocumentA);
    const QString environmentPathB = write("environment-b.rml", EnvironmentDocumentB);
    const QByteArray manyDocument = manyMasksDocument();
    const QString manyPath = write("clip-many.rml", manyDocument.constData());
    write("impostor.rml", ImpostorTemplate);
    const QString impostorPath = write("own-template.rml", ImpostorDocument);
    // A route's document and its picture, in their folders.
    QDir(temporary.path()).mkpath("ROUTES/R/DISPLAYS");
    QDir(temporary.path()).mkpath("ROUTES/R/TEXTURES");
    QImage blue(8, 8, QImage::Format_RGBA8888);
    blue.fill(QColor(0, 0, 255));
    blue.save(temporary.filePath("ROUTES/R/TEXTURES/blue.png"));
    const QString picturePath = temporary.filePath("ROUTES/R/DISPLAYS/picture.rml");
    QFile pictureFile(picturePath);
    pictureFile.open(QIODevice::WriteOnly);
    pictureFile.write(PictureDocument);
    pictureFile.close();

    checkPlatformNumbers(test);
    checkSdBlocks(test, temporary.path());
    checkViewSurfaces(test, temporary.path());
    checkShare(test, temporary.path());
    checkPaths(test, temporary.path());
    checkRouteData(test);
    checkCarDoors(test);
    checkRedraws(test);
    checkEngValues(test);
    checkPowerValues(test);
    checkSquareHits(test);
    checkOpenGl(test, path, extraPath, trainPath, functionsPath, picturePath, carPath, engPath, devicePath, keysPath,
                viewPath, luaDataPath, bookDataPath);
    checkLuaEnvironments(test, environmentPathA, environmentPathB);
    checkOpenGlClipMasks(test, clipPath, manyPath);
    checkOpenGlGradients(test, gradientPath);
    checkDisplayFocus(test);
    checkDeviceStart(test, presetPath, impostorPath);
    checkDeviceGame(test, gamePath);
    checkRhi(test, path, viewPath, clipPath, manyPath, gradientPath);

    Ui::Runtime::stop();
    RhiContext::shutdown();
    return test.finish();
}
