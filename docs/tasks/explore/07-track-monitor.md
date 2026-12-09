# Explore task 07 - Track monitor: F4 while driving, Open Rails' first

Status 2026-11-30: the user answered all eleven questions the same day
(below), and the design follows them. The user's go the same day:
"Otherwise, proceed with implementation. Feature branch from main, sync
your worktree." Built on `feature/explore` (`../TSRE5vc-explore`); merged
into main the same day (the user: "Ok, merge with main, I am going to
check it there."). Part
of the [explore set](00-task-roadmap.md).

## The user's request (2026-11-30)
"New feature for explore mode: "Track Monitor display".
If driving, activates using F4, another F4 toggles next mode if available,
then off.
First mode: Track Monitor ORTS. Faithful recreation of open rails track
monitor, but color palette match our existing rmlui dialog windows. But
honestly I am not sure if we going to switch all to transparent black
color background. But for now keep what we have.
All data that track monitor needs should be easily available.
Out track monitor is html/css only, no external images.
Review and design."

## The user's answers (2026-11-30)
- **Manual layout:** "I am not sure if manual don't apply when we allow
  manual shunting. But for now can be skipped." Skipped now. The track
  ahead keeps room for the items behind the train, which a manual layout
  needs.
- **Mileposts:** "worth to implement this in simulation as we are going
  to use milepost feature heavily. It's shared object with speedpost, so
  won't be difficult." So mileposts become part of the simulation's
  track network (below).
- **The shared panel style:** "what about train hud and driving dialog?"
  Answered in "The panel style" below; question 9.
- **1. Where the data is made:** "In the sim."
- **2. Remembering:** "Do we already have place to remember it?" Yes:
  `explore.json` (below). The design keeps the monitor's mode and place
  there; question 9 asks about the HUD's and loco controls' places.
- **3. Shift+F4:** "What does it mean?" Explained below; asked again as
  question 7.
- **4. Units:** "Units should be route based I think, otherwise mileposts
  wont match those on the ground. Train speed should be user setting
  based." The split is in "Units" below; question 8 confirms the `Limit`
  row. The OR web API check: "explain". Explained below; question 10.
- **5. Displays and loco scripts:** "yes, we need it for in cab track
  monitor (will be done with mode 2)". Now, in this task.
- **6. Station bars:** "do as recommended": on the platform itself.

Second round, the same day:
- **Static only:** "ok, good idea. Other modes could use it's meaning
  too." Shift+F4, and a flag every mode reads ("Keys and modes").
- **The OR check:** "we run orts simulations using ai driver not key
  presses. Ok then, good idea to make comparsions." (The user thought for
  a moment the web server was to be built into TSRE. It is not: it is
  OR's, read from outside.)
- **7.** Shift+F4, as above.
- **8. The `Limit` row:** "Limit unit should match speed": the user's
  units.
- **9. The panel style:** "Ok, do one style. But add some transparency
  to this black background. Positions saved - ok." One style in
  `base.rcss`, more see-through; the HUD's, loco controls' and monitor's
  places saved.
- **10.** "Do some quick comparsion": with OR's autopilot, at station
  stops ("Checking against OR").
- **11.** "Do recommended": the milepost reading at the front.
- **The comparison's route:** "go with simpler MSTS route, not heavy
  prudnik that lacks activities anyway."

## Open Rails' track monitor (read 2026-11-30)
Sources in `../openrails-linux-spike`:
- `Source/RunActivity/Viewer3D/Popups/TrackMonitorWindow.cs` (the window
  and its drawing);
- `Train.GetTrainInfo`, `GetTrainInfoAuto`, `UpdatePlayerTrainData` in
  `Source/Orts.Simulation/Simulation/Physics/Train.cs` (its data);
- `Program/Content/TrackMonitorImages.png` (48 x 218, 24 x 24 pictures)
  and `SignalAspects.png` (32 x 80, 16 x 16 lamps).

### Keys and place
- F4 shows and hides it. Shift+F4 switches its display mode: **All** and
  **Static only**. Static only shows what a driver knows by heart: every
  signal lamp gray, no speeds at signals, no switches. OR saves that mode
  as a setting (`TrackMonitorDisplayMode`).
- It opens at the top right (`WindowPosition_TrackMonitor` 100 %, 0 %).
- Its size: 10 text lines wide, 21 high (5 rows of text and 16 for the
  monitor), with 3 separators. That is about 165 x 380 px at 1080p.

### The rows above the monitor
| Row | Shows |
|---|---|
| `Speed:` | The train's speed, its absolute value, one decimal and the unit (`54.3 km/h`). |
| `Projected:` | The speed in 60 s: speed + 60 x acceleration, smoothed over 3 s; it never crosses 0. |
| `Limit:` | min(the allowed speed, the train's top speed), a whole number and the unit. |
| (separator) | |
| control mode, gradient | Left: `Auto Signal`, or `Node : <why>`, where why is `End Trck`, `End Path`, `Switch`, `Loop`, `TrainAhd`, `Max Dist`, `No Path`, `Signal` or `End Auth`. Other modes: `Manual`, `Explorer`, `OutOfControl : SPAD`, and so on. Right: the gradient as `\|  -0.5%↘` in light sky blue downhill, `↗` in yellow uphill, nothing within ±0.00015 %. |
| (separator) | |
| ` Milepost   Limit     Dist` | The monitor's column headings. |
| (separator) | |

### The monitor
OR draws on a grid 150 units wide and scales everything to the window's
width.

**Columns (x out of 150).** Milepost text at 0. The track at 42-66, with
two rails 2 wide at 48 and 58. Speed text at 70. The signal lamp at 95
(16 x 16). Distance text at 117.

**The rails' colour** comes from the speed against the limit:
- green below the limit - 1 m/s;
- pale green below the limit;
- orange below the limit + 5 m/s;
- red above that.

**Auto mode** is for a train on its path (`AUTO_SIGNAL`, `AUTO_NODE`):
- **The train** sits at the bottom: a white car with buffers at its top.
  A line runs across under it: dark gray, or red when no track is
  reserved behind it.
- **The scale** runs 5000 m up to the top. 16 units stay free at the top
  and at the bottom.
- **Beside the train** is a green arrow: up when the reverser is forward,
  down in reverse, none in neutral.
- **The eye** (green, yellow pupil) is at the top when the cab looks
  forward, at the bottom when it looks back.

**Distance markers.** Four of them, white, at x 117. The interval is
5000 m / 4 in the shown unit, rounded to 0.5 below 5 units, to 1 below 10
and to 2 above. In metric that gives 1, 2, 3 and 4 km. A distance under
100 m is shown in metres, else in km with one decimal (yards and miles in
imperial).

**Items ahead**, drawn at their distance:
| Item | Drawn |
|---|---|
| Signal (NORMAL) | Its lamp at x 95, one of ten: Clear_2 and Clear_1 green; Approach_3 and Approach_2 yellow over green; Approach_1 yellow; Restricted and StopAndProceed red over yellow; Stop red; Permission white over red; None gray. Its speed at x 70 unless it shows Stop or has none. Past 5000 m, the first signal is drawn at the top edge, with its distance. |
| Speed signal (SPEED heads) | Its speed, as a speed post. |
| Speed post | Its speed at x 70: white, yellow for a warning, red where a temporary restriction starts, light green where it ends. A post over 998 shows the route's limit (activities). |
| Milepost | Its value at x 0. |
| Station | The next stop only: two blue bars either side of the track, from the stop point down by its platform's length (at least 12 units). |
| Reversal | A U-turn arrow on the track, white; light green once enabled (within 50 m, past its last diverging point); an invalid one is an orange bar. |
| Waiting point | A hand: yellow while the train waits in it, else red. Only for a train taken over from AI, never for the original player's train. |
| Facing switch, route diverging | An orange arrow left or right of the track, by the junction's angle. Not in Static only. |
| End of authority (Node mode) | A red bar across the track for end of path, end of track, a reserved switch or a loop; a yellow car facing the train for a train ahead. |

**The lists.** OR takes every signal in the train's signal list. It takes
speed posts, mileposts and diverging switches within 7000 m. It adds the
next station stop of the active part of the path, its reversal point, and
the waiting point. It sorts them all by distance.

**Labels.**
- The label of a speed post, milepost, reversal or waiting point moves up
  to stay 10 units above the label before it.
- Only the first item nearer than the first marker shows its distance.
  A signal past the reach always shows its distance.
- Signals are drawn from the farthest to the nearest, so nearer lamps sit
  on top. Switches and reversals are drawn last, over the rest.

**Other layouts.** Manual and Explorer modes put the train in the middle,
with both directions (5000 m each way). Multiplayer draws by the reverser's
direction. Out of control draws the manual layout with the reason.

**Not ours to copy:** OR counts time over the speed limit for its
debrief from this window (`DbfEvalOverSpeed`). The web API
(`/API/TRACKMONITORDISPLAY`) gives the same rows as text with colour
codes.

## What TSRE has already (checked 2026-11-30, main c60f1a7e)
- **F4 is free in explore mode.** `Explore::Window` holds the view alone
  with no Qt menus. F4 is only the editor's Activity window
  (`RouteEditorWindow.cpp:688`). The view lets F keys through even while
  a cab takes the keys (`RouteEditorGLWidget::event`). The wait's T in
  `RouteEditorGLWidget::keyPressEvent` (with `setExploreWaitKey`) is the
  pattern to follow.
- **A driven train always runs its path.** Explore drives the activity's
  player path, or the path chosen with Starting at and Heading to. TSRE
  has no Manual or Explorer mode. It records a stop signal passed at
  danger and the end of authority passed (`PassedAtDanger`,
  `PassedAuthority`), but does not stop the train. So OR's **Auto layout
  is the one we need**.
- **The train's way.** `TrainPlan::projection` holds, for each route part,
  its `Projection`:
  - sections, junctions among them, with `pinIn`, `pinOut` and the
    junction's `mainPin`;
  - heads, `speedPosts` and `stopSignals`, each at a route distance.

  The plan also has, for each part, `limits` (speed posts and the
  activity's speed zones), `stops` (`front`, `platformStart`,
  `platformEnd`), `waits`, the route parts (reversals) and `reversalAt`.
  The core runs on its own copy (`Runtime::ways`, `limits`), which passing
  paths change for AI trains.
- **The train's state** (`TrainState`): `front`, `part`, `speed`,
  `acceleration` (over one step), `authority`, `blockedBy`, `waitSection`,
  `signalSpeed`, `nextStop`, `atStation`.
  - `SimulationCore::allowedSpeedOf(train)` takes the route's limit, the
    top speed, the signal's speed and the limits. That is OR's `Limit`.
  - `nextSignalAhead(train, &aspect, &distance)` gives the next signal.
  - `Runtime::permission` is the stop signal it may pass.
  - `DrivenKeepBehind` is the track a driven train keeps behind it; its
    rear is held at its part's start.
  - `ReversalReach` (100 m): a driven train standing that near its part's
    end reverses.
- **Aspects.** The frame's `aspects` has one per head.
  `SignalType::Aspect` (`STOP` to `CLEAR_2`) are the same MSTS states OR
  maps to its ten lamps. `SignalKind::Aspect::speed` is an aspect's
  speed.
- **Speed posts and mileposts.** `SpeedPost` in `TrackNetwork` has
  `Limit`, `Warning` and `Resume`, for passenger or freight trains. A
  milepost is the same TDB item (`speedpostitem`) of type
  `TRitem::MILEPOST`. `TrackSpeedPosts::read` skips it, so the network
  has no mileposts today.
- **The route's units.** `Trk::milepostUnitsKilometers` (the TRK's
  `MilepostUnitsKilometers` or `Miles`). The explore lists already read
  it (`route.metric`).
- **Speed zones.** `SimulationInput::zones` are merged into the limits.
- **The driven train's frame.** `DrivenFrame` holds the train, its cab and
  every vehicle's values, including the cab's `direction` (the reverser).
  `SimulationHost` makes it on each tick. On a server it goes only to the
  train's crew (`putDriven` in `SimulationWire`, `Version` 2).
- **Gradient.** `VehicleInputs::gradient` is the sine of the slope, +
  uphill toward the vehicle's front.
- **RmlUi 6.3.** Our renderer has no shaders (no `CompileShader`), so
  `linear-gradient`, `radial-gradient` and `box-shadow` do not draw. Clip
  masks are not implemented either. (Since then: clip masks are scripting
  task 12, the shader gradients scripting task 15; `box-shadow` still
  not.) What does work: `border-radius`,
  `transform`, `vertical-gradient` and `horizontal-gradient` (vertex
  colours), borders. The wait's analog clock and `seven_segment` are
  drawn in CSS already.
- **Two looks for panels today:**
  - **The explore dialogs** (`explore.rcss`: the Explore window, the game
    menu, the wait): `#0b0d10` at e6 to ee, square corners, a 1dp
    `#c4a48066` (sand) border, text `#c8c8c8`, headings white, accent
    `#c4a480`.
  - **The HUD** (`hud.rcss`) and **the loco controls**, the driving
    dialog (`loco.rcss`): blue-black `#10141c` at c8 and eb, 8dp round
    corners, no border, blue-gray labels `#a8b4c8`, blue buttons
    `#3a4a63`. Their bars keep colours that mean something (throttle
    green, brake red). The editor's driving uses the same two documents.
  - dp are 1080p pixels: the view's height over 1080, times the scale.
- **Units.** `Units::format` and `Units::unit` follow
  `core.interface.units`, as the HUD does.
- **Remembering.** `explore.json` in the profile's folder keeps the
  Explore window's last choices (`Explore::Panel`). A panel dragged by
  its handle keeps its place through `Ui::Screen`'s `Placer`: as a share
  of the room around it, so it stays put when the view is resized. That
  lasts only while its document lives. Nothing writes a panel's place to
  disk today, the HUD's included.
- **Displays.** A train's displays read `train.*` with `Input ( Train )`
  or `Input ( Car )` (the displays guide, section 6), drawn on the main
  thread from the frame.
- **Loco scripts.** `update(dt, inputs, state, out)` gets `inputs` each
  step (speed, gradient, pipes, voltages, …; `LocoScript.cpp`).

## Design

### Keys and modes
- **F4 while driving** (an explore run with a train driven) steps through
  Off, then ORTS, then later modes, then Off. With one mode, F4 shows it
  and hides it.
- **Shift+F4** switches All and Static only, as OR does (the user: "Other
  modes could use it's meaning too"). It is one flag of the monitor,
  `staticOnly` in its data model, that every mode reads, not a setting of
  the ORTS mode alone. The track ahead always carries the real aspects;
  a mode in Static only leaves out what the flag says. The two show the
  same track; they differ in what the driver is told:
  - **All:** each signal's lamp in the colours it shows now, the speed it
    allows beside it, and an arrow at each facing switch set to diverge.
  - **Static only:** only what a driver knows of the route by heart. Each
    signal is a gray lamp (where it stands, not what it shows), with no
    speed and no switch arrows. Speed posts, mileposts, the station, the
    reversal and the authority stay. The driver must read the signals
    from the cab, which makes driving harder and more real.
- **Walking:** F4 does nothing. The monitor hides when driving ends and
  comes back in its mode when the player drives again.
- **The game menu** (Esc) draws over it. It stays under the menu.
- **Explore mode only.** In the editor, F4 stays the Activity window.
- **Remembered** in `explore.json`, under `"monitor"`: the mode and
  Static only, read when a run starts and written when either changes.
  Its place is saved with the other panels' ("Panel places" below).
- **Manual layout later**, with manual shunting: OR's train in the middle
  and items both ways. The track ahead can already hold items behind the
  train (`behind`, empty for now).

### One source: the driven train's track ahead
The user wants every piece of data the monitor needs easy to get. So the
core works it out once, for each driven train, and publishes it with the
train's frame.

`Sim::TrackAhead` (new, `src/tsre/sim/TrackAhead.h`) is held in
`DrivenFrame::ahead` (`shared_ptr<const TrackAhead>`). `SimulationHost`
makes it when it publishes a frame, only for driven trains. On a server it
travels with the crew's values (the user: "In the sim").

**The train:**
| Field | Meaning |
|---|---|
| `speed` | m/s, signed: + along its path. |
| `projected` | OR's: speed + 60 x acceleration smoothed over 3 s, never crossing 0. The core smooths its one-step acceleration. |
| `allowed` | `allowedSpeedOf(train)`. |
| `gradient` | % along the way it runs, + uphill: the cab vehicle's. |
| `direction` | Forward, back or neutral: the cab's reverser through which way the cab faces. |
| `cabForward` | The cab looks along the path (the eye at the top). |
| `rearFree` | False when its rear is held at its part's start (OR's red line). |
| `control` | `Signal`, or `Node` with why: `EndOfPath`, `TrainAhead`, `MaxDistance`. |
| `milepost` | The front's milepost reading, between the two mileposts around it (answer 11); none outside them. |
| `metricRoute` | The route's milepost units (for the texts on the ground, "Units" below). |

**The items ahead.** Each has a kind, a distance (m from the front) and
what its kind needs. Kinds:
| Kind | Taken from |
|---|---|
| `Signal` | The part's `stopSignals` ahead. Aspect: the NORMAL heads' clearest, as `nextSignalAhead`, mapped to OR's ten (STOP to Stop, and so on); `Permission` when the train may pass it at danger (`permission`). Speed: the aspect's (`signalSpeedOf`), -1 for none. |
| `SpeedSignal` | Heads of kind Speed on the way: their aspect's speed. |
| `SpeedPost` | The way's `speedPosts` for the train's kind (passenger or freight). A warning is flagged; a `Resume` gives the route's limit. |
| `Zone` | The activity's speed zones: start (its speed) and end, OR's temporary restriction colours. |
| `Milepost` | `Projection::mileposts` ("Mileposts in the simulation" below): its value, as a number and as the TDB's text. |
| `Station` | The plan's next stop (`nextStop`) on this part, with the platform's two ends. |
| `Reversal` | The part's end (or `reversalAt`) when another part follows. Enabled within `ReversalReach`. |
| `Switch` | Junctions on the way entered by pin 0 (facing) and left by the pin that is not `mainPin` (diverging). Left or right: worked out once per junction when the network is made, from the two branches' headings a few metres past the points. |
| `Authority` | In Node mode: at `authority`. |

The control row's rule:
- **Signal** when a stop signal ahead lies at the end of the authority.
- Otherwise **Node**, with why:
  - **End Path**: the authority reaches the part's end.
  - **Train Ahead**: it is blocked by a train or a standing consist
    (`blockedBy`).
  - **Max Dist**: anything else.

**How far it looks.** Items up to 7000 m on the current part. The first
stop signal beyond, at any distance on the part. Never past the part (a
reversal), as OR keeps to the active part of the path.

**Not shown, kept for later:** waiting points. OR shows them only for a
train taken over from AI, and explore has no such takeover. Out of
control: TSRE reports a SPAD but does not take control, so the control row
never says so.

**Cost.** Binary searches in each part's ordered lists. At most about a
hundred items, only for driven trains, only when the host publishes.

**Who reads it:** the monitor's data model and its later modes; the
driven train's displays and its loco scripts (below; the in-cab track
monitor of mode 2 needs them). Task driving 09's SHP and an ETCS screen
need the same signals and limits ahead.

