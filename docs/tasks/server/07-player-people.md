# Task 07: The Players' Characters over the Network

Status 2026-12-02: built on the user's go ("Ok, all seems clear.
Proceed."), on `feature/server`; merged into main 5934a462 (the user's
go, 2026-12-02), not pushed. See "Built" at the end. On `feature/server` (worktree `../TSRE5vc-server`) after
[characters task 04](../characters/04-in-the-simulation.md) (0da17eac).
After this task: Explore mode's Multiplayer (the user, 2026-12-01).

## The goal
The roadmap's point 5 over the network: each player's character kept by
the server's simulation, as its trains are. A client moves its own
character and tells the server; the server checks it and puts it right
when it refuses; every client sees the other players' characters, riding
the trains with them.

## What there is (task 04)
- **The keeper** (`Sim::SimulationCharacters`) beside the core on the
  simulation's thread: characters by owner and slot, their commands and
  checks, refusals the owner's view heeds, their list in every frame
  (`SimulationFrame::characters`).
- **The local link** gives the local player's commands to it (owner the
  local player, empty). **The remote link sends nothing** (a server's
  client's character is its own alone: nothing checks it, nobody sees it).
- **The view** tells the keeper what its character does, puts it back on
  a refusal, and finds its own state in the frames by its owner
  (`SimulationLink::player()`, empty) and slot.
- **Every car has a unique id** (task 04), on the wire already: a
  character in a car is placed by it on every client.
- **The server** (`SimulationServer`): a client's records, permission
  checked (`RouteEditorServer`: Drive, Leave, Command and Share as
  "drive", the rest "watch"); a client ready for the run (its input the
  same); its name as the others see it (unique: a second connection of
  "jan" is "jan2"), which the welcome tells the client; Ready(false) and
  a disconnect handled (a crew left).
- **The frames** go to every ready client, encoded once (whole for a
  client without the frame before, else what changed: parts with their
  serials).

## Design

### The command over the wire
- **A new record** `Wire::Kind::Character` (16), a client's: the run, the
  slot and the command (`Sim::CharacterCommand`'s values: its kind, the
  place on the ground or in a car by its car's id, heading, velocity,
  what it does, the door, seat or viewpoint, the view's clock, its body).
- **The server** takes it from a client ready for the current run (as
  Command), checks the permission (as driving: every player may, until
  permissions), and gives it to the session as the command of that
  client's user: **the owner is the user the client logged in as, never
  the client's say**. A client names only its slot.
- **One connection a registered user** (the user, 2026-12-01): a user's
  name is its characters' owner. With the users file
  (`core.network.serverAuthenticationMode` `file`: `users.json`'s users
  and passwords) a user is never logged in twice: **a second connection
  takes the user's place**, the first told and closed (a player whose
  network dropped comes back before the server notices the old
  connection is dead). Today it is let in as "jan2" (`RouteEditorServer`,
  the name made unique for everyone): that rule was meant for guests only
  (the user).
- **Guests** (the mode `none`, the default: anyone, any name, no
  password) keep it: a guest asking for a name taken gets a new one
  ("jan2"), and with it a character of its own. A guest's name proves
  nothing: a guest logging in later as a name gone takes that name's left
  character (anyone could log in as anyone there anyway).
- **The remote link** sends it (`RemoteSimulationLink::character()`);
  its `player()` is the welcome's name, so the view finds its own
  character in the frames and heeds its refusals as it does alone.

### The characters in the frames
- **The frame's characters part**, its serial with it, as the frame's
  other parts: none (no keeper), the same as the frame before, the whole
  list, or only those changed since the frame before (each character's
  serial past the frame before's) and the list's length (characters stay
  for the run: none goes).
- **Every character to every ready client** for now (a few players:
  about 80 bytes a character that changed, 15 times a second while it
  moves: 10 players walking are about 0.2 Mbit/s a client, beside the
  trains' 0.6). Interest (only those near) comes with the trains'
  interest, later.

### A player gone
- **A disconnect or Ready(false)** (the view no longer shows the run):
  the server lets its characters go (LetGo for its name): they stay where
  they are, standing, sitting or riding, as the user answered for task
  04, seen by the others.
- **Back** (the same user logged in again): Walk takes the character
  where it was. The view finds its own in the frames and none in its
  Cast: the character is made at the keeper's place (on the ground, or in
  its car by its id) instead of at the camera.
- **Later, with the activity's characters** (the user, 2026-12-01): a user
  gone loses its right to a character after some time, and another user
  may take it. Not in this task (one character a player, its own).

### Others' characters drawn
Each client draws the characters of other owners from its frames.
- **The Cast** keeps them by the keeper's id beside the player's own (its
  own is never taken from the frames: the view moves it).
- **A shown character** (`Character`, not controlled): no keys, no body
  against the world; its place set each frame from the frames, **0.1 s
  behind** (between the two states around that time, by their frames'
  times): on the ground its tile and feet; in a car its car (found by its
  id in the view's frame) and its feet in the car's frame, so it rides
  with the train as smoothly as the train.
- **Its body** from its state's human (the humans set's file), else the
  route's, as the player's own.
- **Its animation as its owner plays it** (the user, 2026-12-01: "pass
  the character's animation used now with its position"): each pose
  carries the clips its owner's view plays (`Locomotion`'s plays: each
  clip by its name in the shared clips file, its time and weight); the
  keeper keeps them with the state, unchecked, and the frames carry them.
  Others play the same clips, their times run on between poses and set
  again by each: walking, running, sitting down, the steps through a
  door, a jump, all as the owner sees them. By name, so clients whose
  clips file orders them otherwise agree. A pose goes when the clips or
  their weights change (not their times alone), so a character standing
  still still sends once a second.
- **Its name over its head** (the user, 2026-12-01: now, not with
  Explore's menus): its owner's user name, as the editor draws other
  users' names (`ClientInfo`'s `TextObj`, turned to the camera), within
  30 m; **greyed while nobody moves it** (its player gone). The player's
  own has none.
- **Left far away** (past the own character's rest distance from the
  camera): not drawn, as a left character now.
- **The station's people** walk round other characters on the ground (as
  round the player's own, `placePlayer`), and a seat another character
  sits on is taken for them too (`setPlayerSeat` for each, by car id).

### Joining a cab by sitting down
Sitting at a driven train's driver's place drives it (task characters
03): on a server that is Drive, which joins the crew when its first player
shares the cab (task 06) and is refused otherwise (the character stays
standing). Nothing new: the Join button stays.

### Versions
The frame's layout and a new record: the wire's version 4,
`NetworkMessage::Protocol` 3 (an older client is refused at its hello).

## Steps
1. **The wire:** `Kind::Character` and its coding; the frame's characters
   part (none, same, whole, changed); the versions. `simulation-wire`:
   both coded and read back the same; a frame after a change carries only
   the changed character; a client without the frame before gets all.
2. **The server:** one connection a registered user (the second takes
   its place), guests renamed as now; the record taken
   (run, ready, permission), the owner its user; LetGo on a disconnect
   and on Ready(false). `server` suite,
   scripted clients: one places its character, the other sees it in its
   frames, owned by the first's name; a client naming another's slot only
   moves its own; a pose refused comes back in its owner's frames; a
   disconnect leaves it not controlled; the same name back takes it again.
3. **The client:** the remote link's `character()` and `player()`; Walk
   after logging in again takes the keeper's character.
4. **Others drawn:** the clips in the pose, the keeper's state and the
   frames; the Cast's shown characters from the frames, interpolated 0.1 s
   behind, riding by car id, playing their owners' clips; their names
   (greyed when left); the station people round them and their seats
   taken.
5. **Live** (PRUDNIK, the server paused at a station and run on, two
   capture clients as task 06's): A walks on the platform, boards and
   sits; B's views show A's character walking, boarding, sitting and
   riding; bytes a second as sent; a refusal over the wire
   (`TSRE_CHARACTER_TELEPORT` on A) put back on A, and B sees no jump.
6. **Docs:** this task's results, the roadmap, the characters set's
   roadmap.

## Questions
Answered by the user (2026-12-01); answers, not a go:
1. **The owner:** the user name. No two connections of one user (the
   server's "jan2" goes); later, with the activity's characters, a user
   gone loses its right to a character after some time and another may
   take it.
2. **A player gone:** its name shown greyed.
3. **Names over others' characters:** now (Explore's task is the menus).
4. **Others through a door:** "Can't we just pass the character's
   animation used now with its position?" Yes: the clips its owner plays
   go with each pose (above).

5. **A second connection of a logged-in user:** for registered users it
   takes the user's place, the first told and closed (the user: "for
   registered users replacing is the right choice"); guests are renamed
   as now ("I made this rule only for guests"). Guest logins are still
   there: the default mode, anyone may log in.

## Built (2026-12-01)
On `feature/server` (worktree `../TSRE5vc-server`), after characters task
04 (0da17eac).

### What changed while building
- **A registered user's second connection** kicks the first ("kicked (
  logged in again elsewhere )": the client does not reconnect, so two
  machines never take turns), its crews and characters let go at once,
  before the new connection may take them. The server suite's check of a
  user renamed "real2" (task 02's review) now checks the replacement.
- **A player back on a new connection** starts its pose clock afresh: the
  keeper takes a pose whose clock went back as a new start of the clock
  (its moves still checked from there).
- **Each player another person:** on a server a player who chose no
  human gets one picked by its user name (the server's pick, the same
  for everyone), so players do not all look the same.
- **Names:** white with a black outline, grey while nobody moves the
  character; within 30 m, just over its head's joint (seated too: under
  a car's ceiling); 0.8 by 0.1 m (the user: half the first size), painted
  at four times the size; white (grey when left) on a darker
  half-transparent rounded box (the user, 2026-12-02). `TextObj` as the
  editor's other users' names (the user, 2026-12-01: the map's labels are
  its own atlas, painted for its flat projection), given a background:
  `TextObj::setBackground` and the painted texture's `bg:#AARRGGBB` (a
  rounded box the text's width), such a label drawn in the blended pass;
  other labels as before.
- **The character's human chosen by its player, given by the server**
  (the user, 2026-12-01: "the server gives character shape name and its
  namespace, for now only appdata; a player could choose in its settings
  its preferred skin, sent on login"): the setting
  `core.explore.character` (System, Explore mode: a human's file in
  appdata's humans, empty: picked); the hello's `character ( "appdata"
  "<file>" )`; the server takes it when it is one of appdata's humans,
  else picks one of them by the player's name (`HumanSet::appdataHuman`),
  logs it ("its character appdata woman2.glb") and puts it on every
  command of that player's characters (never the client's own say); every
  client draws that human (`humanSpace`, `human` in the state). Alone,
  the setting picks the player's own (appdata), else the route's set as
  before.
- **The station people** walk round up to 16 characters (the player's own
  and others'); others' seats are taken for them as the player's is.

### The code
- **The wire** (`SimulationWire`): `Kind::Character` (16),
  `EncodeCharacter`/`DecodeCharacter`; the frame's characters part after
  the heard trains (none, same, whole, those changed since the frame
  before by their serials); version 4; `NetworkMessage::Protocol` 3.
- **The keeper:** `CharacterPlay` (a clip by name, time, weight) in the
  state and the commands; LetGo with slot -1 for all of an owner's; a
  pose's clock going back restarts it.
- **The server** (`SimulationServer`): the Character record from a ready
  client of the current run, its owner the client's user; its characters
  let go on a disconnect and on Ready(false); the permission check counts
  it as driving (`RouteEditorServer`). One connection a registered user;
  guests renamed as before.
- **The client:** `RemoteSimulationLink::character()` and `player()` (the
  welcome's user, `RouteEditorClient::readWelcome`).
- **The view:** `Character` tells its clips with each pose (`playsNow`,
  a pose when they change); a shown mode for others (`show`,
  `updateShown`, `nameAt`); Walk takes the kept character back
  (`RouteEditorGLWidget::walk`); `Cast::showOthers` (the frames' history,
  0.1 s behind, interpolated in the car's frame or on the ground, names);
  `StationPeople::setOtherSeats` and several characters' agents.

### Checks
- `simulation-wire` 17: a client's command and the frames' characters
  (whole, the same, only the two changed: 525 bytes against 663 whole)
  read back the same; a client joining late gets all.
- `server` 173: a registered user logging in again kicks its earlier
  connection (and the client's user in use elsewhere: the other kicked).
- `server-simulation` 67 EUROPE1 (8 new): a scripted client's
  character placed (owned by its user, its clips with it), a pose 20 m on
  in 0.1 s refused and told in the frames, its player gone (not
  controlled), back on a new connection (its clock afresh: the same
  character moved again), a guest asking for a taken name renamed "mia2",
  this view's own found by its player's name; the human its player chose
  at the login on its character (the command's own said another), a
  human asked for that is not appdata's ("../../secret.glb") replaced by
  one picked from appdata.
- `settings` 306 (the new setting).
- **Live** (`~/server-07/live/run.sh`, PRUDNIK PSK_2026, the server
  paused at 12:11 with train 10 standing at Raszowa; three capture
  clients, the console lining them up by `simulateTo`):
  - **cia** walks on the platform with `TSRE_CHARACTER_TELEPORT=20`: the
    pose 20 m ahead refused by the server ("too fast (17.99 m in 0.74
    s)") and the character put back. Its walk also had one refusal of
    its own (1.97 m in 0.07 s): the capture harness walks 2 s in a
    fraction of a second (its pace is not real), which the server's real
    time does not allow; a player's character never moves faster than
    real time (a frame's step at most 0.1 s).
  - **ana** (`--set core.explore.character=woman2.glb`) steps into car 1
    (Here) and sits on seat 42; the server: "ana logged in, its character
    appdata woman2.glb", cia (none chosen) "appdata man2.glb".
  - **bea** sees ana's character, woman2 as ana chose, in that seat from
    the aisle and through the window, its name over its head in white
    while ana is there, grey after ana left, and riding with the train
    700 m on (12:12:40).
  - Found and fixed on the way: a clip its owner held at its end ran on
    and started over on others' screens (ana sat, bea saw her getting
    up); the name's outline (3 px) covered its letters (painted at four
    times the size now); the name over the feet was above a car's ceiling
    for a seated character (now over the head's joint).
  - Images in `~/server-07/live/out/PRUDNIK` (`bea/bea-inside-a.png`,
    `bea-inside-left-a.png`, `bea-riding-a.png`, `bea-window.png`,
    `ana/ana-sit-third.png`).
- **TextObj's other users unchanged** (the user, 2026-12-02: "you changed
  a core object, check other usage examples"): captures from this branch
  built without the background and with it, both run from the same folder
  (a binary reads its settings and appdata beside it: the first
  comparison, with a copy elsewhere, differed by its profile alone), are
  byte for byte the same in 15 views: EUROPE1's winterun yard (its loose
  consists), its speed zone and Settle's markers; PRUDNIK's TDB and road
  lines at Raszowa and the names of its markers mostek, przejazd and
  droga1 (`~/server-07/textobj`). `paint-text` 13 (a box behind the text:
  half transparent round it, the text opaque, beyond it transparent).
