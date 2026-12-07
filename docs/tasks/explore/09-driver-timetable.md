# Explore task 09 - Track monitor: the driver's timetable mode

Status 2026-12-07: built on feature/explore, steps 1-5 (As built below):
the F4 mode (shown to the user, train rows after their review), then the
displays on the user's word ("now upgrade of those timetable
displays?"); merged into main 949cc26c the same day (the user's go). Part
of
the [explore set](00-task-roadmap.md); the second mode of the track
monitor ([07](07-track-monitor.md)).

## The user's request (2026-12-07)
"Ok, we could proceed to next track monitor mode.
It will be based on Polish train driver timetable (wewnętrzny rozkład
jazdy). Review work done for maszyna displays, there is still open
timetable display family as it waits on our work too.
Design should allow modifying layout in the future to fit better for other
countries, but not a part of this task. We already use rmlui documents, so
shouldn't be hard.

In this timetable format kilometers advance from top to bottom.
First column content will be optional, switched by shift+f4 like in the
orts track monitor. In interactive mode it will show +- what orts track
monitor shows but more compact: signals, platforms etc.
Second column/s is track speed. Paper timetable supports adjacent track
display too, we can skip it for now. Simulation already knows speeds, so
shouldn't be an issue.
Track objects are labeled by speedpost milepost value. If not known, then
distance from start.
Then we have stations / track points. Question is how to design and
recommend to route designers how to mark those points like "posterunek
odgałęźny". Short sidings. names mileposts (does our format support
anything like that), markers?
Values for other columns we know well.
First step is review, learn, design and propose."

## The user's answers (2026-12-07)
1. **Named points:** "Why do you even want do get kind from the name? If
   we want to assume using platforms/sidings as markers, go with simple
   route like length less than 2m? Cant be less than default tsre
   placement length." No names are read for kinds. A platform or siding
   item pair at most 2 m long is a marker; TSRE's editor places a new pair
   1 m either side of the click (`TDB::newPlatformObject`), exactly 2 m,
   so the rule takes 2 m with a small tolerance (2.1 m).
2. **Passing times:** "If not given I would calculate some
   approximation."
3. **The first column:** "What we have now in orts mode is enough."
4. **Displays:** "Display may be part of this task, but I would like to
   see visualized result in f4 before applying to displays. No point of
   2x wasted work." The F4 mode first, shown to the user; the displays
   after.