### Mileposts in the simulation
The user: "we are going to use milepost feature heavily". So mileposts
become part of the track network, as speed posts are, and are not made
for the monitor alone:
- **`TrackNetwork::mileposts()`**: every TDB `speedpostitem` of type
  `MILEPOST`, which `TrackSpeedPosts::read` skips today. Each has its
  item, node and distance, its value (the TDB's number, in the route's
  units) and the text the TDB gives it.
- **`Projection::mileposts`**: those on a route part's way at their route
  distances, both ways (a milepost reads the same from either side). OR's
  rule: one per value within 50 m, as routes often have a post on each
  side of the track.
- **A reading at any route distance**
  (`TrackNetwork::milepostReading(way, at)`): the value between the two
  mileposts around it, in proportion to the distance. None outside them.
  `TrackAhead::milepost` is the front's reading (answer 11). OR has no
  such reading; it is for later modes, displays, scripts and messages
  ("standing at km 23.4").
- **Who else:** whatever reads a train's way later (timetables by
  kilometre, radio messages, SHP's placement rules) reads the same list.

### Units
The user: route units for what is on the ground, so the mileposts match
the posts by the track; the user's units for the train's speed.
- **The route's units** (`Trk::milepostUnitsKilometers`, carried in
  `SimulationInput`) for everything in the monitor's column:
  - milepost values;
  - the speed numbers at speed posts and signals, which match the signs
    by the track;
  - the distances and the distance markers (m and km, or yards and
    miles).
