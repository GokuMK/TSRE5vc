# Task 07 - Cab displays and touch

## Objective

Displays (task 02: RmlUi documents drawn into textures) in 3D cabs: on the
ridden cab's model, with the driven vehicle's data, and **touch**: a click
on a display goes to its document. One mechanism for Open Rails' 3D cabs
(S shapes, their `.sd`) and MaSzyna's cabs (`.e3d` models, their `.sd`, and
the `.mmd`'s `pyscreen:` lines, task maszyna 08).

The first content is MaSzyna's modern units (the Impuls, the Elf): their
screens reviewed in task maszyna 08, TSRE's own displays written for them
and shared as packs outside TSRE's repository. The start of a device (a PC
starting, then its app) is task 08's template.

Where it comes from: the roadmap's Later item "Cab displays" (task 02 left
out cab displays, CVF screens, ETCS and "a click on a display"), and the
user's decisions of 2026-11-27 in `../maszyna/08-screens.md` (both
bindings; touch is a core feature, built here, continuing this group).

## TSRE today

- **Displays on cars:** a car pushes the displays of its outside model only
  (`Eng.cpp:1891`, `RouteDisplays::pushCar`). The ridden 3D cab's model
  (`VehicleDefinition::cab3DOf`) has none.
- **`Input ( Eng )`** is read (`ShapeDisplays.cpp:84`) and reported as not
  supported: the document gets the clock only (`UiShapeDisplays.cpp:95`).
- **Texture overrides:** the S backends replace a texture per shape state
  (task 02 step 5); `E3dShape` does not (`ComplexShape::setTextureOverride`
  does nothing, `ComplexShape.h:378`).
- **The cab picker** (`CabPicker`, driving 08) keeps each interactive part's
  triangles with their texture coordinates and returns the hit's UV
  (`CabPicker::Hit::uv`). The `.cvf` cabs and MaSzyna's
  (`MaszynaCabControls::pickerJob`) both fill it, with the controls' parts
  only, no screens.
- **Mouse input into RmlUi** exists for the documents drawn over the view
  (`Ui::Screen`, `UiScreen.cpp`: the HUD, menus), none for documents drawn
  into textures.

## Design (proposed)

### 1. Displays on the ridden cab

- The cab model's displays come from its `.sd` blocks (S cab shapes and
  `.e3d` cab models alike) and, for MaSzyna, from the `.mmd`'s `pyscreen:`
  lines (task maszyna 08's binding). All become `ShapeDisplays::Display`
  entries; an `.sd` block wins over a `pyscreen:` on the same texture.
- Pushed while the player rides that cab, on the cab shape's state of
  that vehicle; textures freed out of view as other displays
  (`core.rendering.displayKeepUnseen`).
- The documents' roots as for other displays (`ShapeDisplays.cpp`,
  `roots`): `[[Vehicle]]` is the deepest folder above the shape holding
  `.eng`, `.wag` or `.mmd` files, so a MaSzyna vehicle's documents reach its
  own pictures; `[[Textures]]` reaches MaSzyna's `textures/` (the game
  root's `TEXTURES`). Both may be used (the user, 2026-11-28).