5. **Km from the start:** as recommended (from the path's start, greyed).
6. **Tracks and facilities:** blank.
7. **Layouts:** "Polish only as default now. Run could auto pick layout
   by location, but unless we have no other whats the point?" Polish
   only; no choice to make yet.

## Review

### The MaSzyna timetable family (task maszyna 08)
- **What waits on this task.** The timetable book
  (`appdata/0.7/ui/displays/timetable.rml`, shipped with TSRE, the Polish
  railways' design on TSRE's own paper), the Aksel terminals, the KM
  tablet and the new Ente all draw their table through
  `displays/maszyna_table.lua` from `train.stops` alone. They leave the
  line number, km, line speed, tracks and facilities columns blank: "the
  km, line speeds ... (TSRE has them ...; documents don't get them yet)"
  (`~/maszyna-displays/et22/spec-timetable.md`, section 3). Decision 4 of
  task maszyna 08 (the user, 2026-11-27): those columns are worked out
  from the timetable and the TDB until custom data exists.
- **MaSzyna's row** (`scripts/rozklad_tabelka.py`, read as a reference):
  `id12` (line number), `vkm` and `vmax` (where a new line speed starts,
  and that speed), `name`, `km`, `station` (a station, else a stop or a
  junction post: bold or not), `eq` (facilities, "R2, H"), `tracks`,
  arrival and departure with a half-minute mark, `jtime` (running time),
  `trainChange`, and the traction block (locos, mass, Vmax, length,
  braking %). Its header: Nr linii, Km, V_P | V_L, Stacja, Godzina,
  Lok I-III, Obc. Lok. / Vmax, Dł. Poc. / %. V_P and V_L are the right
  and left track's speeds (the adjacent track the user leaves for later).
- **Its station rule** (`maszyna_table.lua`, `M.isStation`): by the name,
  not a stop ("po") nor a junction post ("podg") at its start or end.

### What TSRE has
- **The path's whole route**, its parts (reversals), each part's
  `Projection` (signals, speed posts, mileposts, junctions) and limits
  (`TrainPlan::limits`, now with the limit where a part starts), the
  stops with booked times (`StopPlan`), the route's speed limit.
- **Mileposts** (task 07): `TrackNetwork::mileposts()`,
  `Projection::mileposts`, `MilepostReading` (the reading at any route
  distance, between the posts around it). CMK has 8,996 mileposts (about
  every 100 m), EUROPE1 169, PRUDNIK 91: the km column often falls back on
  PRUDNIK.
- **Stations**: platform items (station and platform names) through
  `StationPlatforms`; the editor's route places list stations and named
  sidings (`CoordsRoutePlaces`).
- **The track ahead** (task 07): signals with aspects (up to the first
  at STOP), speed posts, zones, mileposts, the station, the reversal,
  diverging switches, the authority's end, for the driven train.
- **Times**: booked arrival and departure at stops. Open Rails'
  timetables may give passing times (`P` cells): TSRE reads them
  (`OrTimetable::Timing::passing`) but does not use them ("TSRE does not
  use the times yet"); none of the Polish timetables here has one
  (PSK_2026, CMK ES_CMK1, E30 Poranek: 0 of about 9,700 time cells).
  Nothing computes passing times today (`TimetableCalculation` writes
  stops only).

### How the content marks points without platforms
Two habits are in the Polish content here already:
- **Short sidings as named markers.**
  - CMK: `podg Miedniewice` and `podg Skierniewice Park, tor 1` and
    `tor 2` (junction posts, 1.4 to 1.5 m long);
  - CMK: `Linia nr 4 Grodzisk Maz. - Zawiercie (CMK` and seven more line
    markers (50 to 100 m);
  - CMK: bridges and viaducts (`Most nad Pilica 1`, `Wiadukt nad S8 1`,
    2 to 200 m), closed stations (`Starzyny (zlikwidowany`);
  - PRUDNIK: `post odg  Zabiniec` (20 m).
- **Platform items as posts.** PRUDNIK's `Dorota Posterunek` (platform
  name `Post_Odg_Dorota`, 470 m), `Dlugoszyn Posterunek`, `Pieczyska
  Posterunek`, with the default 7 passengers and 180 s: platforms so that
  Open Rails' timetables can time trains there (a timetable row must name
  a platform station), and PSK_2026 has rows for all three.

The other options asked about:
- **Named mileposts:** the format has none. A milepost item is a speed
  post item of the milepost kind with a number and an angle
  (`SpeedpostTrItemData ( flags value angle )`); its world object has no
  name either.
- **Markers** (`*.mkr`, `Marker ( lon lat name type )`; TSRE reads them
  for the editor's navigation, `CoordsMkr`): placed by longitude and
  latitude, not on the track, and the route builders use them as
  construction notes (PRUDNIK's 44: `mostek`, `woda`, `przejazd`). Not a
  good source.
- **A new TDB item or token:** Microsoft Train Simulator stops at unknown
  tokens in the TDB, and Open Rails' table of items has no place for a new
  kind. Not compatible.
- **Junctions and signals:** a junction post could be guessed from home
  signals and junctions without a platform, but not its name.

## Design

### The mode
- **F4** steps Off, ORTS, Timetable, Off (`Monitor::modes()` gains
  `book`). The document is `explore-monitor-book.rml`, the Polish layout
  (WRJ), the only one (answer 7). Another country's layout would be
  another document reading the same data model.
- **Shift+F4** is the monitor's Static only flag (task 07: "a flag every
  mode reads"). Here it hides the first column and its rows: Static only
  is the paper timetable alone.
- **Top to bottom**, the km advancing down the page. The table scrolls
  to keep the train's place about a third from the top; rows passed are
  greyed. A marker line shows where the train is between two rows.

### The columns (the Polish layout)
1. **Objects** (optional, Shift+F4; answer 3: what the ORTS mode has):
   rows of their own, compact, for the track ahead's items within its
   reach (signals with their lamp up to the first at STOP, speed posts,
   the station, the reversal, diverging switches, the authority's end),
   merged by km into the timetable's rows, gone once passed.
2. **Nr linii**: blank. A line number belongs to the mileposts (a km is
   a km of its line; the user, 2026-12-07: "line numbers are part of
   mileposts, without extending them, no way to put those numbers in"),
   and a milepost item holds only its value. The column waits for a
   milepost format extension (later, not in this task).
3. **Km**: the milepost reading at the row's place (`MilepostReading`,
   three decimals as the WRJ writes them); without mileposts there, the
   distance from the path's start, greyed.
4. **V_P** (and V_L blank): the line speed in force from the row on, in
   the route's units (km/h or mph, whole): the train's limits
   (`TrainPlan::limits`; the route's limit where no post limits it).
   Where the speed changes between stations, a row of its own with the km
   of the change (MaSzyna's `vkm`/`vmax`).
5. **Stacja** (the point): stations bold, stops and posts plain; " ; ph"
   where the train stops for passengers (as `maszyna_table.lua`).
6. **Godzina**: arrival and departure (seconds after midnight; the
   layout writes the half-minute mark), or the passing time where the
   train runs through (answer 2); the running time between timed rows.
7. **Tory, facilities**: blank (answer 6).
8. **Header**: the train's number and name, its relation (origin and
   destination), its locos (`train.cars`, engines), mass, length and
   top speed; braking % blank.

### The data: the route book
A train's driver's timetable is mostly static: everything but the
train's place, the passed rows, the times it runs late and the live
objects is known when the run starts.

- **`Sim::RouteBook`** (new, `src/tsre/sim/RouteBook.h/.cpp`), made once
  per train from the input, the network and the TDB's names
  (`MakeRouteBook(in, train, tdb)`), on the main thread when first
  wanted, kept per train until its route changes. Its rows, along the
  whole path (every part, in order), each with:
  - `part`, `at` (route distance) and `km` (reading or distance from the
    start) with `kmFromPosts`;
  - `kind`: station, stop, marker (a named point), speed (a speed change
    alone);
  - `name`, `speed` (the line speed from here, m/s);
  - `stop` (an index in the plan's stops, -1 a point it runs through),
    `arrival`, `departure`, `passing` (seconds, -1 none).
- **Where the rows come from (answer 1: no names read for kinds):**
  - **markers**: a platform or siding item pair on the path's way at
    most 2 m long (2.1 m with the tolerance; TSRE places 2 m by default,
    CMK's are 1.4 to 1.5 m): a named point, shown by its name as written
    (`podg Miedniewice`);
  - **platforms** longer than that on the path's way (any part's `find`
    of the item's place), grouped by station name: stations and stops
    (PRUDNIK's posts kept as long platforms show as stations);
  - **speed changes** from the parts' limits;
  - other sidings (real sidings, bridges, the CMK line markers of 50 to
    100 m) are not rows. The line number column stays blank (it belongs
    to the mileposts, column 2 below).
- **Station or stop** (bold or plain), without names: a station when the
  path passes a junction between the stop signal before its first
  platform item and the one after its last; else a stop. Markers plain.
- **Live**: each frame the monitor adds the train's place, the rows
  passed, the delay (`RouteDisplays::progress`) and, in the first column,
  the track ahead's objects.
- **Passing times** (answer 2): Open Rails' `P` times when the timetable
  has them (carried into the plan); else an approximation, worked out
  with the book (no simulation run):
  - each stretch's running time from its line speed (the lower of the
    limit and the train's top speed), with the train's own acceleration
    and braking (`TrainPlan::acceleration`, `deceleration`) into and out
    of each stop and speed change;
  - between two timed stops, those estimates scaled to the booked
    departure and arrival, so the passing times fit the timetable;
  - beyond the last timed stop, or for a run without times (exploring),
    from the last known time on, unscaled;
  - the running times between rows (MaSzyna's `jtime`) from the same.

### Displays get it too (after the F4 mode is seen, answer 4)
- **`train.book`** for a train's displays (`Input ( Train )`, `Car`,
  `Eng`): the header and the rows, as the monitor's. The timetable book,
  the Aksel and the Ente fill their km and line speed columns from
  it (the line number stays blank), and can list the posts and passed stations the train
  runs through, as MaSzyna's do.
- **`train.stops`** gains `km` and `speed` for documents that
  keep to the stops.
- The displays guide's section 6 (English and Polish) gains the table.

### What route designers are told (proposed)
For the guide later (the format settles first):
1. **Stations and stops**: platform items, as now. The station name is
   the timetable's.
2. **A named point** (a junction post, a block post, anything the
   driver's timetable lists): a marker, a siding or platform item pair
   at most 2 m long (TSRE's default placement) on each running track at
   the point's place (its home signal or its junction), named as the
   timetable shall show it (`podg Miedniewice`).
3. **A point Open Rails' timetables must time**: a marker platform
   (Open Rails puts timetable rows only at platform stations), its
   station name the timetable's row; 2 m long it is still a marker here.
4. **Mileposts**: speed post items of the milepost kind with the line's
   km, as dense as the line has them (CMK's every 100 m gives exact km;
   without them TSRE counts from the train's start).
5. Existing content: PRUDNIK's `post odg  Zabiniec` (20 m) and its posts
   kept as long platforms do not count as markers; they would be
   shortened to 2 m.

### What changes in the code
- `src/tsre/sim/RouteBook.h/.cpp` (new): rows, markers, the station
  rule, approximate passing times.
- `SimulationInput`/`OrTimetable`: Open Rails' passing times into the
  plan (a stop of the passing kind or a list beside the stops).
- `Explore::Monitor`: the `book` mode, its rows in the data model
  `monitor` (static once, live each frame); `explore-monitor-book.rml`
  with its `.rcss`.
- The displays' data model: `train.book`; `train.stops[i].km`, `.speed`,
  `maszyna_table.lua` filling its columns.
- `track-monitor` suite: the book on hand-made track (rows from
  platforms, 2 m markers (siding and platform), a 20 m siding that is
  not one, speed changes; km from mileposts and from the start; stations
  and stops by junctions; approximate passing times fitted between
  booked ones); content: CMK (its 1.5 m markers, dense mileposts),
  PRUDNIK (few mileposts).

## Steps (once the go is given)
1. The route book: rows, markers, km, speeds, the station rule, the
   suite's part.
2. Passing times: Open Rails' `P` times into the plan, the approximation.
3. The mode: its data model, the document, Shift+F4, the live column.
4. Captures on Xvfb (CMK and PRUDNIK), shown to the user.
5. After the user has seen it: the displays (`train.book`, the stops'
   additions, `maszyna_table.lua`), then the checks.

## As built (2026-12-07, steps 1-4, feature/explore)
- **`Sim::RouteBook`** (`src/tsre/sim/RouteBook.h/.cpp`): rows `Start`,
  `Station`, `Stop`, `Marker`, `Speed` along every part of the path.
  - Markers: platform or siding item pairs on one node at most
    `MarkerLength` (2.1 m) apart; a siding by its name, a platform by its
    station name; the same name again within 300 m is one row.
  - Stations and stops: the longer platforms on the path's way grouped by
    station name (spans within 2 km of each other one station); a plan's
    stop matched by its platform item, else by its place within 300 m. A
    station where the path's junction sections lie between the stop
    signals around its span (without signals: within 3 km of it).
  - Speed rows where the line speed changes (the train's limits, the
    route's where none; a change within 1 m of a station goes into its
    row). A `Start` row where no row lies within 200 m of the start.
  - Km: `MilepostReading` at the row, else the distance from the start
    (the route's units), greyed.
  - Times: booked arrival and departure; Open Rails' `P` cells now kept
    in the plan (`TrainPlan::passes`, station and time; not in the
    digest) and matched by station name; else worked out: a speed profile
    in 25 m steps (the lower of the line speed and the train's top speed,
    the plan's acceleration and braking, zero at stops and part ends),
    its running times scaled between booked anchors (the start time,
    arrivals, departures, passing times), unscaled past the last.
  - The header: the plan's number and name (else its service), origin and
    destination (else first and last stations).
  - Train rows (the user, 2026-12-07: no train line in the header, a row
    across the table where the train's details change): one where the
    run starts (after its `$detach` as it starts), one after each stop
    where its timetable cuts cars off (`$detach` at a stop, the core's
    portion rule `UnitsOf`, the cars turned on every other part); the
    locos (ENG names from the front, a repeated name once with its count:
    `SM42 ×2`), mass, length, top speed. Not yet: changes the run makes
    alone (the player's coupling, an activity's pickups).
- **Mileposts** (`TrackNetwork`): `Projection::milepostMarks`, each
  value's exact place: CMK puts a post every 100 m carrying the whole km,
  so a run of equal values marks the km where the run starts (going up)
  or ends (going down); a single post marks its own place.
  `MilepostReading` interpolates between the nearest two marks and reads
  up to `MilepostBeyond` (1 km) past the first or last post of the way
  (before: whole km only, nothing before the first post).
- **The mode** (`Explore::Monitor`, `book`): F4 Off, ORTS, Timetable,
  Off. `explore-monitor-book.rml` with its styles in `explore.rcss`:
  columns Km, V, Station, Time (arrival over departure, or the passing
  time; the half-minute as a raised 5), Run (the running time from the
  previous timed row); estimated times and km from the start greyed;
  stations bold. Train rows across the table (a band over the column
  lines, the locos on the left, two lines when long, mass, length and
  top speed on the right), greyed once the next one is in force. The first column: the track ahead's objects as rows of
  their own by their km (signal lamps, diverging switches, the reversal,
  the authority's end, the train ahead), hidden with Shift+F4. The
  window (420 dp) keeps the train's line a third from its top; rows
  passed greyed. The book is made when the mode first shows a train and
  kept until the train or the run changes.
- **Not built** (from the design): the delay against the timetable,
  " ; ph" for passenger stops, the V_L and line number columns (blank in
  the design, left out of the layout for now).
- **Checks**: `track-monitor` 58 (the book on hand-made track: rows in
  order, the 20 m siding not a marker, km from mileposts and from the
  start, passing times fitted after a booked departure, the train's
  details at its start and after a `$detach` at a stop, the mode's rows
  drawn and passed). No content timetable here has a `$detach`. Also passed: simulation-core, -wire, -host, -ui,
  driving, timetable-read, -trains, -commands, -commands-more, rmlui,
  displays; EUROPE1 simulation-route and server-simulation, PRUDNIK
  timetable-route.
- **Live** (Xvfb): CMK (explore run, path ES_CMK1_SKI1-WWKM2, EN57):
  exact km (65.799 Skierniewice, 61.455 podg Miedniewice, 55.073
  Radziwillow Mazowiecki), speed rows, estimated passing times, the
  objects column; PRUDNIK timetable PSK_2026 train 0825_TOW_Kt_Kop_Myszkow:
  km from the start (no mileposts on its way), booked stops (Dorota
  Posterunek 08:52/08:59), switches. Captures in ~/track-monitor/book.

## As built: the displays (2026-12-07, step 5)
- **`train.book`** on a cab's display (`Input ( Eng )`): the book (one
  copy, `Sim::SharedRouteBook`, kept per train while the run's input and
  TDB stay; the track monitor uses the same), the train's place along it,
  its rows with km, line speed, times (HH:MM, their halves, seconds),
  passed, the train rows' traction; `current`, `at`, `metric`. In the data
  model and in Lua (`display.train.book`, nil elsewhere). **Not** on Train
  and Car displays (a change from the design): every AI train's destination
  boards would build a book; the timetable family is cab devices. They can
  have it later if a document needs it.
- **`train.stops[i]`**: `km`, `km_text`, `speed`, `speed_text` from the
  book (cab displays).
- **`displays.maszyna_table`** (appdata; the timetable book, the Aksels,
  the KM tablet, the new Ente read it unchanged): with a book its rows are
  every point of the path (stations, stops, markers: posts and the
  passing points MaSzyna lists), each with its km under its name (grey
  where counted from the start), the line speed's changes from it to the
  next point in the Km and V columns (the row 24 px taller for each, as
  MaSzyna's 72 px row for one), arrival and departure or a dash and the
  passing time, half minutes as a raised 5, running times in halves, the
  traction (up to three locos, mass and top speed, length; black at the
  start and where the timetable cuts cars off, else grey, as MaSzyna's).
  Stations bold by the book's kind (TSRE's junction rule), else by
  MaSzyna's name rule. Without a book (an older TSRE, other displays) as
  before. The shared documents in the user's assets needed no change.
- **display-render**: a train's `book` in its cases (rows by kind, km,
  speeds, times, traction; `book_at` per frame).
- **Checks**: displays 100 (a document's Lua reads the book and the
  stops' km; the table made of it: speed changes, heights, traction,
  halves, running times), track-monitor 59 (an Eng display's train gets
  the shared book and its stops' km); rmlui, simulation-ui, driving,
  mmd-cab, script pass. Renders (a CMK-like stopping train cutting one
  EN57 at Zyrardow) of the book, the Aksel, the KM tablet and the new Ente:
  `~/track-monitor/book/displays` (`make-case.py`, `book.json`, `png/`).
  Live: the ET22's book in its cab on PRUDNIK (the earlier session's
  capture, km from the start there).
- **Left**: the KM tablet's rows run under its bottom bar (its page of
  490 px, as before; taller rows show it more); the line number, tracks,
  facilities and braking % stay blank; the Aksel and the Ente show
  estimated passing times as booked ones.

## Questions
All answered (2026-12-07, above).