- **The user's units** (`core.interface.units`, as the HUD) for the rows
  above the column: `Speed`, `Projected` and `Limit` (the user: "Limit
  unit should match speed").
- **Example:** an imperial route with the metric setting. The rows read
  `Speed: 80.5 km/h` and `Limit: 80 km/h`. In the column, a post reads
  `50` and the markers read 1, 2, 3 mi.
- OR uses the route's units for all of it.

### Displays and loco scripts (the user: now)
The user: "we need it for in cab track monitor (will be done with mode
2)".
- **Displays.** Documents with `Input ( Train )` or `Input ( Car )` on a
  driven train read `train.ahead`. It holds the rows (speed, projected
  and limit as numbers in m/s and as texts, control, gradient, milepost)
  and `train.ahead.items`. Each item has a kind, a distance (m) and its
  text in the route's units, a speed (m/s) and its text, an aspect, a
  side and a text. Other trains have none, as the core makes it only for
  driven trains: `train.ahead.items` is empty for them. The data comes
  from `DrivenFrame::ahead`, so a crew's displays on a server get it too.
  The displays guide, section 6 (English and Polish), gains its table.
- **Loco scripts.** A host function, `tsre.trackAhead()`, can be called
  from `update`. It returns the same fields as a table, in SI. It is
  made by `SimulationCore::trackAhead(train)` on the first call in a step
  and kept until the next step, so a script that never asks costs
  nothing. It returns nil for a vehicle not in a driven train.
