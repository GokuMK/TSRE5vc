# Explore task 07 - Track monitor: F4 while driving, Open Rails' first

Status 2026-11-30: design only, nothing built. It waits for the user's
answers to the questions at the end, then an explicit go. Part of the
[explore set](00-task-roadmap.md).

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
- **Speed posts.** `SpeedPost` in `TrackNetwork` has `Limit`, `Warning`
  and `Resume`, for passenger or freight trains. Mileposts are left out of
  the network, but the TDB has them (`TRitem` `MILEPOST`, `SpeedPost`
  items).
- **Speed zones.** `SimulationInput::zones` are merged into the limits.
- **The driven train's frame.** `DrivenFrame` holds the train, its cab and
  every vehicle's values, including the cab's `direction` (the reverser).
  `SimulationHost` makes it on each tick. On a server it goes only to the
  train's crew (`putDriven` in `SimulationWire`, `Version` 2).
- **Gradient.** `VehicleInputs::gradient` is the sine of the slope, +
  uphill toward the vehicle's front.
- **RmlUi 6.3.** Our renderer has no shaders (no `CompileShader`), so
  `linear-gradient`, `radial-gradient` and `box-shadow` do not draw. Clip
  masks are not implemented either. What does work: `border-radius`,
  `transform`, `vertical-gradient` and `horizontal-gradient` (vertex
  colours), borders. The wait's analog clock and `seven_segment` are
  drawn in CSS already.
- **Our dialogs' palette** (`explore.rcss`, the wait dialog):
  - panel `#0b0d10ee` with a 1dp `#c4a48066` border;
  - text `#c8c8c8`, headings white, accent `#c4a480`.
  - dp are 1080p pixels: the view's height over 1080, times the scale.
- **Units.** `Units::format` and `Units::unit` follow
  `core.interface.units`, as the HUD does.
- **Remembered choices.** `explore.json` in the profile already keeps the
  explore choices.

## Design

### Keys and modes
- **F4 while driving** (an explore run with a train driven) steps through
  Off, then ORTS, then later modes, then Off. With one mode, F4 shows it
  and hides it.
- **Shift+F4** in the ORTS mode switches All and Static only, as OR does.
- **Walking:** F4 does nothing. The monitor hides when driving ends and
  comes back in its mode when the player drives again.
- **The game menu** (Esc) draws over it. It stays under the menu.
- **Explore mode only.** In the editor, F4 stays the Activity window.
- **Remembered** in `explore.json`: the mode, Static only, and where the
  panel was dragged (question 2).

### One source: the driven train's track ahead
The user wants every piece of data the monitor needs easy to get. So the
core works it out once, for each driven train, and publishes it with the
train's frame.

`Sim::TrackAhead` (new, `src/tsre/sim/TrackAhead.h`) is held in
`DrivenFrame::ahead` (`shared_ptr<const TrackAhead>`). `SimulationHost`
makes it when it publishes a frame, only for driven trains. On a server it
travels with the crew's values (question 1).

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

**The items ahead.** Each has a kind, a distance (m from the front) and
what its kind needs. Kinds:
| Kind | Taken from |
|---|---|
| `Signal` | The part's `stopSignals` ahead. Aspect: the NORMAL heads' clearest, as `nextSignalAhead`, mapped to OR's ten (STOP to Stop, and so on); `Permission` when the train may pass it at danger (`permission`). Speed: the aspect's (`signalSpeedOf`), -1 for none. |
| `SpeedSignal` | Heads of kind Speed on the way: their aspect's speed. |
| `SpeedPost` | The way's `speedPosts` for the train's kind (passenger or freight). A warning is flagged; a `Resume` gives the route's limit. |
| `Zone` | The activity's speed zones: start (its speed) and end, OR's temporary restriction colours. |
| `Milepost` | Its value as text. New: mileposts in `TrackNetwork` and `Projection::mileposts`, from the TDB's milepost items (both ways), OR's rule of one per value within 50 m. |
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

**Who else can read it:**
- the monitor's data model (below);
- later modes;
- later, display documents and loco scripts (question 5). Task driving
  09's SHP and an ETCS screen need the same signals and limits ahead.

