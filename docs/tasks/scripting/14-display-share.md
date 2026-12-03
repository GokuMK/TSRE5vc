# Task 14 - Which displays share a document

Status: the user's go 2026-12-03 ("write a task and implement the first
part: SD share attribute. Design a proposal of worldobj group but leave
open for further rethinking"), on `feature/display-share` (worktree
`../TSRE5vc-share`). Part 1 built, merged into main 343edba2 (2026-12-03);
part 2 a proposal, open.

## Why

- Displays showing the same document file pool into one document (one
  RmlUi document, one picture, one Lua state; `RouteDisplays::bind`'s key):
  the file, its size, its refresh rate, its input, and the identity of what
  its input names (a platform line, a station, a train, a car).
- A route object with `Input ( Clock )` or none has no identity of its own
  in the key: every placement of its shape shows one shared document. The
  user's Nebula desktop (task 13) on two ticket machines would be one
  desktop.
- The user (2026-12-02): a plain `Unique` would make one document per
  object, but would not group them as a train groups its cars ("a computer
  controlling ad displays for a whole station"). Two questions came out of
  it, each in its own place:
  1. who shows the same picture: the shape's say, its `.sd` (part 1);
  2. who shares the "computer" (one state for different screens): the
     placement's say, the W file's object (part 2), as `ESD_TSRECollision`
     and an object's `TSRECollision` are the shape's and the object's.

## Part 1: `Share` in an `.sd` display block

`Share ( scope )` in an `ESD_TSREDisplay` block: how far one document goes.

| Scope | One document for each |
| --- | --- |
| `Object` | placed object (its tile and UiD); a car's display: its car |
| `Station` | station (the nearest platform line's, as `Input ( Station )` finds it) |
| `Platform` | platform line (as `Input ( Platform )`) |
| `Train` | train (a car's display) |
| `Car` | car (a car's display) |
| `Route` | the input's own only: as without `Share` for a `Clock` display |

- **It only splits.** The key keeps the input's identity; `Share` adds one.
  A station's board can never show another station's departures:
  `Input ( Station ) Share ( Route )` is still one document per station.
- **Without `Share`:** as before (the input's identity alone), so existing
  content is unchanged.
- `Train` and `Car` on a route object: it has neither (one document, as
  `Route`); `Station` and `Platform` on a car: where it stands is not looked
  up (as `Route`). Told in the guide.
- An unknown scope is read as none, as an unknown `Surface` or `Input`.
- The block's other entries as before; "Share" is no MSTS token
  (`TS.cpp`: only `uv_op_share`), so the binary token rule does not touch it.

### Built (2026-12-03)

- `ShapeDisplays::Display::Share`, read from both `.sd` readers
  (`field`).
- `RouteDisplays::documentKey`: the key as before, then the scope's part:
  the object (`tile x y UiD`; a car's: its train, car and standing), the
  station, the platform line, the train, the car. A placed object's UiD
  reaches it from `StaticObj` (`push`'s `uid`); the nearest platform line is
  looked up for `Share ( Station )` and `Share ( Platform )` too.

## Part 2 (proposal, open): a display group on a placed object

Not built; the user: "leave open for further rethinking".

- **The W file's object:** `TSREDisplayGroup ( "settle-ads" )`, its name in
  Properties ("Display group", a text field, as Repaint). The name counts
  route-wide: a per-station group is a name such as "settle-ads".
- **What it does:** all documents of objects with the same group name share
  one Lua table, `display.group` (the "computer"), whatever their file and
  size: each screen keeps its own document and layout, the state (which
  advert, the playlist, a crash every screen shows at once) lives in the
  group. Documents of different groups are never pooled into one, even
  where `Share` would let them.
- **The station computer, for example:** the ad screens' `.sd`
  `Share ( Object )` (each its own picture); Settle's objects
  `TSREDisplayGroup ( "settle-ads" )`; each document's Lua reads and writes
  `display.group` (the advert by the clock; the crash's moment written by
  the first document to tick, the others following).
- **Open:**
  - one name for all of an object's displays, or a name per display;
  - cars: no W object (a name in the consist, later; trains already share
    per train);
  - whether the group's table lives as long as the route (its documents
    come and go out of view), and whether TSRE fills anything in it;
  - Open Rails reading W files with the attribute (TSRE writes
    `TSRECollision` and the like already).

## Checked (2026-12-03, part 1)

- displays 105 (+2: `Share` read by both readers, each scope in any case,
  a wrong one and none as before; the key: a clock display without `Share`
  one for all, `Object` one per placed object, `Station` per station,
  `Platform` per platform line, a station's board with `Share ( Route )`
  still one per station, a car's `Object` per car, `Train` per train), on
  QRhi's OpenGL and Vulkan; built all, ctest 11/11.
- Live (EUROPE1, the work folder `~/nebula-display`'s scratch root): the
  Nebula square on station1 seen at two stations, without `Share` one
  document made, with `Share ( Object )` one for each of the three
  placements drawn (the log's `Display "nebula.rml"` lines).

## Checks (planned)

- The displays suite: `Share` read by both readers (each scope, a wrong
  one), and `documentKey`: two placements with `Share ( Object )` two keys,
  without it one; `Station` two keys at two stations; `Input ( Station )
  Share ( Route )` still one per station; a car's `Object` its car.
- Our documents' display-render pictures as before (the key changes
  nothing without `Share`).
