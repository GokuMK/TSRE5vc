# Task 10 - A closer look at a display (E)

Status: built (2026-11-30, the user's go: "Ok, proceed."), on
`feature/maszyna-screens`; merged into main 2b3ecc11 (2026-11-30).

## What TSRE has already

- **The display under the mouse in a cab:** `Eng::pickCabDisplay` (task
  07): squares (`Ui::ShapeDisplays::pick`) and replaced textures (the
  cab's picker, `CabPicker::Hit`: the part, the point, its texture
  coordinates). The game view already hovers and touches with it
  (`RouteEditorGLWidget::cabDisplayAt`, `cabDisplayHover`, `cabPress`).
- **E at the driver's place:** held 0.5 s it stands the character up
  (`cabStandHeld`, task characters 03); a short press does nothing there
  today.
- **E while walking:** uses what the view's middle aims at within 2.5 m
  (`Character::use`, its `Usable` kinds: boards, doors, seats, the
  driver's place); a label under the view's mark names it.
- **The cab's camera:** `CameraFree` riding the cab (`CameraMount`: the
  head's place and look, a box it may move in, turn limits;
  `keepInMount`). The near plane is 0.2 m. No roll.

## The user's answers (2026-11-30)

1. Out: E held moves the camera out gradually ("Yes, holding move camera
   gradually"); Esc if it is safe, as Esc has other uses (the game menu).
2. 60 %: fixed.
3. The walking character's displays too: "generic enough to be done at
   once".
4. The hint by the pointer: yes.
5. New: in a cab, an E tap uses the hovered item, as walking does: on
   clickable controls (buttons, switches), not on movable ones (levers).
   ("I thought that we already did it": not built; E at the driver's
   place only stands up, held.)
6. New: E held stands the player up: no collision with E held moving
   out, since the display looked at gets the keys.
7. Walking (2026-11-30, second round): within 10 m ("20 m is an
   overkill"); in the world only squares for now (the easy part);
   reading only.

## Design

**E in a cab** (the cab's view, the cursor free; with or without the
walking character at the driver's place), by what the mouse is over
(`cabDisplayAt`, `pickCab`, a control well in front of a display
winning, as for clicks):
- **A display:** a tap (let go before 0.5 s) takes the camera to it.
- **A clickable control** (not dragged: `Eng::cabDragged` false): E down
  presses it, E up lets it go, as the mouse's button (a momentary
  button, the horn, works while E is held; a display's frame key goes to
  its document as with a click). The stand-up timer does not run.
- **A lever, or nothing:** as today: held 0.5 s at the driver's place,
  the character stands up.

**The view on a display:** the camera in front of the display's middle,
on its normal, looking straight at it; far enough for the display to
fill 60 % of the view's width (fixed), or 85 % of its height for a tall
one (the timetable book, 900 x 1274), whichever is farther; never nearer
than 0.25 m (the near plane is 0.2 m). The camera moves, the field of
view stays. No roll (TSRE's cameras have none). Going there about
0.35 s, eased.

**The display's place:** in the frame of what carries it (the ridden
car, a car, a route object), so the view stays on it while the train
moves and sways.
- A square: its matrix (`Position`, `Rotation`, `Size`), exact.
- A replaced texture: from the triangle the pick met, its corners and
  their texture coordinates give the texture's plane, so the document's
  corners (texture 0 to 1) give its middle, width, height and normal (the
  side the camera was on). Right for flat screens mapped evenly; a
  curved screen gets its tangent plane at the point met.

**While looking at it:** the head's box and turn limits, the move and
look keys and mouse look are set aside (the view stays on the display).
- **The keys go to the display first** (the user's: the display looked
  at gets the keys): its document gets each key (RmlUi's key events,
  typed text to a focused text field); a key the document takes (its
  `onkeydown` stops it) goes no farther, any other goes on as now (the
  driving keys work). E and Esc are never the document's.
- **E held:** the camera moves out along its way back while E is held
  (about 1.5 s from the display to the head), stopping where E is let
  go; at the head it is the normal view again. Never stands the player
  up while on a display. (Task 13, the user's, 2026-12-02: no stop part
  way; let go under 30 % of the way, back to the display, else on out.)
- **E tapped** over a display (the same or another, the camera on one or
  part way out): in to that display.
- **Esc:** back to the head at once (eased); the game view takes it
  before the game UI, so the menu does not open; the next Esc opens it.
  Only while on a display (or part way out): otherwise Esc is as now.
- The mouse works the display as now (hover, touch, wheel); the cab's
  controls stay clickable.
- Leaving the cab, another view (F-keys), the display gone (the cab
  changed, coupling) or a menu opened ends it at once.

**The hint:** the pointer over a display shows a small "E" label beside
it (as the walking mark's labels); in the cab, the view's hand pointer
as now.

**Walking** (the same task, the user's answer 3): the character's aim
(the view's middle; the pointer captured) meeting a display becomes a
`Usable` of a new kind, `Look`, labelled with the display's name or
"Look closer", within 10 m (the user's; the other usables keep 2.5 m);
E takes the camera there as in the cab, the
character staying where it stands, and back as in the cab (E held, Esc).
- **Squares only for now** (the user's): on cars (the coaches' door
  panels) and on route objects (platform screens, clocks, the light
  board), met by `Ui::ShapeDisplays::pick` on each placed shape near the
  ray. Replaced textures in the world (the departures boards) later:
  they need their shapes' triangles with texture coordinates on the CPU,
  as the cab's picker reads the cab's.
- Reading only (the user's): no touch on them; the keys go to the
  document as in the cab. (Task 13, 2026-12-02: the mouse works the one
  looked at, the pointer let go while looking.)

**Built in this order:** the cab's E (controls, displays), the view and
its way in and out, the keys to the display, the hint; then walking.

## Built (2026-11-30)

As designed, with these additions:
- **Zoom for small displays:** the scene, the cab included, is drawn
  from 0.2 m, so the camera goes no nearer than 0.25 m
  (`DisplayFocus::NearShare` of the drawn view's near plane). A display
  that would need it nearer is brought to its 60 % by narrowing the field
  of view, eased with the move and undone on the way out
  (`DisplayFocus::Pose::zoom`, the view's `viewFov()`). The Elf's TFT
  and PESA (21 cm) are zoomed 0.83, the Koliber's 13 cm screen 0.52, the
  ET22's book 0.76.
- **Walking, the nearer wins:** a display nearer along the view than
  what the character aims at is looked at (standing at the driver's
  place, the seat's sphere lies behind the desk's screens;
  `Character::aimedDistance`). The aim works without the captured
  pointer (the capture harness walks without it); the label shows with
  the mark only.
- **Taps:** let go within 250 ms while looking at a display (E held
  longer goes out), within 500 ms otherwise (the stand-up's time).
- **Over at once:** another camera, the cab left or made again, walking
  over, the display gone. While a menu has the keys, E and Esc are the
  menu's.
- **A display lying flat** (found 2026-11-30 with the Koliber's variants:
  the ET22 201ek's radio on its desk): looked at from 89 degrees, heading
  towards its top (`DisplayFocus::MostSteep`), so it is upright in a view
  without roll. Straight down the camera's view had no up (a blank frame)
  and an arbitrary heading; `CameraFree::ownOf` keeps its pitch within the
  camera's own 1.57.

The parts:
- `DisplayFocus` (camera): faces (a square's from its matrix, a replaced
  texture's from the triangle met), where to look from, the view a
  view-projection draws, one view in two spaces, the way in, out and
  back.
- `CameraFree`: `holdForFocus` (no box, turn limits, moves or mouse look
  while held), `ownPose`, `setOwnPose`, `ownOf` (a place and a direction
  in the view's space as its own, riding what it rides).
- The picks: `CabPicker::Hit` keeps the triangle met, `Ui::ShapeDisplays::
  Touched` the square's matrix, `Eng::CabTouch` the face.
  `RouteDisplays::lookedAt`: the squares drawn in the last whole frame
  (placed objects, cars, a kept cab; gathered as pushed, in the queue's
  space) met by the view's middle.
- Keys: `Ui::keyIdentifier`, `Ui::keyModifiers` (`UiKeys`, from the game
  UI's), `DisplayDocument::keyboard`.
- The game view: `useKeyPress`, `useKeyRelease` (E on a display, on a
  clickable control, at the driver's place), `focusCabDisplay`,
  `focusOn`, `stepDisplayFocus`, `endDisplayFocus`, `focusedKey`; the
  hint in `cabHover`, the walking aim in `useHover`.
- The capture harness: `["keydown", key]`, `["keyup", key]`,
  `["key", key]` (a tap, no frame between).
- `TSRE_CAB_LOG`: the face, its distance, the zoom; the walking aim.

## Checked (2026-11-30)

- displays 72: the faces, where to look from (60 %, tall, the nearest
  and the zoom, the side), the view of a matrix, one view in two spaces,
  the way in, out and back with the zoom, the camera's own place and
  look riding something, a document taking X and passing W.
- Live (`~/display-focus/captures/`; roots: the Elf's and the ET22's,
  as their notes say):
  - `elf-focus.json`: the hint over a display; E on the PESA (a square):
    in; E held: part way out; Esc: back, no menu; the radio on; E on the
    Koliber (a replaced texture): in, readable; E on the radio switch (a
    clickable control): `cabRadio` off.
  - `et22-book-focus.json`: the book, tall: 85 % of the height.
  - `elf-walk-focus.json`: the driver stands up (E held), the view's
    middle on the TFT: the mark's label; E: in (walking).
- Not checked live: a station's square while walking (no route squares
  in the test roots), the driving keys while looking (the harness sends
  none past the mouse's).

## Limits

- Walking, the aim is not stopped by walls: a square behind one within
  10 m can be looked at.
- A text field in a display cannot take `e` (E is the look's). Task 13
  (2026-12-02): E tapped at the display is the document's; held, out.
- A display on a car moving against the camera's frame (looked at from
  a platform) is not followed: its place is taken once, as the look
  starts.
- In the world, squares only (the user's); replaced textures later.
- A texture holding several devices (the Koliber's variants: the radio's
  panel above a speed indicator) is framed whole, in the plane of the
  device looked at: that device takes its part of the view.
- The ET22 201ek's speed indicator is not picked: the cab's picker meets
  no triangle there (its radio, the same texture's panel, is), not looked
  into; the EP09's is.

## Checks (planned before the build)

- A suite: the camera's place and look for a square and for a replaced
  texture (a test shape), the 60 % (width and tall), the way back to the
  head's exact place and look.
- Live: the Elf's TFT and PESA (squares) and its Koliber
  (`pyscreen:`, a replaced texture), the ET22's book (tall), driving
  while looking (the view stays on the display), touch while there, E
  held out part way, Esc (no menu), a key a test document takes and one
  it passes on; E on a button (the horn held), on a switch, on a lever
  (nothing). Walking: a platform screen (a square) within 10 m and not
  beyond, a coach's door panel; a departures board (a replaced texture)
  not offered.
