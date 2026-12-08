# Displays: departure boards, platform screens and train displays

*Wersja polska: [Wyświetlacze](displays.pl.md).*

A **display** shows a live document on a shape: a station's departures
board, a platform screen with the next train and a clock, a train's
destination display, the LED panel by a coach's door. TSRE draws the
document into a texture and the shape shows it, by day and by night, in the
route editor's 3D view, while the simulation runs and in the Shape Viewer.

A document is an [RmlUi](https://mikke89.github.io/RmlUiDoc/) file
(`.rml`): HTML-like markup styled with CSS-like rules. TSRE fills its data
(the clock, a station's departures and arrivals, a train's data) and draws
it again as often as the display asks.

The examples are TSRE's own (section 10); their documents are worth
opening beside this guide.

## 1. Two kinds of display

| Kind | What it is | Use it when |
| --- | --- | --- |
| **Texture replacement** | One of the shape's texture images (by its file name) is replaced, the whole of it, by the document. Every part of the shape that uses that image shows the document. | The display area has a texture of its own: a board's face, a train's destination display texture. |
| **Square** | A flat rectangle TSRE adds to the shape, hung on one of its matrices, with a place, a turn and a size. It moves with that matrix (doors, pantographs). | The display area is painted inside a shared texture (an atlas), or a display goes where the shape has none. |

A texture replacement draws the document over the **whole texture**: lay
the document out as the shape maps the texture. Areas of a texture (UV
rectangles) are not supported.

![A departures board, its texture replaced by a document, Surface Paper: shaded by the platform's roof](images/displays-board.jpg)

![The same board with Surface Glass: the document's own colours (section 8)](images/displays-board-glass.jpg)

## 2. Add a display to a station shape

The departures board `ORB_Tpo4` has its own texture for its face,
`ORB_Tpo_ODJAZDY.ACE`.

1. Put the document in the route's `DISPLAYS` folder:
   `ROUTES/<route>/DISPLAYS/odjazdy.rml`.
2. Add a block to the shape's `.sd` file (`ROUTES/<route>/SHAPES/ORB_Tpo4.sd`),
   inside its `shape ( … )` block:

   ```
   ESD_TSREDisplay (
       Document ( "odjazdy.rml" )
       Image ( "ORB_Tpo_ODJAZDY.ACE" )
       Resolution ( 512 1024 )
       Surface ( Paper )
       RefreshRate ( 5 )
       Input ( Station )
   )
   ```
3. Open the route. Where the board stands, TSRE finds the nearest platform
   and its station, and the board lists the station's trains. Run the
   simulation (or an Open Rails timetable) to fill it.

A screen on a hanging clock whose LCD is painted in a shared texture takes
squares instead, one for the screen and one for the clock beside it:

```
ESD_TSREDisplay (
    Document ( "peron_lcd.rml" )
    ShapeHierarchy ( "MAIN" )
    Position ( -0.207 0.414 0.228 )
    Rotation ( 8.4 -90 0 )
    Size ( 0.935 0.670 0 )
    Resolution ( 700 500 )
    Surface ( Glass )
    RefreshRate ( 5 )
    Input ( Platform )
)
ESD_TSREDisplay (
    Document ( "zegar.rml" )
    ShapeHierarchy ( "MAIN" )
    Position ( -0.207 0.414 -0.4665 )
    Rotation ( 8.4 -90 0 )
    Size ( 0.454 0.670 0 )
    Resolution ( 340 500 )
    Surface ( Glass )
    RefreshRate ( 1 )
    Input ( Clock )
)
```

The clock changes every second, the screen every few: apart, only the
small clock is drawn every second, and all the route's clocks share one
document (`Input ( Clock )` has no platform to tell them apart).

![A platform screen: one of the clock LCD's two squares; the next train, IC 108, and its cars](images/displays-platform.jpg)

## 3. Add a display to a train

A car's displays are defined the same way, in its shape's `.sd`, with the
documents in the trainset's `DISPLAYS` folder
(`TRAINS/TRAINSET/<folder>/DISPLAYS`). With `Input ( Train )` the document
gets the train the car runs in: the simulation gives each car its train.
With `Input ( Car )` it gets the car as well, its number above all, and
each car has a document of its own (section 6).

The Z2B coach (`PKP_Z2B-OR/PKPIC_B11mnouz-70082.sd`) has four squares: two
on the body over the painted LED panels, and two on door leaves, which
slide with the doors:

```
ESD_TSREDisplay (
    Document ( "z2_drzwi.rml" )
    ShapeHierarchy ( "DOOR_B" )
    Position ( 0.076 -0.625 0 )
    Rotation ( 0 90 0 )
    Size ( 0.5 0.135 0 )
    Resolution ( 624 168 )
    Surface ( Glass )
    RefreshRate ( 1 )
    Input ( Car )
)
```

`Position` is in the matrix's own space: here 7.6 cm out from the door
leaf's origin and 62.5 cm below it.

![A coach's panels with its own number and class (21, 2; Input Car): on the body, and on the open door leaf](images/displays-coach.jpg)

The EN75 (`KS_EN75`) has a texture holding only its destination displays,
`EN75_wyswietlacz.ace`: a texture replacement, with the document drawing
the front and side bands where the shape maps them.

![An EMU's destination display (the Shape Viewer's sample train)](images/displays-emu.jpg)

## 4. The `.sd` block

One `ESD_TSREDisplay ( … )` block per display, inside the `.sd`'s
`shape ( … )` block, each value a named entry. Names are not case
sensitive. The `.sd` must be a text (Unicode) file.

| Entry | Values | Meaning |
| --- | --- | --- |
| `Document` | `"file.rml"` | The document, in the route's or the trainset's `DISPLAYS` folder; a subfolder is allowed (`"boards/odjazdy.rml"`), and so is a root (`"[[Trainset]]/PKP_COMMON/DISPLAYS/ic.rml"`: one document for many trainsets; section 5, Paths). A plain name the folder lacks is a shared document (section 5, Shared documents). Required. |
| `Image` | `"name.ace"` | A texture replacement: the texture image, as the shape's `images` list names it (no folder). |
| `ShapeHierarchy` | `"MATRIX"` | A square: the matrix it hangs on. Optional: the shape's root. |
| `Position` | `x y z` | A square: its centre, metres, in that matrix's space. |
| `Rotation` | `x y z` | A square: degrees about x, then y, then z. Before it, a square lies in the x–y plane facing +z. Optional. |
| `Size` | `w h 0` | A square: width and height in metres (the third value is always 0). |
| `Resolution` | `w h` | The document's size in pixels. Optional for `Image` (the texture's size); a square's default is 512 × 256. Keep the square's proportions. |
| `Surface` | `Glass` or `Paper` | `Glass` shines as drawn at any hour (a screen, an LED panel); `Paper` is lit by the scene, dark at night unless a lamp reaches it. Optional: a replaced texture keeps its parts' own material; a square is `Glass`. |
| `RefreshRate` | `n` | Seconds between redraws: `5` draws it every 5 seconds, `0.5` twice a second. `0` draws it once. |
| `Input` | `Platform`, `Station`, `Train`, `Car` | What the document gets besides the clock (section 6). Optional: the clock only. `Clock` is read as the same. `Eng` is kept for a vehicle's own data, later: for now the clock only, and a message. |
| `Share` | `Object`, `Station`, `Platform`, `Train`, `Car`, `Route` | How far one document goes (section 5, Sharing): one for each placed object (a car's display: each car), station, platform line, train or car; `Route` as without it. It only splits: a station's board never shows another station's departures. Optional: as its `Input`. |

A block needs a `Document`, and either an `Image` or a `Position` and a
`Size`; otherwise it is left out (and reported, section 9).

The positions are in an S file's axes (+x the shape's right) for every
model the `.sd` sits beside, `.e3d` too, so a display stays in place when
the model is replaced. Values taken from Blender or a glTF (+x the
model's left) can be written as they are, with one line
`ESD_TSREAxes ( glTF )` in the `.sd`'s `shape ( … )` block.

## 5. Writing documents

- **The data model:** the document's body binds the data model `display`:
  `<body data-model="display">`. Texts are `{{station}}`, lists
  `data-for="row, i : departures"`, conditions `data-if="…"`, and any
  attribute or style can be bound (`data-attr-src`, `data-style-…`). See
  RmlUi's data bindings documentation.
- **Fonts:** a document names one of TSRE's families
  (`font-family: "Liberation Sans"`); fonts of your own (a font file,
  `@font-face`) are not read yet.
  - `Noto Sans` (regular, bold, italic, bold italic): TSRE's UI font.
  - `Noto Sans Mono` (regular, bold): every character 0.6 em wide (whole
    pixels: 32 px at `font-size: 53px`), for text on a grid, as an LCD's
    modules (the light board example).
  - `Liberation Sans`, `Liberation Serif` (regular, bold): Arial's and
    Times New Roman's widths (MaSzyna's screens); paper timetables.
  - `DejaVu Sans` (regular, bold): Verdana's stand-in; arrows and symbols.
  - `DINish`, `DINish Condensed` (regular, bold): DIN 1451 lettering;
    narrow cells.
  - `DSEG7 Classic` (regular, bold), `DSEG14 Classic`: segment readouts.
    `8` (DSEG7) and `~` (DSEG14) light every segment and `!` is a blank
    digit: a dim line of them under the lit one shows the unlit segments.
  - `Doto` (black): a 5 × 7 dot matrix, for LED boards.
  - `PxPlus IBM VGA 8x16`: VGA and DOS screens.
  - `Pixellari`: pixel lettering (MaSzyna's screens).
  - `Noto Emoji`: pictograms (♿ ⚠ 🚲 🚻 🛗 🅿 🧳 🚆).

  Text is kerned (`font-kerning: none` turns it off). A character the
  family lacks is drawn from DejaVu Sans, then Noto Emoji: arrows, symbols
  and pictograms work in Noto Sans text. Italic text in a family without
  an italic face is its upright face, slanted.
- **Pictures:** an `<img src="…">` or a `decorator: image(…)` is read from
  the asset's **texture folder**, as its shapes' textures are: the route's
  `TEXTURES` for a route's document, the trainset's own folder for a
  train's. Formats: ACE, DDS, PNG, JPG, BMP, TGA. Pictures load in the
  background; a display drawn before its pictures arrive is drawn again
  as soon as they are there. A picture is drawn as its file stores it, top
  row first; MaSzyna's DDS pictures are stored bottom row first, so a
  document turns one over: `transform: scale(1, -1)`.
- **Gradients and clipping:** `decorator: linear-gradient(…)`,
  `radial-gradient(…)`, `conic-gradient(…)` and their `repeating-` forms
  are drawn as in CSS (an angle or `to right`, `circle at 50% 60%`,
  `from 225deg`; up to 16 colour stops), and RmlUi's own
  `vertical-gradient` and `horizontal-gradient`. An element's
  `overflow: hidden` clips its content even when the element is turned
  (`transform`) or rounded (`border-radius`). Not drawn yet: `box-shadow`;
  `filter`, `backdrop-filter` and `mask-image` are ignored (the element is
  drawn as without them).
- **Stylesheets and scripts** (`.rcss`, `.lua`) are read next to the
  document.
- **Paths:** a path in a document (a stylesheet, a script, a picture) and
  the `.sd`'s `Document` go down from their folder (the document's, a
  picture's texture folder, the `DISPLAYS` folder) or start with a root,
  as vehicle files' includes do: `[[Game]]` (the game folder),
  `[[Trains]]`, `[[Trainset]]` (`TRAINS/TRAINSET`), `[[Global]]`,
  `[[Sound]]`, `[[Route]]` (the route being run or edited), `[[Vehicle]]`
  (a train's: its trainset's folder) and `[[Here]]` (the same as none).
  For example `<link type="text/rcss" href="[[Trainset]]/PKP_COMMON/DISPLAYS/ic.rcss"/>`.
  Do not use `..` or absolute paths: `..` is refused, and a document reads
  nothing outside the game folder, TSRE's UI folder and the shared folder
  it lies in.
- **Shared documents:** a plain `Document` name (`"timetable.rml"`: no
  folder, no root) that the route's or the trainset's `DISPLAYS` folder
  lacks is looked up in TSRE's `assets/displays` folder (yours: documents
  you download or write for every game folder; TSRE does not ship it),
  then in TSRE's own `appdata/<version>/ui/displays`: the timetable book,
  `timetable.rml`; Nebula, `nebula.rml`, a screen that crashed and
  rebooted onto a desktop to touch (1280 × 800, `RefreshRate ( 0.05 )`; a
  test of displays, touch and keys); and a cab radio's panel, `koliber.rml` (`Input ( Eng )`,
  512 × 128: the radio switch's `cabRadio`, its channel and volume; a
  square of 4:1 or a screen's texture, for example
  `Document ( "koliber.rml" ) Image ( "radio.ace" ) Resolution ( 512 128 )
  Surface ( Glass ) Input ( Eng )`). A shape outside a route and a trainset (`GLOBAL`)
  takes them too, and a document of your own in `DISPLAYS` always comes
  first. In a shared document, paths go down from its own folder
  (pictures too), roots name the game being run (`[[Textures]]`,
  `[[Game]]`, `[[Route]]`…), and `[[Vehicle]]` is refused: there is no
  one vehicle.
- **Looked at closer:** a player looks at a display closer with E: in a
  cab the one under the mouse, walking a square within 10 m that the
  view's middle aims at. The camera goes in front of it, the display 60 %
  of the view's width (85 % of its height for a tall one); a display too
  small for that from 0.25 m is zoomed. E held takes the camera out: let
  go before 30 % of the way it goes back to the display, after that on out
  (as Esc); Esc back. While looked at, the document gets the keys first: RmlUi's
  `keydown` and `keyup` on its body (`onkeydown`, comparing
  `event.parameters.key_identifier` with `rmlui.key_identifier.X`), and
  text typed into a focused text field. A key its handler stops
  (`event:StopPropagation()`) goes no further; any other works as before
  (the driving keys). E tapped is the document's too (typed into a field);
  E held takes the camera out. Esc is never the document's.
- **Touch:** the mouse works a display as a touch screen: in a cab the one
  under the mouse, walking the one looked at (the pointer let go while
  looking, taken again after). RmlUi's mouse events: `onmousedown`,
  `onmouseup`, `onclick`, `onmousemove`, hover (`:hover`), the wheel.
- **Sharing:** displays showing the same document, with the same inputs
  (the same platform, station or train) at the same resolution, share one
  texture: a station's boards, a train's cars. They share the document too:
  one picture, one Lua state. A display with no input of its own (a clock,
  a ticket machine's screen) is one document for all its placements unless
  its `.sd` block says `Share`: `Share ( Object )` one for each placed
  object (two ticket machines, two desktops), `Station` one for each
  station, `Platform` each platform line, `Train` each train, `Car` each
  car. `Train` and `Car` split only cars' displays, `Station` and
  `Platform` only placed objects'.
- **Redraws:** a display is drawn again when its `RefreshRate` says, while
  it is in view. At most `Display redraws per frame` documents
  (`core.rendering.displayRedraws`, Settings, default 2) are drawn in one
  frame, one of them loading: the longest waiting first, nearer ones
  before farther ones. A redraw takes the CPU 1 to 2.5 ms with QRhi, 2.5 to 3 ms
  with OpenGL (a Steam Deck, 2026-11-03): keep what changes every second (a
  clock) small and in a document of its own, and give the rest a slower
  `RefreshRate`.
- **Out of view:** a document's texture is freed when none of its
  displays has been drawn for `Display textures kept out of view`
  (`core.rendering.displayKeepUnseen`, Settings, default 60 seconds; 0
  keeps them), and drawn again when one comes back. For that first frame
  the shape shows its own texture (a square, nothing), as when a display
  is first seen.

### TSRE's functions

TSRE adds functions to documents' expressions, for what data binding
alone cannot do: formatting a time or a date, a countdown, switching
languages. Write `{{ value | function(arguments) }}`, or
`function(arguments)`; pipes chain. An empty value (data a train has not)
gives empty text, except with `default`.

| Function | Does | Example |
| --- | --- | --- |
| `format_time(pattern)` | A time (`HH:mm`) in a Qt time pattern. | `{{ row.time \| format_time('h:mm AP') }}` → `2:25 PM` |
| `format_date(pattern, language)` | `date` in a Qt date pattern; names of days and months in the language, English without one. | `{{ date \| format_date('dd.MM.yyyy') }}` → `02.11.2026`; `format_date('dddd', 'pl')` → `poniedziałek` |
| `pad(width, fill)` | Filled on the left (with `0` unless `fill` says). | `{{ day \| pad(2) }}` → `02` |
| `default(text)` | `text` where the value is empty. | `{{ row.platform \| default('-') }}` |
| `add_minutes(n)` | The time `n` minutes later. | `{{ row.time \| add_minutes(row.delay) }}`: the expected time |
| `minutes_until(clock)`, `minutes_until(clock, 'up')` | Minutes from the clock to a time, negative once passed; rounded down, or up with `'up'` (MaSzyna's terminals: 30 s left is 1 minute). | `{{ row.time \| add_minutes(row.delay) \| minutes_until(clock) }} min` |
| `countdown(clock)` | The time left from the clock to a time as `H:MM:SS`, empty once passed. | `{{ train.departs \| countdown(clock) }}` → `0:07:20` |
| `bit(mask)` | Whether a number has any of the mask's bits. | `data-if="eng.lamps1 \| bit(4)"` |
| `cycle(seconds, a, b, …)` | One of the values in turn by the clock, each for that many seconds. | `{{ clock \| cycle(4, 'Odjazdy', 'Departures') }}`; `data-if="clock \| cycle(4, true, false)"` |
| `has(word)` | Words separated by spaces hold the word: a car's tags. | `data-if="car.tags \| has('bike')"` |
| `seven_segment(place, places)` | The lit segments of one place of a seven-segment display, as class names `seg-a` to `seg-g` (`seg-dp`: a point): the value right-aligned on `places` places, `place` from 0 on the left; a number without its fraction and leading zeros, text as given (digits, `-`, letters such as `E`, `r`). Digits drawn in CSS without a font: each place an element holding seven segments, one rule per segment showing it (`.seg-a .a { display: block; }`). | `data-attr-class="'digit ' + (speed \| seven_segment(0, 3))"` |

The clock goes into `cycle` and `minutes_until` as `clock`: RmlUi works an
expression out again only when data in it changes. RmlUi's own functions
are there too: `to_upper`, `to_lower`, `format(decimals)`, `round`. A
display changing every few seconds (`cycle`, a countdown) needs a
`RefreshRate` to match.

### Lua

Data binding and TSRE's functions are enough for most documents; prefer
them where they do the job. A binding is evaluated again only when a value
in it changes, while Lua runs on every redraw, on the thread that draws the
frame, and all documents share one Lua state. Keep Lua for what they cannot
do, such as changing elements directly. A document may also run Lua
(RmlUi's Lua plugin): `<script src="file.lua"></script>` in its head, and
handlers in its elements. On each redraw TSRE sends the document a
`displayupdate` event, `event.parameters.time` being the clock's seconds
after midnight and `event.parameters.real` seconds of real time (the clock
RmlUi's animations run on, going on where the world's clock stands: the
editor, a pause; for a document's own animation):

```
<body data-model="display" ondisplayupdate="z2DrzwiUpdate(event, document)">
```

```
function z2DrzwiUpdate(event, document)
    local english = math.floor(event.parameters.time / 4) % 2 == 1
    document:GetElementById("pl"):SetClass("hidden", english)
    document:GetElementById("en"):SetClass("hidden", not english)
end
```

Each document's Lua runs in an environment of its own: its global
functions and values are its own, so two documents may use the same names,
and two copies of a document keep their own state. What it does not define
is read from the shared globals (Lua's libraries, `display`, `rmlui`).
Documents share on purpose through `_G` (`_G.name = value`, read as
`name`) or a module (`require`). Lua runs under a time limit. (This example,
z2_drzwi_lua.rml, is also there without Lua: z2_drzwi.rml does the same with
`cycle`.)

What the Lua reads and calls:

- **`display`**: the document's data (section 6) as Lua tables, the same
  names, lists from 1: `display.train.stops[1].station`, `display.eng.speed`,
  `display.train.cars[2].eng.doorsLeft`, `display.params.tex`,
  `display.device.on`, `display.clock`. Set before the document's Lua runs
  (its update, touches, keys), so no hidden elements bound to the data are
  needed. A value not published is `nil`.
- **TSRE's functions** (the table above) as Lua functions:
  `local f = require "tsre.document"`, then
  `f.minutes_until(stop.departs, display.clock, "up")`, `f.pad(day, 2)`,
  `f.cycle(display.clock, 3, true, false)`; the value first, then the
  arguments, as in an expression.
- **Shared Lua**: `require "displays.common"` (escaping text for RML,
  times as minutes, a value counting as on, pages as classes) and
  `require "displays.maszyna_table"` (MaSzyna's driver's timetable table:
  with `train.book`, every point of the path with its km, the line speed's
  changes and the traction)
  from TSRE; a pack's own modules in the user's `assets` folder
  (`assets/displays/x.lua` is `require "displays.x"`), TSRE's own found
  first.

## 6. What a document can read

Every document:

| Name | Value |
| --- | --- |
| `time` | The clock, `HH:mm` (the simulation's while it runs, else the route's). |
| `clock` | The clock in seconds after midnight, for `cycle` and `minutes_until`. |
| `date` | `yyyy-MM-dd`. |
| `hours`, `minutes`, `seconds` | Numbers, for clock hands (`data-style-transform`). |
| `year`, `month`, `day` | Numbers, for a date in another order (or `format_date`). |
| `sun` | The sun's elevation in degrees, negative below the horizon: `data-if="sun &lt; 0"` for a night look. |

With `Input ( Station )` (all the station's platforms), a station's
boards:

| Name | Value |
| --- | --- |
| `station` | The station's name. |
| `departures`, `arrivals` | Lists of rows, each by its own time; a stop already passed is left out. A train running through is in both. |

With `Input ( Platform )` (the nearest platform line within 300 m; a
square's readers stand 3 m in front of it), a platform's screen:

| Name | Value |
| --- | --- |
| `station`, `platform` | The station's name; the platform's. |
| `trains` | The platform's trains, a list of rows: each train once, in the order they come (by its arrival until it arrives, then by its departure), until it leaves (or arrives, where it ends here). |
| `row.cars` | The first two trains' cars from the front, as in `train.cars`; the others have none. |

A row, in either:

| Name | Value |
| --- | --- |
| `row.time` | The booked time: a departure's, an arrival's; a platform's train its next one there. |
| `row.arrives`, `row.departs` | Its booked arrival and departure there; empty where it starts or ends here. |
| `row.id` | The train's timetable name. |
| `row.category`, `row.number`, `row.name`, `row.operator`, `row.line` | The train's fields (section 7), empty where it has none. |
| `row.origin`, `row.destination` | Its own (section 7), else the stations of its first and last stops on the route (empty where it comes onto the route or leaves it here). |
| `row.platform` | The platform it stops at. |
| `row.delay` | Minutes late, empty on time. |
| `row.extra.<key>` | The user's own data (section 7), empty text for a key the train has not. |

With `Input ( Train )` (a car's display):

| Name | Value |
| --- | --- |
| `train.id` | Its timetable name. |
| `train.category`, `train.number`, `train.name`, `train.operator`, `train.line` | Its fields (section 7). |
| `train.origin`, `train.destination` | Its own, else the stations of its first and last stops. |
| `train.state` | `waiting` (not started), `standing` (at a station), `held` (stopped elsewhere), `running`, `approaching` (within 500 m of its next stop), `finished`; empty without the simulation. |
| `train.at` | The station it stands at. |
| `train.next` | The next stop it reaches (while standing, the one after). |
| `train.previous` | The station it left last. |
| `train.platform` | The platform it stands at, else its next stop's. |
| `train.departs`, `train.arrives` | Booked departure from where it stands (or its first stop while waiting); booked arrival at `next`. |
| `train.distance` | Metres to its next stop, where known. |
| `train.delay` | Minutes late. |
| `train.stops` | Its stops on the route, a list: `station`, `platform`, `arrives`, `departs` (booked), `passed` (left already); on a cab's (`Input ( Eng )`) display also `km`, `km_text`, `speed` (the line speed from there, m/s; -1 not known) and `speed_text` from `train.book`. |
| `train.extra.<key>` | The user's own data (section 7). |
| `train.cars` | Its cars from its front, as they are now (cars coupled or cut off), a list: `index` (from 0), `number`, `tags` (section 7), `kind` (`engine`, `carriage`, `freight`, `tender`), `name` (the vehicle's file name; a MaSzyna car's is its consist row, `<type>\|<skin>`, `218ma_a_p4\|sa132-006a`), `length` (its body, m; 0 not known), `doors` (its shape's doors, none until its shape is read: each `position`, its middle's distance in m from the car's end that leads, the way the train runs; `width` (m); `side`, `left` or `right` as the driver sees it, as the vehicle's `doorsLeft` and `doorsRight`), `maxSpeed` (its top speed, m/s; 0 not known: its file's `MaxVelocity`, a MaSzyna car's `.fiz` `Vmax`), `flipped` (it stands turned round in its consist: its front toward the consist's rear; with `train.reversed` it faces the way the train runs when both are the same). |
| `train.reversed` | It runs toward its last car (a driver at its rear cab, an odd number of reversals); `train.cars` stay listed from its consist's front. |
| `train.ahead` | A driven train's track ahead, as explore mode's track monitor shows it; `train.ahead.known` is false for any other train. `speed`, `projected`, `limit` (m/s) and `speed_text`, `projected_text`, `limit_text` (the user's units); `control` (`Auto Signal`, `Node : End Path`) and `why`; `gradient` (%, + uphill); `direction` (1 forward, 0, -1 back); `milepost` and `has_milepost` (the reading at its front); `metric_route`; `items` by distance, a list: `kind` (`signal`, `speed_signal`, `speed_post`, `milepost`, `station`, `reversal`, `switch`, `authority`), `distance` (m) and `distance_text`, `speed` (m/s, -1 none) and `speed_text` (both texts in the route's units, as on its signs), `speed_kind` (`standard`, `warning`, `zone_start`, `zone_end`), `aspect` (`clear_2` to `stop`, `permission`, `none`), `side` (a switch's `left` or `right`), `text` (a milepost's value), `exact` (false for a milepost repeating its value away from where it is exact, as hectometre posts carrying their km; the track monitor labels exact posts only), `length` (a station's platform), `enabled` (a reversal within reach), `authority`. |
| `train.book` | On a cab's (`Input ( Eng )`) display, the train's driver's timetable over its whole path, as explore mode's track monitor shows it in its second mode; `nil` in Lua (`known` false) on other displays. `metric` (km, else miles), `at` (its front, m from its start; -1 not known), `current` (the first row not passed, from 1); `rows` in the path's order: `kind` (`start`, `station`, `stop`, `marker`: a named point, `speed`: a line speed change alone, `train`: the train's details from there on), `name`, `distance` (m from the train's start), `km` and `km_text` (the mileposts' reading, three decimals; `km_from_posts` false: counted from the start), `speed` (the line speed from there, m/s) and `speed_text` (the route's units), `speed_changes`, `stop` (its place in `train.stops`, from 1; 0 none), `arrives`, `departs`, `passes` (HH:MM) with `arrival`, `departure`, `passing` (seconds after midnight, -1 none) and `arrives_half`, `departs_half`, `passes_half` (a half minute more), `estimated` (a time worked out, not booked), `passed`; a `train` row's `locos`, `mass` (t), `length` (m), `top_speed` (m/s) and `top_speed_text`. |

With `Input ( Car )`, all of that and the car the display is on, each car a
document of its own:

| Name | Value |
| --- | --- |
| `car.number` | The car's number: the timetable's `#tsre.cars`, else its consist's (section 7). |
| `car.tags` | Its tags, words separated by spaces: `B bike`. |
| `car.index`, `car.kind`, `car.name` | As in `train.cars`; `train.cars[car.index]` is the car itself. |

A car standing without a train (an activity's loose consist, cars cut
off) has `car` only. `train.cars` is the same for all of a train's
documents; give a car's displays `Input ( Car )` only when they show the
car's own data, as each car's document is drawn on its own.

A train without its fields: show them where it has them, its timetable
name where not:

```
<span data-if="row.category != ''">{{row.category}} {{row.number}} {{row.name}}</span>
<span data-if="row.category == ''">{{row.id}}</span>
```

The stops still ahead of a train:

```
<span data-for="stop : train.stops">
    <span data-if="!stop.passed">{{stop.station}}</span>
</span>
```

A coach's number and class:

```
<div data-if="car.number != ''">{{car.number}}</div>
<div data-if="car.tags | has('A')">1</div>
<div data-if="car.tags | has('B')">2</div>
```

## 7. Train data in a timetable

An Open Rails timetable names each train once, by its column's head; there
is no field for its number, category or operator, so authors often pack
them into the name (`0846_IR46140SZYNDZIELNIA_KK-O`). To show them
separately, write them in rows of their own.

Open Rails reads such a timetable: each of these rows is one "Invalid row
definition" line in its log, and the row is ignored. Use rows, never
columns. TSRE's timetable window edits them all in its train panel's
**Train data**, and writes them back when it saves.

### TSRE's train fields

Each optional: write the ones your route needs.

| Row | Field |
| --- | --- |
| `#tsre.category` | The category: `IC`, `TLK`, `R`. |
| `#tsre.number` | The train's number. |
| `#tsre.name` | Its proper name: `PIAST`. |
| `#tsre.operator` | The operator: `PKP IC`, `POLREGIO`. |
| `#tsre.line` | The line: `S1`. |
| `#tsre.origin` | Where it comes from, beyond the route. |
| `#tsre.destination` | Where it goes, beyond the route. |

```
#tsre.category;;IR;TLK;…
#tsre.number;;61120;62102;…
#tsre.name;;PIAST;SZTYGAR;…
```

### Your own data

Rows `#tsre.extra.<key>`, any key; documents read them as
`row.extra.<key>` and `train.extra.<key>`:

```
#tsre.extra.kind;;regional;regional;…
```

- A train's cell is its value; an empty cell, none.
- Keys are lower case (Open Rails lower-cases a row's first cell), of
  letters, digits and `_` only.

The examples use the seven fields, and `kind` (`fast`, `regional`, `aglo`)
for the boards' train-type pictograms (`rodzaj_pociagu_<kind>.png` in the
route's `TEXTURES`).

### Car numbers and tags

Each car has a number, the one passengers look for with a seat
reservation, and tags; documents read them as `car.number`, `car.tags`
and in `train.cars` (section 6). The number comes from the car's consist;
a timetable may give a train others.

**In the consist:** a car's number is its `UiD` in the consist file.

| In TSRE's consist editor | Does |
| --- | --- |
| **Number**, beside each car in the list | Shows and sets the chosen car's number. One another car has too is shown in red: activities' work orders tell cars by it. |
| Moving, flipping, reversing cars | Keeps their numbers. |
| **Consist > Renumber Cars** | Numbers them 0, 1, 2… from the front. |
| **Consist > Renumber Cars From...** | From a number you give: 21 for 21, 22, 23… (the loco counted too). |

**In the timetable:** the row `#tsre.cars` gives a train its own numbers
and tags, one bracket per vehicle, the loco included, in the train's
order from its front as the timetable makes it up (its consists in order,
one with `$reverse` the other way round):

```
#tsre.cars;;[-] [272 A] [271 WR] [270 B wheelchair] [269 B] [268 B] [267 B bike];…
```

- The first word is the number as passengers see it: `-` none (a loco),
  `*` the consist's. Letters work too (`[A]`).
- The rest are tags, passed to documents as they are. Recommended: UIC
  letters for class and type (`A`, `B`, `AB`, `WR`, `WL`, `BC`, `D`),
  words for features (`bike`, `wheelchair`, `quiet`, `family`,
  `conductor`).
- The brackets must match the vehicles. With another count, or text
  outside the brackets, the consists' numbers are shown; the timetable
  window says why, and Check Activity does after a run.

**In the timetable window:** the train panel's **Cars** table has a line
per vehicle, and writes the row for all of them.

- Type a number (`-` none); clear it for the consist's again, shown
  greyed.
- Type tags, in your own order, or choose them with the **…** at the end
  of a Tags cell: it lists the recommended tags with what each means, and
  your own (those the timetable's other cars have, or one you add). OK
  writes the recommended first, then your own.

## 8. Glass, paper and the night

- `Glass`: the document's colours as drawn, at any hour, as a lit screen.
  A square is glass unless it says otherwise.
- `Paper`: lit as the scene lights it: bright by day, dark at night unless
  a lamp reaches it. A printed board.
- Without `Surface`, a replaced texture's parts keep the shape's own
  material, PBR included.
- A document may say it itself on its body, `<body surface="paper">` (or
  `"glass"`): it counts where its block gives no `Surface` (a square, a
  replaced texture, a paper timetable where the binding makes screens
  glass). A block's own `Surface` comes first: the shape's author knows
  the part.

The departures board in section 1 is shown both ways, by day under the
platform's roof.

## 9. Messages and troubleshooting

Problems are listed in **Window > Errors and Messages**, each once:

- a block left out (no `Document`; neither an `Image` nor a `Position` and
  a `Size`);
- a document not found, or its `Document` refused (`..`, an absolute
  path, an unknown root);
- a path in a document refused (`..`, outside the game folder, a font
  file);
- an `Image` the shape has not (nothing shows the document);
- a `ShapeHierarchy` the shape has not (the square hangs on the root);
- a picture not found;
- a document that did not load, and RmlUi's errors and warnings in a
  document (its log has the details).

In the Shape Viewer, a shape's displays show sample data: a station with
departures and arrivals, a platform with its next trains and their cars,
and a train (IC 108 ADRIATIC).

## 10. Examples

TSRE's documentation has example documents in
[docs/examples/displays](../examples/displays/README.md), laid out as in a
game folder, with the pictures they use and a README giving each
document's `.sd` blocks. Each document begins with a note on what it shows
and how.

| Example | Kind | Shows | Uses |
| --- | --- | --- | --- |
| `ROUTES/PRUDNIK/DISPLAYS/odjazdy.rml`, `przyjazdy.rml` | Texture, paper; Station | A station's departures and arrivals boards. | Lists; the train's fields, its timetable name where it has none; a pictogram picked by `row.extra.kind`; the delay. |
| `ROUTES/PRUDNIK/DISPLAYS/peron_lcd.rml`, `zegar.rml` | Squares, glass; Platform, Clock | A platform screen: the next train (leaving or ending here), its cars as pictograms with their numbers (over 10 in two rows, up to 20), drawn every 5 seconds; beside it an analog clock and the date, drawn every second, one document for all the route's clocks. | `trains[0]`; `add_minutes` and `minutes_until` (the minutes until it leaves or arrives), `format_date`; `row.cars` coloured by `has`; clock hands bound to `hours`, `minutes`, `seconds`. |
| `TRAINS/TRAINSET/KS_EN75/DISPLAYS/en75_wyswietlacze.rml` | Texture, glass; Train | An EMU's front and side destination displays. | The train's state; `train.stops` (the stops still ahead). |
| `TRAINS/TRAINSET/PKP_Z2B-OR/DISPLAYS/z2_drzwi.rml` | Squares, glass; Car | A coach's panels on the body and on door leaves, moving with the doors, with the coach's number and class. | `car.number`, `car.tags \| has`; `cycle`: Polish, then English. |
| `TRAINS/TRAINSET/PKP_Z2B-OR/DISPLAYS/z2_drzwi_lua.rml`, `z2_drzwi.lua` | Squares, glass; Train | The same panels, without the number. | Lua on `displayupdate`. |

They were made for shapes of OR_PSK's Prudnik route, hence
`ROUTES/PRUDNIK`; the README names the shapes. For another shape, lay the document out
for its texture or its square, and keep the rest.

## 11. Known limits

- Displays on static objects and on cars; not yet on signals, level
  crossings or other objects with shapes.
- MSTS shapes only for now (glTF shapes later); a text `.sd` only.
- A display's refresh counts real time: while paused, a clock display is
  still drawn again (the same picture).
- Not yet: CVF cab screens. Walking, only squares are looked at and
  touched (a replaced texture's display later).

## 12. Cameras and mirrors

A vehicle can carry cameras and mirrors, blocks in its model's `.sd`
beside its displays:

- **A camera** (`ESD_TSRECamera`): a place and a look on the vehicle.
  Monitors show its picture: a display block with `View` instead of
  `Document`, or a picture in a document.
- **A mirror** (`ESD_TSREMirror`): a glass, a square on the vehicle. It
  shows the scene reflected in it as the eye sees it from where it is.

```
ESD_TSRECamera (
    Name ( "rear-left" )
    ShapeHierarchy ( "LUSTERKO_L" )
    Position ( -1.62 2.9 0.4 )
    Rotation ( 0 180 0 )
    Fov ( 60 )
    Resolution ( 512 384 )
    RefreshRate ( 0.066 )
    Far ( 300 )
)
ESD_TSREMirror (
    Name ( "left" )
    ShapeHierarchy ( "lusterko1" )
    Position ( 0 0 0.002 )
    Size ( 0.18 0.36 0 )
    Outline ( -0.5 -0.5  0.5 -0.5  0.5 0.5  -0.38 0.5 )
)
ESD_TSREDisplay (
    View ( "rear-left" )
    Image ( "monitor.ace" )
)
```

| Entry | Camera | Mirror | Meaning |
| --- | --- | --- | --- |
| `Name` | Required | Required | Its name: `View` and `view:` pictures find a camera by it. |
| `ShapeHierarchy`, `Position`, `Rotation` | `Position` required | `Position` required | As a square's (section 4). A camera looks the way a square faces (+z after its turn), its up +y. A mirror's glass is the square, reflecting on the side it faces. Both move with their matrix: a folding arm takes them along. |
| `Size` | | Required | The glass's width and height in metres (the third value 0). |
| `Outline` | | Optional | The glass's shape where it is not the whole square (an analog mirror's rounded or cut corners): its edge's corners in order, `x y` pairs in the square's own units, -0.5 to 0.5 (+x the picture's left, as the square's texture; +y its top), either way round, at least three. The mirror is drawn in that shape, its view still the square's. |
| `Aim` | | Optional | The glass turned in its housing, `x y` in degrees: about the square's own x, then its own y, as `Rotation` turns it. The square stays on the model; only what the mirror reflects turns, by twice the angle. For a model whose mirror arm does not turn the glass towards the driver: a few degrees. |
| `Fov` | Optional, 60 | | The camera's vertical field of view in degrees. |
| `Resolution` | Optional, 512 × 384 | Optional, 256 pixels along the glass's longer side | Its picture in pixels. |
| `RefreshRate` | Optional | | Seconds between a camera's pictures (`0.066`: 15 a second); none: as often as the frame's budget lets. |
| `Far` | Optional | Optional | How far it sees, metres; none: 500. |

Showing a camera:

- `View ( "name" )` in a display block, with an `Image` or a square
  (section 4) and no `Document`: the camera's picture fills it.
- In a document: `<img src="view:name"/>`, its size as the style gives
  it. A monitor's own layout (two cameras side by side with their labels)
  is a document with such pictures, redrawn when a camera has a new
  picture.
- A name finds the vehicle's own camera first, then the nearest car's in
  its train: a cab's monitor shows the cameras on the unit's other cars.

Mirrors follow Settings → Rendering → Reflections → Render environment
map: with it off, a mirror shows the model's own glass.

Both renderers draw the views: the sky, the terrain and the objects as
the main view shows them (and the clouds with QRhi, as the environment
map has them). Each frame draws one view, mirrors and cameras together,
the one waiting longest first: a mirror within 40 m whose glass faces the
eye, a camera while a picture showing it is on the screen and its
`RefreshRate` has passed. For now the views take the environment map's
values: its face size along a view's longer side, its object distance and
its limits; `Resolution` (its aspect kept) and `Far` are recommendations
for later.

Before a camera's or a mirror's first view nothing is shown: a mirror's
glass is the model's own, a monitor its own picture. To place cameras and
mirrors, `TSRE_VIEW_SURFACES=placeholder` shows placeholders instead of
the views: colour bars, the name, `camera` or `mirror`.
`TSRE_VIEW_SURFACES=off` leaves cameras and mirrors out.

Not yet: the lamps' glow in the views, route cameras (platform monitors),
a closer look (E) at a monitor and touch on it, mirrors found in a model
without an `.sd` (MaSzyna's).