- `E3dShape::setTextureOverride`: by image name, per state, as the S
  backends; also the replaceable skin slots, for MaSzyna's destination
  signs on outside models (their binding is task maszyna 08's).

### 2. `Input ( Eng )`

- `eng.*`: the values the ridden vehicle's loco script publishes for its
  displays, a `display` table in the script's output beside the cab
  values. Each script chooses its names; MaSzyna's are chosen with the
  displays' specifications (task maszyna 08).
- With them the clock, `train.*` and `car.*`, as `Input ( Car )` has them.
- Redrawn at the display's `RefreshRate`, as other displays.

### 3. Touch

- **Displays in the picker:** the parts drawn with a display's texture (or
  a square's quad) join the cab picker with their UVs, marked as displays.
- **A click:** the hit's UV becomes the texture's pixel, the document's
  coordinates (the whole texture is the document's canvas, task 02), and
  RmlUi gets the mouse move, button down and up, and the wheel, in that
  document's context. A press held and moved drags within the document.
- **Who gets it** (proposed): the nearest part, as now; on a display, the
  document when it has something to click at that point (an element that
  takes events), else the control behind or under it. MaSzyna's flat
  controls lying on a screen (the Impuls TFT's `universal4`-`9`, `0`) then
  give way to a TSRE display that has its own buttons, with no rule
  special to MaSzyna.
- **Frame keys:** some displays have hardware keys around the screen (the
  Elf's driver's display): cab controls whose presses reach the document as
  keys, named in the cab's `.sd` (design 4).
- **Hover:** mouse moves reach the document while the cursor is over it
  (`:hover` styles); the cab's hover label (driving 08) is not shown over
  a display.
- **Commands:** a document's button sends a command to the ridden
  vehicle's script (a Lua call in the UI state, carried to the script as
  the cab's `cab.<i>` commands are); what the script does shows in
  `eng.*`.
- The driven or ridden cab only.

### 4. Named controls (the user, 2026-11-28)

A cab's controls get TSRE names in lines of their own in the cab model's
`.sd`, not in the display's block, so the same names serve other uses:
the windows and side doors that MaSzyna cabs have guessed so far (rule R5
of `../sound/04-maszyna-cab-windows.md`).

```
ESD_TSREControlAlias ( tft.confirm pixy_8 )
ESD_TSREControlAlias ( tft.train pixy_0 universal2 )
ESD_TSREDisplay (
    Name ( tft )
    Document ( "en76_tft.rml" )
    ...
)
```

- **`ESD_TSREControlAlias ( <name> <part> [<control>] )`** (the user's
  syntax): one line each in the `.sd`'s shape block, as `ESD_TSREAxes`;
  plain words only, no sub-block after a word (some parsers of these files
  take at most one word before a nested block); a word quoted where it
  needs it (a space, a colon).
- **The part** is the model's own: an `.e3d` submodel, an S file's matrix,
  a glTF node. TSRE takes the control that uses it: for MaSzyna the `.mmd`
  line whose submodel it is (any case), for an Open Rails 3D cab the `.cvf`
  control its name gives (`TYPE:order`). The name follows the part
  whichever vehicle uses the model and whatever number its universal has
  there. Several lines may give one name (several parts, or one part in
  two numberings); a part takes one name.
- **The control (optional)** as the cab's description names it (`.mmd`
  label, `.cvf` `TYPE:order`): a check. The line applies only where that
  control uses that part; elsewhere it is reported and not applied. Needed
  where a part serves several controls in one cab end (MaSzyna's radio
  arrows, one for channel and volume); a tool writing the lines may always
  write it.
- **Reported:** a part no control uses, a part serving several controls
  without the control given, a control given that does not use the part.
- **Why by part** (2026-11-28, `extra/maszyna-screens/control-aliases.cpp`
  over MaSzyna's game root, `~/ORTS/maszyna` and `MaSzyna26` alike: 1,117
  vehicles with a cab, 1,424 cab ends, 193 of 493 models used by several
  vehicles or ends):
  - By label (B): 30 models where a universal binds different parts. 28
    are the Impuls's cab door handle, `universal1` from the cab and from
    the corridor (cab 0) on one model (one door: one name fits by luck);
    one is a real conflict (the Impuls SKM's D cab: `universal4` is the
    corridor's door handle in cab 0 and the TFT's train-status key in cab
    2); the ST44 12xx's `universal0` is given twice (the logbook's cover
    and a switch).
  - By part (C): no universal involved. 36 parts on 22 models: parts
    serving several controls in one cab end (236 cab ends: radio arrows,
    one switch for two lights, pantograph-off and lamp switches; nobody
    names those), the ED72's corridor model with front and rear pantograph
    switches swapped between units, the EN57 AKM 2013 base files in
    `cfg/`.
  - By part and control (BC): 2 parts (the ST44 12xx's cover, `universal0`
    or `universal1` on one model) take a line per numbering.
- **A display's keys:** names `<display>.<key>`. The display's `Name`
  (optional, by default its document's file name without the extension)
  takes them: its document gets `confirm`, `next` ... as key events, press
  and release, and handles them as it handles touch. Only that display
  gets them, not the loco script; the control still moves and sounds as
  it does now. Named keys keep a document free of a vehicle's numbering,
  so it can be shared between vehicles and variants.
- **TSRE's own names** for other controls (later, with their tasks): the
  windows and side doors by the names their commands have (`windowLeft`,
  `windowRight`); the lines win over rule R5, which stays for cabs
  without them.
- **Direct access also** (the user): a document may read a cab control by
  its own label (`universal1`): its value, as MaSzyna's scripts read
  `universal<n>` from their state; the press also goes on to the loco
  script, as now. Fit for a display made for one vehicle, not for shared
  ones.

### Not in this task

CVF screens; ETCS (shared with MaSzyna's ETCS screens, its own task);
camera views (mirror and camera monitors: a view rendered into a texture,
a later task, the user 2026-11-28; MaSzyna's are still photographs, not
ported);
touch on the route's displays (station boards); RmlUi on its own thread
(the roadmap's Later item, which cabs with many screens make more
pressing).

## Steps (on the user's go)

1. `E3dShape::setTextureOverride`; the ridden cab's model pushes its
   `.sd` displays (S and `.e3d`); a test document on an OR_PSK 3D cab and
   on a MaSzyna cab model.
2. `Input ( Eng )`: the loco script's `display` table as `eng.*`; a first
   set from the ENG scripts (speed, the brake pipe ...).
3. Touch: displays in the picker, the UV to the document, RmlUi's mouse
   events, who gets a click; commands from documents to the loco script;
   the capture harness's mouse actions on a display.
4. Named controls (`ESD_TSREControlAlias`): a display's keys; direct
   access to a control's value.
5. The guide (`docs/guides/displays.md`, both editions) once the format
   has settled (with task maszyna 08's first displays).

## Decided for the build (the user, 2026-11-28, "Ok, proceed.")

1. **Who gets a click:** the document gets every click on its display
   (touch is the display's). Controls lying on the screen (the Impuls's
   MaSzyna touch-zone parts) are passed over by the picker; nothing falls
   through to them.
2. **A document's command:** the HUD's own `train.command(name [, value])`
   (`UiLocoControls`, task driving 02), queued to the driven train's cab
   and reaching its loco script as the cab's commands do; no new API.
3. **Keys on a display's frame:** named by the model's part in the cab's
   `.sd` (`ESD_TSREControlAlias`, design 4), with direct access to a
   control's own label as well.
