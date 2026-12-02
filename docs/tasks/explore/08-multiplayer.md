# Explore task 08 - Multiplayer: a server's address and login, then its run

Status 2026-12-02: designed and built on `feature/explore` the same day
(the user's go: "you can implement it yourself based on previous explore
ui work"). Part of the [explore set](00-task-roadmap.md); builds on the
server set (tasks [05](../server/05-simulation-on-the-server.md),
[06](../server/06-players.md), [07](../server/07-player-people.md)) and
the characters' task 04.

## The user's request (2026-12-01/02)
- After server task 07 works, the interface: "When 7 works, then we can do
  interface. Starting from a console is enough." Runs still start from
  the server's console only.
- The design proposed in the conversation (a Multiplayer window beside the
  menu: page 1 the servers and the login, page 2 the server's run), with
  the user's answers:
  1. **A list of servers, remembered.**
  2. **Passwords:** the secrets file is read only in TSRE, and keeping
     random servers' passwords in the file holding serious data (API keys,
     paid services' passwords) is not a good idea. **By default the
     password is kept in the server list.** Two other choices: **the
     secrets file**, where the player types a secret's key, not the
     password; and **no storage**, the password typed and used once.
     Password managers maybe later.
  3. **The character:** "Depends on the difficulty, but just a name list
     would be enough."
  4. **Leave disconnects** and goes back to the Multiplayer window.
- **Page 2 in a run** (to switch train or station) is wanted, but its F-key
  is not decided; the same is open for local timetables. Left for later
  here too.

## What TSRE has already (checked 2026-12-02, main f9475441)
- **The client** (`RouteEditorClient`): made at TSRE's start from
  `core.network.clientLogin` (`user:password@host:port`, `{secret:ID}`
  resolved from the secrets file), in `main.cpp`, for the editor only
  (`--explore` ignores the setting). A second constructor takes the
  address, the user and the password. It logs in (hello, challenge,
  welcome), learns the route the server serves, loads it with
  `RouteClient`, reconnects on its own when the connection drops (the route
  refreshed in place), and does not reconnect after a refusal or a kick
  (`kicked`, "logged in again elsewhere"). The editor's code asks
  `Game::serverClient != NULL` everywhere (`Game::ServerMode` only in
  `main.cpp`), so a client made later works the same.
- **The run on a client** (`RemoteSimulationLink`): the server announces
  its run; the client makes its own input from the data sent, compares
  digests, then shows the run (frames at 30/s). Drive a train
  (`SimulationController::drive`: on a server the crew; a shared cab is
  joined by the same call), Leave, the crews (`crews()`, `drivers(train)`),
  the characters (task 07: the player's character placed by the server's
  keeper; others drawn with their names). Any Drive follows its train, the
  camera in its cab.
- **The users on the server:** `RouteEditorClient::clientUsersList` (the
  server's `users_info`).
- **The route's files on a client** come through `RouteFiles` from the
  server's memory; the client never reads its own copies of them, nor
  lists a route folder. `Lists::routeStations` reads the disk (not for a
  client); the loaded track database has the platforms' stations.
- **The Explore window** (tasks 02 and 05): one document
  (`explore-menu.rml`) holding the menu and the window, its model
  `Explore::Panel`; the run (`Explore::Run`): the loading screen, Drive or
  Walk (the platform found with `walkPlatform`, the character placed with
  `walkPlace` and `exploreWalkFrom`), the game menu, the wait (task 06:
  at 1x on a server's run), the track monitor.
- **The character's human** (server task 07): the setting
  `core.explore.character`, a file of appdata's basic set (20 humans),
  sent in the hello; empty: picked by the player's name.
- **The secrets file** (`secrets.json` beside the profile's settings):
  `SettingsManager::secretValue(key)` reads a secret.

## Design

### The menu
Multiplayer is no longer greyed. It opens the **Multiplayer window**, a
second window of `explore-menu.rml` beside the menu, as Explore opens its
own (the same keys: Right or Enter in, Esc or Left back to the item).
Its data model is `multiplayer` (`Explore::Multiplayer`); the Explore
window's model moves from the document's body to its window.

### Page 1: servers
```
┌ Multiplayer ──────────────────────────────────────────────────┐
│ Servers               │ Name       [ PSK test            ]     │
│ ▌PSK test             │ Address    [ psk.example.org:47011 ]   │
│  Local                │ User       [ jan                 ]     │
│  + Add a server       │ Password   [Server list|Secrets file|  │
│                       │             Don't keep]                │
│                       │            [ •••••••             ]     │
│                       │ Character  [ Woman 2 (jacket)    ]     │
│                       │                                        │
│                       │ [ Remove ]   status line   [ Connect ] │
└───────────────────────────────────────────────────────────────┘
```
- **The list** is the profile's `servers.json` (beside `explore.json`;
  format `tsre-servers`, version 1): each server's name, address, user,
  password storage, and the password or the secret's key. The last server
  connected to is chosen when the window opens. "+ Add a server" makes a
  new one ("Server 2", empty fields).
- **Password storage** (the user's answer 2):
  - **Server list** (the default): the password kept in `servers.json`,
    as typed.
  - **Secrets file:** the field takes a secret's key; the password is
    read from the secrets file when connecting
    (`SettingsManager::secretValue`). TSRE never writes that file. A
    missing key: "No secret network.psk in the secrets file."
  - **Don't keep:** typed for this connection only (kept in memory while
    it lasts, for the client's reconnects); never written.
- **Character:** a picker of the basic set's humans by a readable name
  ("Woman 2 (jacket)" for `woman2_jacket.glb`), with "By your name" (the
  server picks one from the name) first. It is the setting
  `core.explore.character`, saved with the profile.
- **Connect** saves the server's entry, makes the client
  (`RouteEditorClient(url, user, password)`, `Game::serverClient`), and
  shows its progress in the status line: connecting, logging in, loading
  the route PRUDNIK, the reasons it failed (the client's own texts: cannot
  connect, wrong user name or password, refused: another TSRE version).
  The window stays usable; Connect becomes Disconnect.
- **Remove** deletes the chosen entry.

### Loading the server's route
The welcome names the route; the view enters it (`exploreEnterRoute`,
the client's `RouteClient` loads it from the server's answers while the
GUI thread runs). The menu stays over it; the status line counts the
seconds. Once the route is in, the window turns to page 2. The route the
server switches to later (`routeSwitchNeeded`) is entered the same way.
The camera stands where the route's start puts it: the route is the
menu's background while connected.

### Page 2: the server's run
```
┌ < Disconnect   PSK test · PRUDNIK ───────────────────────────┐
│ PSK_2026 · 12:11:30 · running                                 │
│ Players: jan (drives 1051_KS_S1), ola (walking), you          │
│ Train        Starts  From        To           Engine   Driven by │
│ ▌1051_KS_S1  10:51   Kedzierzyn  Opole Gl     EN57     jan     │
│  1156_R46421 11:56   Opole Gl    Nysa         EN57             │
├───────────────────────────────────────────────────────────────┤
│ [ Drive | Walk ]  Station [ Raszowa ]   status    [ Start ]  │
└───────────────────────────────────────────────────────────────┘
```
- **The heading:** "< Disconnect", the server's name and its route.
- **The run line:** the activity's or the timetable set's name, the run's
  time (its frames'), running or paused (the console's).
- **The players:** the server's users (`users_info`), each with what it
  does: drives a train (the crews), walking (a character of its in the
  frame), you.
- **The trains** of the run, from its input (both kinds: an activity's
  player train and its AI trains, a timetable's trains; static ones left
  out): name, start, first and last stop, the lead engine, who drives it.
  A train no engine of which drives is greyed; one not on the track yet
  says so when chosen ("Starts at 11:56: not on the track yet").
- **The bar:** Drive or Walk; walking, a station (the route's platforms'
  stations, from the loaded track database; with a train chosen, its
  stops' first); the status; **Start**, which reads **Join** for a train
  others drive with its cab shared, and is greyed for one driven with its
  cab not shared ("Driven by jan; its cab is not shared").
- **No run:** "No run on the server: its console starts one." The page
  turns to the run when it comes (the server's announcement, the input
  made here). The link's refusal (the input differs) is shown as it says.

### In the run
- **Drive / Join:** `SimulationController::drive(train)`; the loading
  screen until the train is driven and the camera rides it, as a local
  run's.
- **Walk:** the platform found as a local walk's (`walkPlatform` with the
  input and the loaded track database; the chosen train's stop there,
  else the busiest platform), the camera there, the character placed
  when the platform's objects are in (`walkPlace`, `exploreWalkFrom`).
  No run to its start: the server's run is where it is.
- **The game menu:** Resume, Wait (at the server's pace, task 06), Leave
  (in place of Main menu), Exit; under them the players' line.
- **Leave** (the user's answer 4): the driven train given back, the
  connection closed, the route left; the Multiplayer window on page 1.
- **Notices:** a line at the top of the view for 8 s (a new document,
  `explore-notice.rml`): the connection lost ("trying again in 2 s"),
  back, the server's notices. **A kick** (or a refusal after the login)
  ends the run as Leave does, with the reason on page 1.
- **Exit** closes the connection, then quits.
- **Page 2 in a run** (switch train or station): later, with its key (the
  user's), as for local timetables.

### A local run while connected
Explore's Start disconnects first (a client cannot load a local route),
then starts as before.

### What changes in the code
- `src/explore/ExploreServers.{h,cpp}` (new): the list, its file, the
  password's storage.
- `src/explore/ExploreMultiplayer.{h,cpp}` (new): the model `multiplayer`,
  the connection, the route entered and left, the run's trains and
  players, the choice.
- `ExploreMenu`: the Multiplayer page and window, the keys between them.
- `ExploreRun`: a server's run (Drive, Join, Walk without a run-up),
  Leave, the players' line, the notices' document.
- `ExploreChoice`: `Kind::Server` and the train's number.
- `ExploreWindow`: the wiring (a local Start disconnects; Leave and a kick
  back to page 1; Exit disconnects).
- `RemoteSimulationLink`: whether a run is announced and being prepared.
- `RouteEditorClient`: its socket closed and freed with it.
- Documents: `explore-menu.rml` (the window), `explore-game.rml` (Leave,
  the players), `explore-notice.rml` (new), `explore.rcss`; texts in
  `UiTexts.cpp` and both `.ts` files.

## Steps
1. The servers' list and its file; the Multiplayer window's page 1
   (fields, storage, character, Connect to a closed port fails with why).
2. The connection: the client made and freed, the route entered and left,
   page 2's run, trains and players.
3. The run: Drive, Join, Walk, Leave, the game menu, the notices, a kick.
4. Checks (suites, live with two clients and a server console).

## Checks
- `explore-window`: the Multiplayer window's keys and clicks, servers
  added, changed, removed and kept (a test's own file), the three
  storages (a secret read, none written), the character's list and
  setting, a Connect to a closed port with its reason; the Explore window
  as before.
- `server` suite: unchanged; the client made and deleted in one process
  (no socket left).
- Live (Xvfb, two clients, a server console with PRUDNIK PSK_2026):
  connect, page 2 lists the run and the players, Drive in one client
  (the other sees "Driven by"), Join refused while not shared, Walk at
  Raszowa (the other sees the character with its name), Leave, a second
  login of a registered user kicks the first (page 1 with the reason).
- Every suite and ctest before a merge.

## Chosen without a question (say if not)
- Passwords kept in `servers.json` are plain text (the server's own
  `users.json` keeps them so: an admin hands them out, task server 01's
  review).
- An address without `ws://` or `wss://` is `ws://`; without a port, the
  scheme's (80, 443).
- While connected the route is the menu's background, the camera at the
  route's start.
- A train not on the track yet cannot be driven from page 2 (a server's
  run cannot be run up to it); walk to its station and wait instead.
