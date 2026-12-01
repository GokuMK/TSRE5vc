# Task 07: The Players' Characters over the Network

Status 2026-12-01: design (the user: "Ok, proceed with 7"), its
questions answered the same day (below); not a go to build. On `feature/server` (worktree `../TSRE5vc-server`) after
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