- **One builder.** `SimulationCore::trackAhead(train)` makes the track
  ahead for the frame, the displays and the scripts alike.

### Two kinds of difference from OR, made on purpose
- **Station bars** span the platform itself, from `platformStart` to
  `platformEnd`. OR draws them from the stop point down by the platform's
  length, which puts them partly off the platform (the user: "do as
  recommended").
- **Reversal "enabled"** turns light green within TSRE's `ReversalReach`
  (100 m), where a driven train standing reverses. OR uses its own 50 m.

### The data model "monitor" and the ORTS layout
`Explore::Monitor` (new, `src/explore/ExploreMonitor.h/.cpp`) works like
`Explore::Wait`:
- It makes the data model `monitor` before its documents load.
- Each frame it fills the model from the driven train's
  `DrivenFrame::ahead`.
- It hides the monitor when there is none (walking, no train driven).

The model has three parts.

**For any mode:**
- `speed`, `projected`, `limit`: texts in the user's units;
- `milepost`: the front's reading, in the route's units;
- `control`, and `gradient` with `downhill` or `uphill`;
- `ahead`: the raw items, each with kind, distance (m), distance text,
  speed text (the route's units), aspect, side and text.

A new mode that only needs those is a document and nothing else.

**For the ORTS mode** (`orts`): OR's own placement rules, applied in C++
on OR's 150-unit grid, every place in dp:
- the rails' colour class;
- the four markers;
- each signal (aspect class, speed text, distance text, the top-edge
  one);
- each label (milepost or speed post, OR's spacing and its first-label
  rule);
- the station bars, reversal, switch arrows, authority bar or train
  ahead;
- the eye, the arrow and the rear line's class.

Doing this in C++, and not in data expressions or Lua, is deliberate:
OR's label rules depend on the item before.

**Documents.** A mode is one document reading `monitor`. ORTS is
`appdata/<version>/ui/explore-monitor-orts.rml`, styled in `explore.rcss`.
Later modes add their own documents, such as an ETCS planning area.

### The look
- **OR's layout exactly:** its rows and headings, its columns and their
  proportions.
- **OR's colours where colour means something:** the rails, the lamps,
  the speed post colours, the gradient, the icons, the white distances.
- **Our palette for the window:**
  - the wait dialog's panel (`#0b0d10ee`, 1dp `#c4a48066` border);
  - a title row "Track Monitor" in white, which is the drag handle (OR's
    is the window's title bar);
  - labels `#c8c8c8`, values white, separators `#c4a48033`.
- **One rule for the panel:** see "The panel style" below.
- **Size.** OR's grid at about 1.25 dp a unit: about 190 x 470 dp, 44 % of
  the view's height, close to OR's window at 1080p. Text 14 to 16 dp. It
  scales with `core.interface.hud.scale`. The exact numbers come from
  captures beside OR's window.
- **Place.** Top right at first, as OR's. It can be dragged by its title,
  as the HUD's panel can, and stays inside the view. Changed 2026-12-09
  (the user): both modes open at the view's top left, the loco controls
  holding the top right.

### The panel style (the user: "Ok, do one style")
Today TSRE has two panel looks ("What TSRE has already"): the explore
dialogs' and the HUD's and loco controls'. A shared rule only in
`explore.rcss` would leave the HUD and the driving dialog out. So:
- **One panel look in `base.rcss`**, which every document links:
  - `.panel`: background, border, corners, text colour;
  - `.panel-title`: the title row in white, which is also the drag
    handle;
  - `.panel-label`, `.panel-separator`, and buttons inside a panel.
- **In the explore dialogs' palette** (the sand border, `#c8c8c8` text),
  as the request asks the monitor to match them, **with more
  transparency** (the user: "add some transparency to this black
  background"): `#0b0d10` at about c8 (78 %) instead of ee (93 %), close
  to the HUD's today. The exact value comes from captures with bright sky
  behind the panels, where the text must stay readable.
- **Used by four panels:** the wait dialog, the monitor, the HUD
  (`hud.rcss`) and the loco controls (`loco.rcss`). Colours that mean
  something stay their own: throttle green, brake red, the monitor's
  lamps and rails.
- **The editor's driving changes too,** since it shows the same HUD and
  loco controls.
- **The Explore window and the game menu** keep their own larger layouts.
  They already use this palette, and take their colours from the same
  rule.
- **Transparent black later** is then one rule for all of them.

### Panel places (the user: "Positions saved - ok")
- **Every dragged panel's place is saved:** the HUD's, the loco
  controls', the monitor's, and any later document with a `handle`.
- **By `Ui::Screen`'s `Placer`**, which keeps the place already (shares
  of the room around the panel). On `dragend` it also writes the place to
  `ui-places.json` in the profile's folder, beside `explore.json`, keyed
  by the document's file name and the panel's id. When a document loads,
  the saved place is applied before it is first shown.
- **The editor and explore mode share it**, as they show the same HUD and
  loco controls.
- **The checks write their own file,** never the profile's (as
  `Panel::setRememberedFile` does for `explore.json`).

### Its pictures, in CSS only
No images: every OR picture is a few elements.
| OR picture | Ours |
|---|---|
| Signal lamps (16 x 16) | A circle (`border-radius`) in the aspect's colour. Two-colour aspects are two half circles: elements with only their top or bottom corners rounded. A small light spot stands in for OR's shine. None is gray. |
| Own train | A white rounded body with two buffer bars at its top. |
| Train ahead | The same in yellow, with its buffers at the bottom (facing). |
| Direction arrows (green), switch arrows (orange) | A bar and a triangle drawn with borders. A rotated square if RmlUi's border triangles do not draw cleanly. |
| Eye | A green ellipse with a yellow pupil. |
| Station | Two blue bars either side of the rails. |
| End of authority, invalid reversal | A red bar across the track; an orange bar. |
| Reversal | Half a ring (a border with its bottom side clear and rounded corners) and an arrowhead. |
| Hand (waiting point, later) | A palm, four fingers and a thumb as rounded bars. |
| Gradient arrows ↘ ↗ | Small rotated arrows in CSS, not the font's: Noto Sans may not have them. |

### Server runs
OR draws a both-ways layout in multiplayer. TSRE's driven trains run their
path on a server too, so the monitor draws the same Auto layout.
`TrackAhead` goes to the crew with the values, as a new part of
`putDriven`, with the wire's `Version` going up to 3. Viewers that are not
the crew never get it, and need none.

### Checking against OR (the user: "Do some quick comparsion")
OR has a small web server built in, on port 2150
(`Program/Content/Web`). Nothing of it is built into TSRE: the check
only reads it from outside. Its call `/API/TRACKMONITORDISPLAY` returns
the rows OR's track monitor would draw, as text with colour codes: each
row's milepost, track picture, speed, signal and distance.

**The quick comparison:**
- **OR's side:** an activity run as our comparison runs are, the
  player's train on OR's autopilot (Alt+A; the `orts-simulation-compare`
  scripts, the `../openrails-sim-compare` build). A sampler reads
  `/API/TIME` and `/API/TRACKMONITORDISPLAY` every few seconds.
- **TSRE's side:** the same activity, its player's train run by the core
  (not driven). `SimulationCore::trackAhead` works for any train; a
  developer switch, `TSRE_TRACK_AHEAD_LOG=<file>`, writes the player
  train's track ahead at each station stop.
- **Where they are compared:** at the station stops, where both trains
  stand at the same place (the stop point centred on the platform, as OR
  stops them). Times differ, as OR's autopilot runs on full physics.
- **What is compared:** the things that stay put:
  - the signals' places;
  - the speed posts' places and speeds;
  - the mileposts' places and values;
  - the facing diverging switches;
  - the station and the reversal.
  Distances should agree within a few metres. Aspects are not compared,
  as they depend on the traffic's timing.
- **The look:** a capture of OR's window (F4) beside ours.
- **Content:** an activity on one of MSTS's own routes (the user: not
  PRUDNIK, which is heavy and has no activities), one with mileposts and
  speed posts. The samples and captures go in a work folder outside the
  repository, `~/track-monitor`, named in "As built" (no images in task docs).

### What changes in the code
- `src/tsre/sim/TrackAhead.h/.cpp` (new): the struct, OR's aspect
  mapping, and `SimulationCore::trackAhead(train)`, which builds it from
  the runtime.
- `TrackSpeedPosts`, `TrackNetwork`: mileposts, `Projection::mileposts`,
  `milepostReading`, and each junction's diverging side.
- `SimulationInput`: the route's milepost units.
- `SimulationFrame.h` (`DrivenFrame::ahead`), `SimulationHost.cpp` (made
  when the frame is published), `SimulationWire.cpp` (sent to the crew,
  `Version` 3).
- `src/explore/ExploreMonitor.h/.cpp` (new): the data model, OR's layout,
  the modes, and `explore.json`.
- `ExploreRun`: makes the monitor, loads its documents, runs its frame,
  and hides it while walking.
- `RouteEditorGLWidget`: F4 and Shift+F4 while driving in explore mode
  (`setExploreMonitorKey`, as the wait's T).
- `appdata/0.7/ui/explore-monitor-orts.rml` (new), `explore.rcss` (the
  monitor). `base.rcss` (the shared panel), `hud.rcss` and `loco.rcss`
  taking it (answer 9).
- The displays' data model: `train.ahead` for a driven train's
  documents. The displays guide, section 6, English and Polish, `.md` and
  `.html`.
- `LocoScript.cpp`: `tsre.trackAhead()`.
- `Ui::Screen` (`UiScreen.cpp`): panel places saved in `ui-places.json`
  and applied when a document loads.
- `TSRE_TRACK_AHEAD_LOG` (the OR comparison), and a sampler script beside
  the `orts-simulation-compare` ones.
- `UiTexts.cpp`, `translations/tsre_en.ts`, `tsre_pl.ts`: the rows, the
  control modes and the reasons.
- A new suite, `track-monitor`, in `TestRunner.cpp`.

## Steps
1. **Mileposts in the network:** the list, the projections, the reading.
2. **The core's track ahead:** `TrackAhead`, switch sides, the frame, the
   wire. The suite's core part.
3. **The monitor:** `Explore::Monitor`, its data model and OR's layout;
   F4 and Shift+F4; `explore.json`. The suite's layout part.
4. **The document and its CSS pictures,** the shared panel, and the
   panel places. Captures beside OR's window.
5. **Displays and loco scripts:** `train.ahead`, `tsre.trackAhead()`, the
   displays guide.
6. **Texts and both translations.**
7. **Checks** (below), the quick comparison with OR, then a live run on
   Xvfb.

## Checks
- **Suite `track-monitor`, the core part** (`TestTrack` layouts):
  - a signal at 1200 m with its aspect and speed, and one at 6000 m
    beyond the reach;
  - speed posts (limit, warning, resume to the route's limit) and a zone's
    start and end;
  - mileposts, with one of two duplicates dropped, and the reading
    between two of them;
  - facing diverging switches left and right, trailing ones and the main
    route left out;
  - the next station's extent;
  - a reversal enabled within 100 m;
  - the control row: Signal, End Path, Train Ahead, Max Dist;
  - the reverser's direction, the eye, the rear line;
  - static only.
- **Suite `track-monitor`, the layout part:**
  - markers at 1, 2, 3 and 4 km on a metric route, in miles on an
    imperial one; the rows in the user's units either way;
  - the rails' colours at limit - 1, limit and limit + 5 m/s;
  - label spacing, and the first-label rule;
  - the signal at the top edge;
  - Static only's gray lamps, with no speeds and no switches.
- **Displays and scripts:** a driven train's display reads
  `train.ahead`, an AI train's has no items (`displays` suite); a loco
  script's `tsre.trackAhead()` gives the next signal's distance
  (`driving` suite).
- **Content:** driving runs on PRUDNIK and EUROPE1. Each signal's distance
  matches `nextSignalAhead`; `Limit` matches `allowedSpeedOf`; the
  mileposts found match the TDB's milepost items.
- **OR side by side:** the quick comparison above, at the station stops
  of an MSTS route's activity, and a capture of OR's window beside ours.
- **Panel places:** a dragged panel's place saved and applied again when
  its document loads (`rmlui` suite, its own places file).
- **Live on Xvfb** at 16:9 and 4:3, beside a capture of OR's window:
  - F4 on and off, Shift+F4;
  - the monitor hidden while walking and back when driving.
- **All built**, ctest, the explore suites, `rmlui`, `displays`, and
  `server-simulation` (the wire).

## Questions
All answered (2026-11-30, above). None open.

## As built (2026-11-30)
Built on `feature/explore` the same day, after the user's go.

### The simulation
- **Mileposts** (`TrackNetwork::mileposts()`, `Projection::mileposts`,
  `MilepostReading`): a `speedpostitem` of the milepost kind, its value the
  number before its angle (`TRitem::getSpeedpostNumber`), whole unless flag
  bit 9 (Open Rails' `SpeedInd`); both ways on a way, once each.
- **A junction's side** (`TrackSection::divergesRight`): Open Rails'
  `GetAngle`, the first curve of the switch shape's other paths in
  tsection.dat; a negative angle turns left, none found is right.
- **`SimulationCore::trackAhead(train)`** (`SimulationTrackAhead.cpp`,
  `TrackAhead.h`) for any train on its route; a driven train's projected
  speed (its acceleration smoothed over 3 s in `Driven`) and reverser
  (`drivenAhead`). Two rules settled by the comparison with Open Rails'
  data (below): **Auto Signal** also when a stop signal stands where the
  authority ends (a station's held exit signal; the core's `endsAtSignal`
  alone said Node there); **the next station and the reversal at any
  distance** on the part, as Open Rails lists them (the monitor draws them
  within 5000 m).
- **Published** in `DrivenFrame::ahead` when the host publishes a frame,
  shared with the frame before while equal; **sent to the crew** after the
  cab's stops in `putDriven` (none, as before, whole; wire `Version` 3).
- **Loco scripts**: a global `trackAhead()` beside `send()` and `line()`
  (not `tsre.trackAhead()`: the scripts' globals are plain functions, and
  `tsre` names modules), made on the first call in a step through
  `VehicleInputs::trackAhead` (a pointer to the step's provider; nil for a
  vehicle not in a driven train). Its fields in `LocoScript.h`.
- **Displays**: `train.ahead` for a driven train's documents
  (`DisplayDocument::Train::ahead`, `RouteDisplays::trainData`); the
  displays guide, section 6, English and Polish, Markdown and HTML.
- **Route units**: `SimulationInput::metricRoute` from the TRK's milepost
  units; `AheadDistanceText`, `AheadSpeedText` and `AheadControlText`
  shared by the monitor and the displays.

### The monitor
- `Explore::Monitor` (`src/explore/ExploreMonitor.*`): the data model
  `monitor`, `MonitorLayout::make` (Open Rails' `drawAutoInfo` and
  `drawItems` on its grid, 150 by 240 units, 1.5 dp a unit), the modes
  (`Monitor::modes()`, one now: `orts`), `explore.json`'s `"monitor"`
  (mode, static). `ExploreRun` loads `explore-monitor-<mode>.rml` hidden,
  calls `frame(driving())` each frame; F4 and Shift+F4 reach it through
  `RouteEditorGLWidget::setExploreMonitorKey`.
- `explore.json` is now written keeping the keys a writer does not own:
  the Explore window kept the whole file in memory and wrote it back
  whole, which would have undone the monitor's key.
- **The panel style**: `.panel`, `.panel-title`, `.panel-label`,
  `.panel-separator` and panel buttons in `base.rcss`, `#0b0d10c8`; the
  HUD, the loco controls, the wait dialog and the monitor use it; their
  own blue-black backgrounds, round corners and blue buttons are gone.
- **Panel places** (`Ui::Screen::setPlacesFile`; the app names the
  profile's `ui-places.json`, the checks none): saved on a handle's
  `dragend` by the document's file name and the panel's id, placed again
  when the document loads.
- **Found on the way**: RmlUi finds a handle's `move_target` by a plain
  id (only `#parent`, `#self` and `#document` are special). The loco
  controls named `"#panel"`, which RmlUi never finds: their panel could
  not be dragged. Now `panel`; the monitor's title uses `#parent`.

### Checks
- `track-monitor` 45 (new): the core's items on hand-made track, Open
  Rails' layout rules, the document and its modes, `explore.json`, the
  displays' `train.ahead`, the panel places.
- `rmlui` 43, `displays` 73, `explore-window` 70, `simulation-core` 106,
  `simulation-wire` 16, `simulation-host` 20, `simulation-ui` 82,
  `driving` 83, `settings` 306, `server-simulation` 59 (EUROPE1
  lclsrvce), `simulation-route` EUROPE1 9, `explore-start` EUROPE1 73 (on
  Xvfb; offscreen has no GL context for it).
- **Full run** (after c33400bd): all built, ctest 11/11, 131 of 161 app
  suites exit 0; the 30 others need content, arguments or a GPU, the same
  as task 06's run, plus two suites main brought in since
  (`display-render`, `texture-load-benchmark`: they need `--test-cases`).
  The explore content suites on Xvfb: `explore-lists`, `explore-start`,
  `explore-wait` EUROPE1 29, 73, 14; PRUDNIK 29, 40, 61.
- **Open Rails side by side** (EUROPE1 `lowwater`, all 15 of the player's
  stops; the user: an MSTS route, not PRUDNIK). Open Rails: the trace
  build `../openrails-wz-trace` (local branch, never pushed) with
  `TSRE_OR_TRACE_MONITOR=1`, its autopilot through
  `scripts/orts-simulation-compare.sh`; TSRE: `simulation-route` with
  `TSRE_TRACK_AHEAD_LOG`; `~/track-monitor/compare.py` (outputs in
  `~/track-monitor`). Where both list an item it is at the same place:
  50 mileposts within 3.4 m, signals within 0.1 m after the stop's own
  offset (where each train stands, 0 to 4 m), speed posts within 2.5 m,
  the platforms' lengths within 1 m, Auto Signal at every stop. What it
  changed in TSRE:
  - **signals and speed posts end at the first signal at STOP**, as Open
    Rails' signal list does (`Train.InitializeSignals`: its loop stops at
    a STOP aspect); before, TSRE listed every one within 7000 m;
  - **the station a train stands at** stays the station item until it
    moves off (Open Rails keeps it first in `StationStops`); its far end
    may be behind the front (TSRE's stop point is past the platform's end
    on these stations, Open Rails' 3 m past its own stop point).
  What stays different, explained: Open Rails' station distance is to
  its stop point, ours to the platform's far end (the design); a resume
  post shows the route's limit, which `simulation-route`'s input does not
  read (its Route object has no TRK: TSRE's default 44.4 m/s against
  Open Rails' 46.9; live runs read the TRK's 105 mph); an aspect read a
  moment apart (Little Salkeld: TSRE had cleared its signal); Open Rails'
  own lists stale at Cumwhinton (every item 214 m off: what its train ran
  since it last made them), empty at Lazonby and cut short at Little
  Salkeld (mileposts). The first run, on Local Service, stood at
  Carlisle's red exit signal under Open Rails' autopilot for 45 minutes
  of game time and was stopped.
- **Live** (Xvfb, EUROPE1 Local Service driven): F4, the ORTS mode beside
  the loco controls, mileposts in miles (EUROPE1's units), lamps, switch
  arrows, the station's bars, the eye, the train and its arrow; Shift+F4
  Static only; F4 off and on. Screens in `~/track-monitor/live`.

## After: the limit where a train starts (2026-12-07)
A user's report (the user, 2026-12-07): "when train starts after
speedpost, he drives with a route max speed". A side task before the
track viewer's next mode.

- **TSRE before:** a route part's limits started with none and changed
  only at the posts on the part (`SpeedLimits`), so a post behind where a
  train is put on the track never counted: it ran at the route's limit
  until the first post ahead. A restricted zone it started in was missed
  too (a zone needed both ends on the part).
- **Open Rails** (`Train.InitializeSignals`): a train put on the track
  scans back from its rear (`ScanRoute`, through junctions as set, no
  length limit) to the first speed post facing it; its limit applies (a
  resume post: none); the posts beside the train then count from rear to
  front, a higher limit only once the rear has passed it.
- **Now:** `TrackNetwork::walk` and `speedBehind` (the first facing post
  walking back from a place, through junctions as `nextSignalWhere` goes;
  a resume ends it with none; warning posts left out, as no limit;
  within 50 km); `PartSpeedBehind` gives each route part's limit at its
  start, `SpeedLimits` starts from it (`FinishPart`, AI passing paths,
  `reprojectPart`). A zone with one end on a part counts when its other
  end lies behind the part's start or past its end (20 km).
  `allowedSpeedOf` (the monitor's Limit row, level crossings) takes the
  lowest limit over the train's length, as the AI already did.
- **Cost:** once per route part when the input is made (and when a part
  is rebuilt), a short walk; nothing per step.
- **Checks:** `track-monitor` 49 (+4: a 60 km/h post behind a trailing
  junction gives 60 from the start, a resume behind gives the route's
  limit, a zone begun behind gives 25, a higher post beside the train
  applies once the rear has passed it); with the scan switched off the
  first and the last fail (108, 100). The simulation, timetable, driving
  and level-crossing suites pass; EUROPE1 `simulation-route` 9,
  `server-simulation` 68, `simulation-session` 11, `timetable-route`;
  PRUDNIK `server-simulation` 65, `simulation-session` 11,
  `timetable-route` 3; PRUDNIK `simulation-route` fails the same 3
  checks with the fix switched off (the network's and its activities').

## After: the place and the milepost labels (2026-12-09)
Merged into main 6b8957eb (the user's go, 2026-12-09) with the flag
below; the flag's removal merged into main c6a98996 (the user's go,
2026-12-09), not pushed.

The user, 2026-12-09: "I would like that the track monitors open by
default in top left corner not right, where drive already spawns by
default", then, after a CMK capture showed the ORTS mode's milepost
column overflowing ("makes sense, implement").

- **Place:** both modes (`#monitor`, `#book`) open at the view's top
  left (16 dp, 16 dp); the loco controls keep the top right. A place
  saved by dragging (`ui-places.json`) still wins.
- **TSRE before:** CMK's hectometre posts each carry their km (as the
  book's milepost marks found, task 09), about 50 posts in the 5 km
  shown. Open Rails' rule lifts each label 10 units above the one
  below it, so they climbed over the Speed, Projected and Limit rows
  and the column headings.
- **Built first, then removed (the user, 2026-12-09):** an
  `AheadItem::exact` flag from `Projection::milepostMarks`, so the
  monitor labelled only the post at each whole km, sent over the wire
  (`Version` 5), to loco scripts and to displays. The user: "Designating
  special variable for one broken content"; the route's maker decides
  the numbers, and real lines repeat numbers where they were made longer
  and skip them where they were made shorter. Merged into main 6b8957eb
  (pushed), removed in c6a98996; the wire is `Version` 4 again, the
  format before 6b8957eb (builds from 6b8957eb to 3b45d1c9 have 5).
- **Now:** every milepost is labelled with its number as the content
  has it (Open Rails' rule, the pair within 50 m left out); a milepost
  or speed post label lifted above the track's top is not drawn (Open
  Rails draws it over the texts above). On CMK the column fills from
  the bottom and stops at the track's top.
- **Content seen:** CMK has milepost items numbered 0 (17508-17510)
  about 21 m from its km 62 posts, probably a line's km 0: the monitor
  shows a "0" there, as Open Rails would. Left as it is.
- **Checks:** `track-monitor` 62 (+3: posts repeating their number
  each reach the monitor as the content numbers them, the pair's second
  left out; the monitor labels each; crowded labels stop at the track's
  top). Live: CMK, `~/track-monitor/place/`.
