# Explore task 09 - Track monitor: the driver's timetable mode

Status 2026-12-07: review and design, nothing built. It waits for the
user's answers to the questions at the end, then an explicit go. Part of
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
  (WRJ). Another country's layout is another document reading the same
  data model; which one a run takes (the route's country or the user's
  choice) is later, not in this task.
- **Shift+F4** is the monitor's Static only flag (task 07: "a flag every
  mode reads"). Here it hides the first column and its rows: Static only
  is the paper timetable alone.
- **Top to bottom**, the km advancing down the page. The table scrolls
  to keep the train's place about a third from the top; rows passed are
  greyed. A marker line shows where the train is between two rows.

### The columns (the Polish layout)
1. **Objects** (optional, Shift+F4): rows of their own for what the ORTS
   mode shows, compact. Signals with their lamp (aspects, up to the first
   at STOP), platforms, diverging switches, the authority's end; from the
   track ahead, within its reach, merged by km into the timetable's rows.
2. **Nr linii**: the line number from the last line marker passed.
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
   train runs through (question 2); the running time between timed rows.
7. **Tory, facilities**: blank (no data; later, question 6).
8. **Header**: the train's number and name, its relation (origin and
   destination), its locos (`train.cars`, engines), mass, length and
   top speed; braking % blank.

### The data: the route book
A train's driver's timetable is mostly static: everything but the
train's place, the passed rows, the times it runs late and the live
objects is known when the run starts.

- **`Sim::RouteBook`** (new, `src/tsre/sim/RouteBook.h/.cpp`), made once
  per train from the input, the network and the TDB's names
  (`MakeRouteBook(in, train, tdb, rules)`), on the main thread when first
  wanted, kept per train until its route changes. Its rows, along the
  whole path (every part, in order), each with:
  - `part`, `at` (route distance) and `km` (reading or distance from the
    start) with `kmFromPosts`;
  - `kind`: station, stop, junction post, post (other named posts), line
    (a line number marker), speed (a speed change alone);
  - `name`, `line` (the line number in force), `speed` (the line speed
    from here, m/s);
  - `stop` (an index in the plan's stops, -1 a point it runs through),
    `arrival`, `departure`, `passing` (seconds, -1 none).
- **Where the rows come from:**
  - platform items on the path's way (any part's `find` of the item's
    place), grouped by station name: stations and stops, and posts kept
    as platforms (PRUDNIK's);
  - named siding items on the path's way: posts and line markers by the
    rules below; other sidings (real sidings, bridges, viaducts) are not
    rows;
  - speed changes from the parts' limits.
- **Point rules** (appdata, per country; Polish first,
  `appdata/0.7/ui/book/points-pl.json` or beside the layout): a name's
  pattern gives its kind and what to strip:
  - `^(podg|post odg)\b`, `Posterunek$`, `^Post_Odg_`: junction post;
  - `^Linia nr (\d+)`: a line marker, its number;
  - `\bpo$`, `^po\b`: a stop (MaSzyna's rule for its names too);
  - a platform station with junctions within it (its platforms' tracks
    meet junctions between its outer signals): a station; without, a
    stop.
- **Live**: each frame the monitor adds the train's place, the rows
  passed, the delay (`RouteDisplays::progress`) and, in the first column,
  the track ahead's objects.
- **Passing times** (question 2): Open Rails' `P` times when the
  timetable has them (carried into the plan), else worked out once by a
  run of the train alone, as explore's walking runs find a train's
  arrival (`ExploreWalk`'s `walkArrival`), on a worker (`QThreadPool`).

### Displays get it too
- **`train.book`** for a train's displays (`Input ( Train )`, `Car`,
  `Eng`): the header and the rows, as the monitor's. The timetable book,
  the Aksel and the Ente fill their km, line speed and line number
  columns from it, and can list the posts and passed stations the train
  runs through, as MaSzyna's do.
- **`train.stops`** gains `km`, `speed` and `line` for documents that
  keep to the stops.
- The displays guide's section 6 (English and Polish) gains the table.

### What route designers are told (proposed)
For the guide later (the format settles first):
1. **Stations and stops**: platform items, as now. The station name is
   the timetable's.
2. **A post that Open Rails' timetables must time** (a junction post with
   times in the WRJ): a platform item named `<Name> Posterunek` or
   `podg <Name>`, as PRUDNIK does. Open Rails allows no other way to put a
   timetable row there. Passengers 0, so TSRE's people stay off it.
3. **A post without times, and other named points**: a short siding
   (1 to 2 m) on each running track at the post's place (its home signal
   or its junction), named `podg <Name>` (junction post) or `post odg
   <Name>`, as CMK and PRUDNIK do.
4. **Line numbers**: a siding named `Linia nr <N> <from> - <to>` where
   the line begins (CMK's habit).
5. **Mileposts**: speed post items of the milepost kind with the line's
   km, as dense as the line has them (CMK's every 100 m gives exact km;
   without them TSRE counts from the train's start).
6. TSRE's editor could later place such a marker siding from a menu
   (name and kind chosen), so nobody types the prefixes.

### What changes in the code
- `src/tsre/sim/RouteBook.h/.cpp` (new): rows, point rules, passing
  times.
- `SimulationInput`/`OrTimetable`: Open Rails' passing times into the
  plan (a stop of the passing kind or a list beside the stops).
- `Explore::Monitor`: the `book` mode, its rows in the data model
  `monitor` (static once, live each frame); `explore-monitor-book.rml`
  with its `.rcss`; the point rules' file.
- The displays' data model: `train.book`; `train.stops[i].km`, `.speed`,
  `.line`; `maszyna_table.lua` filling its columns.
- `track-monitor` suite: the book on hand-made track (rows from
  platforms, marker sidings, line markers, speed changes; km from
  mileposts and from the start; passing times); content: PRUDNIK (posts
  as platforms and sidings), CMK (line markers, dense mileposts).

## Steps (once answered and the go given)
1. The route book: rows, rules, km, speeds, the suite's part.
2. Passing times: Open Rails' `P` times, the run of the train alone.
3. The mode: its data model, the document, Shift+F4, the live column.
4. Displays: `train.book`, `train.stops` additions, `maszyna_table.lua`.
5. Checks, captures beside a real WRJ page (the user's, or MaSzyna's
   book on the same route) on Xvfb.

## Questions
1. **Named points:** read both habits, platforms and short sidings, and
   tell their kind by the names through a Polish rules file in appdata
   (recommended)? Or ask designers for one habit only?
2. **Passing times** at points the train runs through: Open Rails' `P`
   times where given, else worked out by a run of the train alone when
   the run starts (recommended); or only where the timetable gives them
   (else blank)?
3. **The first column's rows**: the track ahead's objects within its
   reach (signals to the first at STOP, platforms, diverging switches,
   the authority's end), merged by km, gone once passed (recommended)? Or
   also level crossings, tunnels and bridges (needs more data)?
4. **Displays in this task**: `train.book` and the stops' km, speed and
   line, and the MaSzyna family's blank columns filled (recommended)? Or
   the monitor mode first and the displays as the next task?
5. **Km from the start** where a route has no mileposts: from the train's
   path start, greyed (recommended)? Or from the first station?
6. **Tracks and facilities**: blank (recommended for now)? Tracks could be
   guessed from parallel track in the network later.
7. **The layout's choice per country**: Polish only now, the choice
   (route's country or user setting) when a second layout comes
   (recommended)?
