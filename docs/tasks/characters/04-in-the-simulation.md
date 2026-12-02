# Task 04: The Character in the Simulation

Status 2026-12-02: built on the user's go ("Ok, proceed"), on
`feature/server`; merged into main 5934a462 with server task 07 (the
user's go, 2026-12-02), not pushed. See "Built" at the end. Written in the server
session (the user, 2026-12-01: "I would 04 here with server side in
mind"), on `feature/server` (worktree `../TSRE5vc-server`), from main
8f908d72. The server's task 07 follows it.

## The user's decisions (2026-12-01)
- **Task 04 here, with the server in mind.** The server's task 07 takes
  it over the network next.
- **One character a player, as now:** the character tasks 02, 03 and 05
  built moves to the simulation's side. No characters written by the
  activity yet.
- **Nothing that blocks later:** several characters for one player, and
  characters the activity owns, must fit without undoing this task.
- After task 07 works: the interface (Explore's Multiplayer). Runs start
  from the server's console, which is enough for now.

## What there is
- **The character is the view's alone.** `Characters::Cast` keeps the
  run's characters (one: `cast.at(0)` in the view, the seats and the
  stations' crowds) and lets them go when the run the view shows changes
  (`SimulationController::shownRun()`). `Character` moves, collides,
  boards, sits and takes the cab on the main thread; the simulation never
  hears of it.
- **Its place is already the simulation's shape:** `Character::Place` is
  a tile and feet, or a train, car and feet in the car's frame
  (task 03's rule: "kept as the core will keep it later").
- **What it reads from the simulation:** the trains as drawn, their
  speeds, the doors as the cars' animations show them (`findUsables`),
  the driven train (`takeDrive`, `cabDriver`).
- **What others read from it:** `StationPeople` takes its seat out of the
  passengers' seats (`setPlayerSeat`) and makes it an agent of a station's
  crowd (`placePlayer`, `cast.at(0)`).
- **The reach:** `RouteCollision::trackDistance` measures it over the
  TDB's vector sections near the character (the view's TDB), against the
  TRK's `TsreCharacterReach` or 100 m.
- **Trains change their cars mid-run:** couplings, Open Rails timetables'
  `$detach`, `$attach`, `$pickup`, `$transfer` (simulation tasks 08 and
  10), `carsVersion`. The core moves each `Vehicle` whole, its id with it.
- **Car ids, only some cars have one.** `Vehicle::id` is the activity's
  car id: its consist's number × 65536 + the car's UiD in the consist, the
  player's train consist 0 and a loose consist its activity object's id
  (Open Rails' `CarID` "0 - UiD" and "object - UiD"). Activity events'
  wagon lists name cars so (`UiD`, consist in the high 16 bits), and the
  work planner matches them by it. **Every AI train's car and every
  timetable train's car is `NoCar`:** they cannot be told apart. The id
  travels in the frames and over the wire already.
- **The host** (`SimulationHost`, the simulation's thread) takes commands
  as queued calls, each with a sequence number, and publishes a frame after
  each command, paused or not.

## Design

### The rule
Movement, collisions, animations and the camera stay on the view's side
(the user's rule for this set). **The simulation keeps where each
character is and what it does, and checks simply that it may be there.**
The view moves its own character at once and never waits for the
simulation; a refusal comes back and puts it where the simulation has it.
Alone, the editor is one player on the local link: the same code a server
runs.

### Where they live: beside the core, not in it
**A keeper of characters** (`Sim::SimulationCharacters`, new), made with
each core (a start, a reset, running back: a new run) and owned by the
host, on the simulation's thread. It reads the core's state (trains,
speeds, cars, stops and doors) and never writes into it.

Not in `SimulationCore` itself:
- **Characters move in real time.** A paused run, one at 16x, or one
  running to a time (Explore's Wait) leaves the character walking at its
  own pace. The core steps in the run's time.
- **The core is deterministic:** its frames are byte-for-byte equal to the
  suites' baselines. Real-time poses mixed into its state would end that.
- **Characters change nothing in the trains' simulation yet:** no train
  waits for a player boarding, and a character is not one of its car's
  passengers (task 03's rule). If that comes later, the keeper tells the
  core through a command, as the view does now.

### A character (plain values, ready for the wire)
- **`id`:** the keeper's number, kept for the run and never reused.
- **`owner`:** whose it is. A player's name (on a server its login; alone,
  the local player, `""`). Later also an activity's.
- **`slot`:** the owner's own number for it, 0 now. Several characters a
  player later are slots 1, 2 and on. A client names its character by its
  slot, so it needs no answer before moving it; the server takes the owner
  from the login, never from the client.
- **`controller`:** the player moving it now, or none. Now it is the
  owner while walking. Fly, and a disconnect on a server, leave it with
  none: it stays as left (standing, seated, riding, holding its cab).
  Switching between characters later only changes who controls one; an
  activity's characters start with none.
- **`human`:** which body (the humans set's list and index, the seed), so
  another player draws the same person (task 07).
- **`place`:**
  - on the ground: a tile and feet;
  - in a car: train, **its car's id** (below) and feet in the car's
    frame;
  - its heading, its velocity in its frame.
- **`doing`:** stand, walk, run, crouch, fall, board (door), step off
  (door), sit (seat), drive (the cab's viewpoint).
- **`seat`:** car and seat, or none.
- **`serial`:** changed by every accepted change.
- **`refusals` and `why`:** a refusal adds one; the owner's view puts the
  character back when the number changes.

The keeper holds a list of characters, not one a player. Every check is a
character's, none a player's.

### Every car a unique id
The user (2026-12-01): a simulation's cars must have unique numbers, and
that is crucial for shunting, which TSRE still lacks; MSTS activities make
them from the train and the car's UiD, and activity events name cars by
it. So the ids that exist stay as they are, and **every other car gets
one in the same form**, made with the run's input (so the server and its
clients make the same, and the input's digest covers them):
- **The player's train and loose consists:** as now, consist × 65536 +
  UiD. Activity events keep matching them unchanged.
- **AI trains and timetable trains** (now `NoCar`): their train's number
  in the run + 1 as the consist's number, × 65536 + the car's UiD in its
  consist. Consist numbers 1 to 32767 are free: MSTS and TSRE number an
  activity's objects (its loose consists) from 32768 (found while
  building: the top-bit range first written here is theirs; 120 wagon
  lists under `~/ORTS` name consists 32768 to 32779), and the player's
  train is 0. Open Rails names these cars "AI3 - 2" (activities) and
  "0003_002" (timetables), by their place in the train, and gives a
  timetable's cars new names at each `$attach` or `$detach`. TSRE's last
  through them: a car keeps its id for the whole run.
- **A UiD repeated in one consist** (a badly made consist): told in the
  run's messages; the later car gets the lowest free number of its
  consist, so ids stay unique (`UniqueCarIds`). An event naming that UiD
  still matches the first car. A timetable train made of the same consist
  twice repeats its UiDs as a matter of course: given free numbers, not
  told.
- **Kept through every split and join:** couplings, `$detach`, `$attach`,
  `$pickup`, `$transfer`. The core moves vehicles whole already; checks
  prove each case keeps the ids.

A character rides its car by this id, not by an index: after a split it
is in the train its car went to. Walking between cars (task 05) names the
next car's id. The frames change only in these cars' ids: the baselines'
differences are checked to be those alone. Later shunting work (the
player's own couplings and wagon lists in more places) builds on the same
ids.

### Commands (the view's, through the link)
`SimulationLink::character(slot, command)` (new): the local link queues
it to the host as other commands; the remote link sends it in task 07
(nothing until then: on a server's client the character works as today,
for itself only).
- **Place:** put at a place (Walk, Here, Explore's start, back on the
  ground after its train is gone). Makes the slot's character when there
  is none.
- **Pose:** where it is and what it does. Sent 15 times a second while it
  moves or turns, once a second while still. Each pose carries the view's
  own clock.
- **Board and step off:** a door of a car, sent as the steps begin (task
  03's script), then poses in the car's frame.
- **Sit and stand up:** a seat of its car.
- **Cab:** at the driver's place, standing in the cab. Drive and Leave
  stay the link's own commands (Drive without a body stays: the editor,
  the Join button).
- **Let go** (Fly): its controller none, the character left as it is.

### The checks (simple, as the roadmap says)
1. **Speed:** from its last accepted place, no further than 8 m/s over the
   time between the two poses, plus 0.5 m. The time is the view's clock,
   kept honest against the keeper's: the poses' times may not run more
   than a second ahead of real time. Network delays then refuse nothing.
   A fall is not limited, a climb is.
2. **The reach:** on the ground, within the route's reach of a track
   (`TsreCharacterReach`, else 100 m), plus 2 m. Measured over the run's
   track network (`TrackNetwork`'s lines, an index made once a run on the
   simulation's thread), not the editor's TDB.
3. **In a car:** its train runs, its car (by id) is in it, the feet within
   the car's length and 1 m more, 4 m of its middle across (the views
   board in the car's frame from outside its doors), 2.5 m below to 6 m
   above the rail.
4. **Board and step off:** the train standing, a door of that car open
   (an AI train standing at a station stop until 3 s before it leaves; a
   driven train's as its doors' values say; the side is the view's), and
   the ground within 5 m of the car's sides and ends. The cab's door: the
   train standing only. **Onto or off a car's floor without a door** (the
   view's rule: the floor under its feet decides, task 03): its train
   slower than 0.5 m/s (a frame's lag allowed), the ground within 5 m of
   the car; off or onto a moving train refused (jumping is the later
   question).
5. **Between cars:** the next car of the same train, coupled to it.
6. **A seat:** no other character's.
7. **The cab:** its train's cab car.

Not checked: walls, floors and objects (the view's collisions).

**Refused:** the keeper keeps its last place; `refusals` and `why` tell
the owner's view, which puts the character back there (`start` at the
place, or into its car), and logs why ("Character put back: the doors are
shut").

### What the keeper does by itself
- **A split or a join:** characters in a car go with their car's id.
- **A train gone** (its path's end, joined to standing cars): its
  characters are marked off their train with the car's last place. The
  owner's view steps it out on the ground where it was, and its next
  pose is taken as its place.
- **A new run:** no characters, as the view lets them go now. Later the
  activity's characters come from the run's input at its start.

### Frames
`SimulationFrame::characters`: the list, shared with the frame before
while nothing changed (as standing trains), with a serial. Paused, each
command publishes a frame already.

### The view
- **`Cast`** keeps characters by the keeper's `id`. Its own (owner me,
  slot 0) is the player's. `cast.at(0)` goes.
- **Walk, Here, Explore's start:** the view finds the place
  (`placeNear`), starts its character at once and sends Place.
- **Using things** (doors, seats, the cab) sends their commands. Walking
  between cars sends the next car's id.
- **A refusal** puts it back.
- **`StationPeople`:** its own character's seat and place as before
  (`setPlayerSeat`, `placePlayer`: the Cast's, no frame's wait). Other
  players' characters (their seats, the crowds walking round them) come
  with task 07, which draws them: alone there are none.
- **Others' characters:** none alone. Drawing them from the frames is
  task 07's.
- **Its car found again by id:** a split or a join makes the view's cars
  anew (`refit`); the character used to fall out of its car then (task
  03's "its car gone"). Now it finds its car by its id in whatever train
  it is.

### Later, and what keeps it open
- **Several characters a player:** more slots; switching sends "control
  slot n".
- **The activity's characters:** owner the activity, from the run's input
  at its start, no controller until a player takes one.
- **Task 07:** the command over the wire, the frames' characters part,
  the server's owner from the login, others drawn and interpolated.
  Interest later.

## Steps
1. **Every car a unique id:** AI and timetable trains' cars given theirs
   with the run's input, repeated UiDs told and given free ids, the
   player's and loose consists' as now. Checks: unique ids on EUROPE1's
   activities and PRUDNIK's timetable; kept through a coupling, `$detach`,
   `$attach`, `$pickup`, `$transfer`; activity events' wagon lists
   matching as before. The session baselines differ only in those cars'
   ids. Suites: `simulation-coupling`, `simulation-work`,
   `simulation-session`, `server-simulation`, `simulation-wire`.
2. **The keeper:** its state, commands, the seven checks, the reach's
   index, the frames' part, splits and gone trains. A new suite,
   `simulation-characters` (no window): place; poses accepted; too fast
   refused; past the reach refused; boarding refused with the doors shut
   and accepted at a stop; a seat taken twice refused; a character carried
   through a `$detach`; a gone train's character marked; a new run with
   none; poses while paused published.
3. **The link:** `character()` on the local link through the host; the
   remote one says nothing yet.
4. **The view:**
   - the Cast by id;
   - Walk, Here and Explore send Place, and the poses, uses, seats and
     cab go through the keeper;
   - refusals put the character back;
   - `StationPeople` reads its seats and crowds from the frame;
   - a gone car's character is put on the ground.

   A way to make a refusal for checks: a `TSRE_CHARACTER_*` switch, for
   example one sending a pose 20 m ahead.
5. **Checks and docs:**
   - every suite;
   - the server suites;
   - captures: walking, boarding at a stop, sitting, the cab (sit, stand,
     out by its door), between cars, a refusal put back, Explore's Walk.

## Questions
Answered by the user (2026-12-01); answers, not a go:
1. **A character left without a controller** (Fly now; a disconnect on a
   server in task 07) stays where it is for the run and is its owner's
   again on Walk (by name, so after logging in again too). **Yes.**
2. **The speed limit:** 8 m/s, the character runs at 4, a fall unlimited.
   **Yes.**
3. **Car ids** (step 1). **Yes, with care:** unique car ids are a
   simulation's own need and crucial for shunting (MSTS: the train and the
   car's UiD; activity events name cars by it), not a character's detail.
   Written as "Every car a unique id" above: the activity's ids kept, the
   other cars given theirs in the same form.

## Built (2026-12-01)
On `feature/server` (worktree `../TSRE5vc-server`), from main 8f908d72.

### What changed while building
- **Car ids' range:** the design's top-bit range would have met the
  activity's loose consists (numbered from 32768); the train's number in
  the run + 1 instead (above).
- **Onto or off a car's floor without a door:** the view does it (the
  floor under the feet decides, task 03), so the keeper allows it while
  the train is slower than 0.5 m/s and the ground is within 5 m of the car.
- **The car's box** is wider (4 m across, 2.5 m below the rail): the
  views board and step off in the car's frame from outside its doors.
- **A refused Place** leaves a new character not placed; its owner's next
  pose is tried as its place. A character's car gone: its owner's next
  pose is taken as its place too (within the reach). First 20 m of the
  car's last place: Explore's time-lapse wait showed the view's last sight
  of the train 90 m from the keeper's (frames apart at that speed).
- **A train off the track** (its run ended) is gone for the view too: its
  cars no floors for the character, its riding character out on the
  ground (`RouteCollision::placeCars`, `Character::placeCar`). The view
  kept such cars as last drawn: in Explore's wait the character, put back
  on the ground, stood on the gone car's floor again and was refused six
  times a second.
- **Place moves it anywhere within the reach** (Walk, Here, Explore's
  start), as the editor's Here does now; a server's permissions may limit
  it later.
- **Spaces:** a train's poses (`TrackPose`, the TDB's draw positions) are
  MSTS's: a tile and z north. The character's place is the editor's: the
  tile's z and its local z turned (`CarPlacement::placeCar`). The keeper
  turns the poses (`CarMiddle`, its track lines).

### The code
- **Car ids** (`SimulationInput.cpp`): `CarId`, `vehiclesOf` gives every
  car one, `UniqueCarIds` before the activity's events read them; a
  consist repeating a UiD told in the run's warnings.
- **The keeper** (`src/tsre/sim/SimulationCharacters.h/.cpp`): the state,
  commands and checks; the track's lines from the run's `TrackGeometry` in
  64 m cells (a point every 4 m), made when first needed;
  `FindCar`, `CarMiddle`. `TrackGeometry::nodeSlots`;
  `SimulationInput::characterReach` (the TRK's `TsreCharacterReach`, in the
  input's digest).
- **The host** makes a keeper with each core, takes `character()`
  commands (a frame published after each, paused too) and puts the list
  in every frame (`SimulationFrame::characters`, `characterSerial`,
  `characterOf`).
- **The link:** `SimulationSession::character(owner, command)`,
  `SimulationLink::character()` (the local link's owner the local player;
  a remote link's nothing until task 07) and `player()`.
- **The view:** `SimulationController::character()` and
  `characterState()`; `Character` tells Place, its poses, Board, StepOff,
  Sit, StandUp, Cab and LetGo (`tell`, `tellPose`), puts itself back on a
  refusal (`heedKeeper`), finds its car by id (`placeCar`); `Cast::own`
  in place of `at(0)`.
- **A switch for checks:** `TSRE_CHARACTER_TELEPORT=<metres>` tells one
  pose, a second after the place, that far ahead: refused and put back.

### Checks
- **`simulation-characters`** (new, 35): placed and refused beyond the
  reach, a refused one's next pose as its place; walking taken, 5 m in
  0.1 s refused (its place and serial), a clock running ahead held to
  real time; a passenger door away from a station refused, the cab's door
  taken, then in the car's frame, 30 m along a 20 m car refused; onto a
  standing car's floor without a door; seats (taken twice refused, freed);
  the next car taken, one two away refused; the cab; let go; a split
  carrying the character to train 1, its car gone (on the ground, a pose
  still in it waited out, one beyond the reach refused, one 60 m along
  taken); the moving train (off it and stepping off refused, riding on);
  the host (a run's first frame none, a Place paused in the next frame, a
  reset none); `UniqueCarIds` (the player's and a loose consist's ids
  kept, an AI train on a loose consist's number moved whole, repeats
  given free numbers, the loose consist's told).
- **Car ids** (`timetable-commands-more` 48): every car its train's
  number + 1 and its UiD, none repeated; kept through the shunting
  fixture's `$detach`, `$attach`, `$pickup` and `$transfer` (each train's
  ids after the run as expected).
- **Frames:** `simulation-session` dumps on EUROPE1 (lclsrvce, with the
  driven part) and PRUDNIK (PSK_2026) equal main's binary's line for
  line but the cars' ids; no car without an id, none repeated in a frame.
  (A first comparison differed in the driven train's values: the copied
  binary found no `appdata` beside it, its loco script missing.)
- **Spaces** (`simulation-session`, new check): each car's middle as the
  keeper reads it where the view draws it (342 cars on EUROPE1, 1012 on
  PRUDNIK, 0.000 m apart) and on the keeper's track lines (at most 0.25
  and 0.33 m off: the lines' 4 m points on curves).
- **Live, PSK** (`characters-trains-views.json`, Raszowa, train 10):
  Here in the car, seat 42, up, out by door 3, back in by it, riding
  700 m on: every command told and taken, nothing put back (images in
  the worktree's `build/characters-trains-views/PRUDNIK/c04b`).
- **A refusal, live** (`characters-walk-views.json` with
  `TSRE_CHARACTER_TELEPORT=20`): "too fast (20.00 m in 1.37 s)", put
  back, walking on as before.
- **Explore** (`explore-start`, `explore-wait` on EUROPE1 and PRUDNIK, as
  main's binary: 73, 14, 40, 61): first the wait's riding character
  looped (a gone train's ghost car, above), then a fast run's lag gave a
  refusal at a train's end now and then; after the fixes no put-back in
  six runs.
- **Full check** (the final build): `all` built; 133 of 163 app suites
  end with 0, the other 30 as with main's binary (a route, content, glTF
  samples, Vulkan or arguments); `simulation-ui`'s loose consist check
  and `script`'s deadline check fail now and then under load, with
  main's binary too, and pass alone. `server` 172, `route-switch` 16,
  `driving` 83, `server-simulation` 59 EUROPE1 / 56 PRUDNIK,
  `simulation-wire` 54 / 9, `simulation-route` EUROPE1 9 (PRUDNIK's 3
  failures as before), `timetable-route` 3, ctest 11/11.