### Two kinds of difference from OR, made on purpose
- **Station bars** span the platform itself, from `platformStart` to
  `platformEnd`. OR draws them from the stop point down by the platform's
  length, which puts them partly off the platform (question 6).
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
- `control`, and `gradient` with `downhill` or `uphill`;
- `ahead`: the raw items, each with kind, distance (m), distance text,
  speed text, aspect, side and text.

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
- **One rule for the panel.** The wait dialog and the monitor share a
  `.panel` rule in `explore.rcss`. If all our dialogs later become
  transparent black, that is one change.
- **Size.** OR's grid at about 1.25 dp a unit: about 190 x 470 dp, 44 % of
  the view's height, close to OR's window at 1080p. Text 14 to 16 dp. It
  scales with `core.interface.hud.scale`. The exact numbers come from
  captures beside OR's window.
- **Place.** Top right at first, as OR's. It can be dragged by its title,
  as the HUD's panel can, and stays inside the view.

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

### What changes in the code
- `src/tsre/sim/TrackAhead.h/.cpp` (new): the struct, OR's aspect
  mapping, and `SimulationCore::trackAhead(train)`, which builds it from
  the runtime.
- `TrackNetwork`: mileposts, `Projection::mileposts`, and each junction's
  diverging side.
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
  monitor, and the shared `.panel` rule).
- `UiTexts.cpp`, `translations/tsre_en.ts`, `tsre_pl.ts`: the rows, the
  control modes and the reasons.
- A new suite, `track-monitor`, in `TestRunner.cpp`.

## Steps
1. **The core's track ahead:** `TrackAhead`, mileposts and switch sides
   in the network, the frame, the wire. The suite's core part.
2. **The monitor:** `Explore::Monitor`, its data model and OR's layout;
   F4 and Shift+F4; `explore.json`. The suite's layout part.
3. **The document and its CSS pictures.** Captures beside OR's window.
4. **Texts and both translations.**
5. **Checks** (below), then a live run on Xvfb.

## Checks
- **Suite `track-monitor`, the core part** (`TestTrack` layouts):
  - a signal at 1200 m with its aspect and speed, and one at 6000 m
    beyond the reach;
  - speed posts (limit, warning, resume to the route's limit) and a zone's
    start and end;
  - mileposts, with one of two duplicates dropped;
  - facing diverging switches left and right, trailing ones and the main
    route left out;
  - the next station's extent;
  - a reversal enabled within 100 m;
  - the control row: Signal, End Path, Train Ahead, Max Dist;
  - the reverser's direction, the eye, the rear line;
  - static only.
- **Suite `track-monitor`, the layout part:**
  - markers at 1, 2, 3 and 4 km, and in miles in imperial;
  - the rails' colours at limit - 1, limit and limit + 5 m/s;
  - label spacing, and the first-label rule;
  - the signal at the top edge;
  - Static only's gray lamps, with no speeds and no switches.
- **Content:** driving runs on PRUDNIK and EUROPE1. Each signal's distance
  matches `nextSignalAhead`; `Limit` matches `allowedSpeedOf`.
- **OR side by side (question 4):** OR's `/API/TRACKMONITORDISPLAY` on
  the same activity at the same times (OR's Linux runs, `open-rails-runs`).
  The same items, distances within a few metres.
- **Live on Xvfb** at 16:9 and 4:3, beside a capture of OR's window:
  - F4 on and off, Shift+F4;
  - the monitor hidden while walking and back when driving.
- **All built**, ctest, the explore suites, `rmlui`, `displays`, and
  `server-simulation` (the wire).

## Questions
1. **Where the data is made.**
   - (a) In the core, for each driven train, sent with its frame and to
     the crew on a server (recommended): the runtime's own way, authority
     and limits; one source for the monitor, later modes, displays and
     scripts.
   - (b) In the view, from the frame and the plan: no core or wire change,
     but it repeats the core's rules and cannot see the runtime's changes.
2. **Remember the mode, Static only and the panel's place** in
   `explore.json` (recommended)? Or start each run with the monitor off?
3. **Shift+F4 for All and Static only**, as OR has it (recommended)? Or
   F4 alone, with Static only as a later F4 mode of its own?
4. **Speeds and distances in the user's units**, as the HUD
   (recommended)? OR uses the route's milepost units. And is the side by
   side check against OR's web API (about half a day) worth it now?
5. **Display documents and loco scripts** reading the track ahead: later,
   with the structure ready for it (recommended)? Or now, as `train.ahead`
   in displays and a Lua table for loco scripts?
6. **Station bars on the platform itself** (recommended), or OR's bars
   from the stop point down by the platform's length?
