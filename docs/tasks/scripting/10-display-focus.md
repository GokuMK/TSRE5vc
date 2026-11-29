# Task 10 - A closer look at a display (E)

Status: design (2026-11-30), waiting for the user's answers and go. Not
built.

The user (2026-11-30): "When mouse hovers over display, and player choose
Use key (E), camera moves in to look directly at display, let's say
display takes 60% of view width. Holding E, moves camera out. May be a
generic display function - it will help player reading displays, using
touch screen etc."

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

## Proposal

**Where (step 1): the cab**, the cursor free, the display under the
mouse: E pressed and let go before 0.5 s (a tap) takes the camera to the
display. Displays elsewhere: step 2 (below).

**The view:** the camera in front of the display's middle, on its
normal, looking straight at it; far enough for the display to fill 60 %
of the view's width, or 85 % of its height for a tall one (the timetable
book, 900 x 1274), whichever is farther; never nearer than the near
plane allows (0.25 m). The field of view stays: the camera moves, it
does not zoom. No roll (TSRE's cameras have none): a display turned in
its own plane shows turned.

**The display's place:** in the ridden car's frame, so the view stays
on it while the train moves and sways.
- A square: its matrix (`Position`, `Rotation`, `Size`), exact.
- A replaced texture: from the triangle the pick met, its corners and
  their texture coordinates give the texture's plane, so the document's
  corners (texture 0 to 1) give its middle, width, height and normal (the
  side the camera was on). Right for flat screens mapped evenly (all
  seen so far); a curved screen gets its tangent plane at the point met.

**Going there and back:** about 0.35 s, eased; back to the head's place
and look as they were. While there, the head's box and turn limits are
set aside, and so are the move and look keys and mouse look (the view
stays on the display).

**While there:** the mouse works the display as now (hover, touch,
wheel), and the cab's controls stay clickable; the driving keys work.

**Out:** E again, a tap or held (held never stands the character up
while looking at a display); Esc too. Leaving the cab, another view
(F-keys) or the display gone (the cab changed) ends it at once.

**A hint:** over a display, the pointer shows the hand it shows now; a
small "E" label by the pointer, as the walking mark's labels, so players
find it.

## Step 2 (later, on the user's word): displays while walking

The walking character's aim (the view's middle, within reach) meeting a
display (a car's: the coaches' door panels; a route's: station boards,
platform screens) becomes a `Usable` of a new kind, "Look closer"; E
takes the camera there as in the cab, the character staying where it
stands. Needs a picker for displays on route and car shapes (squares
have one; replaced textures on route shapes need their triangles, as
the cab's picker reads them).

## Questions

1. **Out:** E again (tap or hold) and Esc, as above? You wrote "holding
   E moves camera out": is a held E meant as the only way out, or as a
   slow move out while held (letting go stops there)?
2. **60 %:** fixed, or a setting (`core.interface`, a slider)? And tall
   displays by height (85 %), as above?
3. **Step 2** (walking: route and car displays) in this task, or later?
4. **The hint** by the pointer: wanted?

## Checks (when built)

- A suite: the camera's place and look for a square and for a replaced
  texture (a test shape), the 60 % (width and tall), the way back to the
  head's exact place and look.
- Live: the Elf's TFT and PESA (squares) and its Koliber
  (`pyscreen:`, a replaced texture), the ET22's book (tall), driving
  while looking (the view stays on the display), touch while there.
