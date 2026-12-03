# Task 09 - The platform light board, platform numbers and edges

Status: merged into main 98f0dfca (2026-11-29, the user: "It's a small
change. Merge with main"); its guide sections are still to write (Left).
Before that: proposed (2026-11-28). The documents, the `.sd` and a prototype of
the numbers (the first a platform's, the second its edge) are done and
rendered, the clocks moved to the tracks' ends and the next stations added
(the user's review, 2026-11-29). On `feature/light-board` (from main
9393d016), waiting for the user's review; built and checked on
`feature/people-lamp-shadows`' base (718c2b65), where the work was first
done by mistake: the changed source files are the same on main, the
branch itself not built yet. The guide is not updated yet.

The user (2026-11-28): a new display shape, OR_PSK's
`tablicaswietlna_2.s`, at Zawiercie
(`core.startup.camera=-5373,14874,781.68,334.74,-926.74,2.80,-4.67`), with
the timetable's trains. Four displays, one over each whole black area,
the analog clock at the end nearer the pole, the header "peron X tor Y".
TSRE to read the platform's and the track's numbers from the platform's
name (the first number the platform's, the second the track's) and pass
them to the document. Risk named: Zawiercie names its platforms `pXtY`.
The real board: a photo (2014-08-24) of a PKP PLK board: "tor 4 / track /
Gleis", "peron 3 / platform / Bahnsteig" over a blue LCD band of five
modules (the time, the train's category and number under it, the
destination, "przez/via/über" and the stops, a bottom line with remarks),
an analog clock beside it.

## The shape

- One matrix (`MAIN`), a pole at the origin, 3.58 m. Two boards, one each
  side of the pole along its z (-1.508 to -0.143 and 0.133 to 1.498 m),
  each with a face towards +x and one towards -x.
- Each face's screen is one quad (two triangles) in full bright (-8),
  1.365 x 0.328 m (y 3.030 to 3.358), at x 0.081 or -0.093, with an
  example state baked into `wyswietlacz_2.ace` ("peron 2 tor 2" with the
  clock on the right, "peron 2 tor 1" with it on the left). Not suited to
  texture replacement (the shared texture holds the frame and the pole
  too): **squares**.
- Placed once in Zawiercie (UiD 11439, `w-005373+014874`, turned 90
  degrees): the pole in the middle of the island platform 2, the boards
  **across the platform**, each over its own track (p2t2, p2t1), the
  faces looking either way along the platform.

## The documents

`ROUTES/PRUDNIK/DISPLAYS/tablica_swietlna_zegar_l.rml` (the clock on the
left) and `_p.rml` (on the right): the same markup, the side chosen by the
body's class; their layout in `tablica_swietlna.rcss`. 1040 x 250 pixels
(the face's proportions), glass, drawn every 5 seconds.

- The header, at the end away from the clock (the pole's): "peron X"
  and "tor Y" (`platform_number`, `edge`), each with "platform /
  Bahnsteig" and "track / Gleis" under it; "tor" left out without an
  edge; a platform name without numbers shown whole.
- The band (790 x 154, five modules): the next train (`trains[0]`).
  Leaving: its departure and destination, under them smaller
  "przez/via/über" and the stations it calls at on the way (`row.stops`,
  its destination left out; the line left out where none is not the
  destination). Ending here: "z/from/von", its arrival and origin.
- The bottom line of the band, the only place for more: the train's
  category, number and name (else its timetable name), its operator, its
  delay (the line yellow then).
- The clock at the track's end (the user, 2026-11-29: first drawn at the
  pole's), 180 px, level with the band's bottom; hours and minutes (no
  second hand: drawn every 5 seconds, as the screen is).
- No italic: TSRE has Noto Sans regular and bold only (the first render
  reported the italic face missing for each draw).
- The modules' borders over the text, as on the real board (the user,
  2026-11-30: white text over a border made no sense). Text starts at a
  module's edge: the time in the first, the destination and the stations
  from the second. Noto Sans' letters are proportional ("i" 0.258 em,
  "m" 0.935), its digits all 0.572 em and its colon 0.268 (no kerning in
  RmlUi): HH:mm is 2.556 em, at 54 px 138 px of the first module's 157.
- The time and the destination then on two baselines (the user: "hour
  doesn't align"); Noto Sans Mono 2.014 shipped (the user: "we need one
  monospaced font anyway"; `appdata/0.7/ui/fonts`, the README with its
  source and SHA-256; `rmlui` suite +1: one width for every glyph). The
  band on a character grid: modules of 160 px (the band 800 px), a
  character 0.6 em in whole pixels (TSRE's font engine rounds advances):
  32 px at 53 px, 16 at 26, 10 at 17. The time fills the first module,
  the destination a character later (192 px), the stations under it from
  352 px, the bottom line from 10 px: every border between two
  characters.

A board's two faces need both documents: seen from the other way along
the platform, the track is on the other side of the face. Four squares,
four textures (two documents, two platforms).

## The `.sd`

`ROUTES/PRUDNIK/SHAPES/tablicaswietlna_2.sd` (new; UTF-16 LE, CRLF, as
the route's others): four squares, 4 mm in front of each face's quad
(`Position` x 0.085 and -0.097), `Rotation ( 0 90 0 )` for the +x faces
and `( 0 -90 0 )` for the -x ones (in the shape's left-handed space a +x
face's document runs from -z to +z):

| Face | Document | Position |
| --- | --- | --- |
| board +z, +x face | `_zegar_p` | `0.085 3.194 0.8155` |
| board +z, -x face | `_zegar_l` | `-0.097 3.194 0.8155` |
| board -z, +x face | `_zegar_l` | `0.085 3.194 -0.8255` |
| board -z, -x face | `_zegar_p` | `-0.097 3.194 -0.8255` |

Each `Size ( 1.365 0.328 0 )`, `Resolution ( 1040 250 )`,
`Surface ( Glass )`, `RefreshRate ( 5 )`, `Input ( Platform )`,
`ShapeHierarchy ( "MAIN" )`.

## Seen (2026-11-28)

`renderer-capture` (QRhi Vulkan, the Steam Deck), PRUDNIK with
`PSK_2026.timetable_or` run to 12:30, the clock stopped: from the user's
camera, from the other end of the platform, and each board close.

- The log: the faces found "Zawiercie Zawiercie p2t1" (one board) and
  "Zawiercie p2t2" (the other); the header reads "peron 2 tor 1" and
  "peron 2 tor 2", the baked texture's own numbers.
- Track 2: 12:41 Myszkow Mrzyglod; track 1: 13:48 Gliwice; both trains
  without fields, so the box shows their timetable names
  (`1336_KS_S1_Czestochowa-Gliwice`). The clocks at 12:30, each at the
  pole's end, from both ends of the platform.
- The band's blue (`#1230d0`) comes out lighter than the photo's after the
  tone mapping (AgX); the first try, `#2244e8`, was paler still.
- 2026-11-29, after the review: the clocks at the tracks' ends; track 1's
  "przez/via/über Lazy, Wiesiolka, Chruszczobrod, Dabrowa Go..." (cut at
  the band's end), track 2's "Zawiercie Borowe Pole"; the bottom lines
  the timetable names. The stations are the TDB's (no Polish letters).

## The next stations: `row.stops` (TSRE)

A platform's rows had no stops. Each row (departures, arrivals, a
platform's trains) now has `row.stops`: the train's stops after this one,
to its last on the route, as `train.stops` (`station`, `platform`,
`platform_number`, `edge`, `arrives`, `departs`; `passed` false). Filled
in `RouteDisplays::data`; `DisplayDocument::Row::stops`; the Shape
Viewer's sample IC 113 has five. `displays` suite +1 (R 2 at Alpha: Beta
at 10:33 after it; R 3 ending there: none): 39 passed.

RmlUi's `&&` evaluates both sides, so the document guards
`row.stops[0]` with `?:` (a jump: the index read only with one stop).

## Platform numbers and edges

### The names on PRUDNIK

The TDB's platforms (363, each pair once; the 47 siding items apart),
with their sides from the world files' platform objects (`PlatformData`:
2 left, 4 right):

| Name's form | No side | Left | Right |
| --- | --- | --- | --- |
| A platform word and a track word (`Zawiercie p3t7`, `Opole Gl Peron 2 Tor 2`) | 0 | 93 | 84 |
| A track word only (`JSA tor 26`, `Dabrowa Z Towarowa tor105`) | 98 | 3 | 1 |
| A platform word only (`Dytmarow Peron 1`, `Kedzierzyn-Kozle Peron 1A`) | 0 | 14 | 16 |
| A number, no word (`Prudnik Towarowy 3`, `Katowice_ETZ_14`) | 28 | 0 | 0 |
| No number (`Kubice`, `Raszowa Peron`) | 8 | 8 | 10 |

The names with a track word only are platform items, not sidings, but
mostly without a side: platforms used as sidings. A rule by the side was
tried (with a side: platform, then track; without: the track only) and
dropped (the user, 2026-11-28): one number is what a passengers' display
shows as "peron", and a document can show a lone number as a track where
that is its use (freight).

### The rule (the user's, 2026-11-28)

`StationPlatforms::numbers(name)` (`src/tsre/tdb/StationPlatforms.h`): the
name's first number the platform's, its second the platform's **edge**
("tor": the track along it, as in Poland and Germany where one platform
serves two tracks). A number: digits with at most one letter ending it
(`1A`, `4d`; not the `t` of `p1t1`, a word's first letter). Empty where
none: the light board shows the name whole then.

On PRUDNIK: 177 names give both (`Zawiercie p3t7`: 3 and 7), 160 one
(`Dytmarow Peron 1`: 1; `JSA tor 26`: 26), 26 none. No side, no world
object, nothing kept: read from the name where the display's data model
is filled (`Ui::DisplayDocument`, `modelPlatform`), so a platform renamed
in the editor shows at once.

### In documents

`platform_number` and `edge` beside every `platform`: at the top (a
Platform display's platform), in each row (`row.platform_number`,
`row.edge`: the departures boards can show the edge too), in `train` and
in each of `train.stops`.

### The code

- `StationPlatforms::numbers`; `UiDisplayDocument.cpp` (`modelPlatform`,
  eight bindings).
- `displays` suite: +1 check, 11 names of PRUDNIK's forms (with
  `row.stops`' check, 39 passed on the real platform).
- Seen at Zawiercie (12:30): p2t1 and p2t2 read "peron 2 tor 1" and
  "peron 2 tor 2".

## Left

- The guide (sections 6 and 10, in English and Polish) and the examples'
  README (the documents and the `.sd` block).
- A long list is cut at the band's end (real boards scroll it).
- Not measured: the four 1040 x 250 redraws every 5 seconds (each 1 to
  2.5 ms of the CPU on the Deck by task 02's numbers).
