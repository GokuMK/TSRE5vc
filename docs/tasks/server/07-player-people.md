# Task 07: The Players' Characters over the Network

Status 2026-12-01: design (the user: "Ok, proceed with 7"), not a go to
build. On `feature/server` (worktree `../TSRE5vc-server`) after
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
  client's name: **the owner is the server's name for the client, never
  the client's say**. A client names only its slot.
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
- **Back** (the same name, the old connection gone: logging in again
  gets "jan" back, not "jan2"): Walk takes the character where it was.
  The view finds its own in the frames and none in its Cast: the
  character is made at the keeper's place (on the ground, or in its car
  by its id) instead of at the camera.
- A second connection of a user while the first is there is another
  player ("jan2", its own character).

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
  route's, as the player's own; **its clips** from its velocity and what
  it does: standing, walking, running, crouching, falling (the jump's
  loop), sitting (the sitting clip at its place, facing its way), at the
  driver's place sitting. Going through a door it walks up or down (its
  places from the poses); the steps' clip for others later.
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
2. **The server:** the record taken (run, ready, permission), the owner
   its name; LetGo on a disconnect and on Ready(false). `server` suite,
   scripted clients: one places its character, the other sees it in its
   frames, owned by the first's name; a client naming another's slot only
   moves its own; a pose refused comes back in its owner's frames; a
   disconnect leaves it not controlled; the same name back takes it again.
3. **The client:** the remote link's `character()` and `player()`; Walk
   after logging in again takes the keeper's character.
4. **Others drawn:** the Cast's shown characters from the frames,
   interpolated 0.1 s behind, riding by car id, their clips; the station
   people round them and their seats taken.
5. **Live** (PRUDNIK, the server paused at a station and run on, two
   capture clients as task 06's): A walks on the platform, boards and
   sits; B's views show A's character walking, boarding, sitting and
   riding; bytes a second as sent; a refusal over the wire
   (`TSRE_CHARACTER_TELEPORT` on A) put back on A, and B sees no jump.
6. **Docs:** this task's results, the roadmap, the characters set's
   roadmap.

## Questions
1. **Owner by the name the others see** (a second connection of "jan" is
   "jan2", with a character of its own; "jan" back after a disconnect
   takes its character again): proposed. Or by the account (both
   connections of "jan" one player: then which moves the character?).
2. **A player gone: its character stays** where it is, idle, seen by the
   others (task 04's answer). For others, a sign that nobody moves it (a
   name greyed, later with names) or nothing for now: proposed nothing
   for now.
3. **Names over other players' characters** (as the map's train labels):
   later, with Explore's Multiplayer (proposed), or now.
4. **Others going through a door:** they walk up or down where the poses
   put them, without the steps' clip, in this task (proposed); the clip
   needs the door in the state (a later touch).
