# Shape lights: lamps on S shapes

A **shape light** is a point or spot light that an MSTS shape (`.s`) carries
in its `.sd` file: a street lamp's light, a platform canopy's lamps, a
lantern. TSRE draws it as it draws a glTF model's lights
(`KHR_lights_punctual`): it lights the ground, walls, trains and the mist
around it, moves with the part of the shape it hangs on, and adapts to the
daylight as lamps do.

A light can also be a locomotive's headlight, switched by its ENG file's
lights (section 5), or a road car's head, tail or brake light or turn
indicator, switched by the car spawner (section 6). The examples are TSRE's own (section 9).

## 1. Where it shows

| Renderer | What you see |
| --- | --- |
| QRhi with local lights on (the default) | The light lights the scene: pools of light on the ground, lit walls, light in the mist. The lamp itself shows as the shape paints it (a full-bright or night texture on its lens). |
| QRhi with local lights off, and the OpenGL renderer | No light in the scene; a plain disc in the light's colour marks the lamp, as signal lamps and train lamps there. |

By day lamps are dimmed to a few per cent with time of day on (eyes and
cameras adapt to the daylight); with time of day off they shine at full
strength, so they can be placed and checked in the editor's daylight.

## 2. The `.sd` block

One `ESD_TSRELight` block a light, inside the `.sd`'s `shape ( … )` block,
beside its other `ESD_` entries:

```
SIMISA@@@@@@@@@@JINX0t1t______

shape ( lamppost.s
	ESD_Detail_Level ( 0 )
	ESD_Alternative_Texture ( 0 )
	ESD_TSRELight (
		Name ( "LAMP" )
		Type ( Spot )
		ShapeHierarchy ( "MAIN" )
		Position ( 1.25 5.84 0 )
		Rotation ( -90 0 0 )
		Color3F ( 1 0.82 0.6 )
		Intensity ( 60 )
		Range ( 30 )
		Cone ( 35 60 )
	)
)
```

| Value | Meaning | When left out |
| --- | --- | --- |
| `Type` | `Point` (light all round) or `Spot` (a cone). | `Point` |
| `Intensity` | Its strength in candela, as glTF's. | Required: a block without it is left out. |
| `Color3F` | Its colour as three numbers from 0 to 1, red, green, blue, in linear light: glTF's `color`. | White |
| `ColorRGBA` | Or its colour as eight hex digits `RRGGBBAA`, as colour pickers give it; the alpha scales the intensity. | |
| `Range` | Metres: the light ends there. | Where it fades out by its strength. |
| `ViewDistance` | Metres from the camera: farther, the light lights nothing (section 4). | As far as its object is drawn. |
| `Cone` | A spot's cone: the inner and outer angles from its axis, in degrees (full light inside the inner, none outside the outer). Up to 90. | `0 45` |
| `ShapeHierarchy` | The matrix it hangs on, by name; it moves with it (an animated part's light moves too). | The shape's root. |
| `Position` | Its place in metres, in that matrix's space. | `0 0 0` |
| `Rotation` | Its turn in degrees about x, then y, then z, as a display's square. | No turn. |
| `QDirection` | Or its turn as a quaternion `x y z w`, as a W file's object or a glTF node has it. | |
| `Radius` | The lamp's size in metres: it softens surfaces very close to the lamp, and is the disc's radius. With `Shadows ( Own )` nothing within it shadows the lamp (its fixture round it). | `0.05` |
| `Name` | Its name: shown in the Shape Viewer, the name an ENG light switches it by (section 5), and on a road car what it is (section 6). | None |
| `On` | `1`: it shines unless something switches it; `0`: off until something switches it on (an ENG light bound to it, a car spawner). | `1` |
| `Shadows` | What shadows it (section 4): `Scene`, everything around it; `Own`, its own object alone; `None`, nothing. | `Scene` for a spot, `None` for a point |
| `Ambient` | An ambient fill (section 4): a fraction of the light's intensity and a range in metres. | None |
| `AmbientColor3F` | The fill's colour, as `Color3F`. | The light's colour |

Give one of `Color3F` and `ColorRGBA`, and one of `Rotation` and
`QDirection`; with both, the later in the block is used, with a message.

## 3. Placing and aiming

- Give the `Position` in the shape's own coordinates, as its vertices and
  an ENG file's light positions have them. A light without a
  `ShapeHierarchy` hangs on the shape's root, its first matrix.
- Find the matrix names in the Shape Viewer's **Hierarchy** window. The
  shape's lights are listed there under the matrices they hang on, with
  their type and strength.
- A light shines along **-z** of its matrix, turned by `Rotation` or
  `QDirection`, as a glTF light along its node's -Z. Straight down is
  `Rotation ( -90 0 0 )`; level, along +z (a locomotive's front), is
  `Rotation ( 0 180 0 )`.
- A point light shines all round; its turn only aims its disc.
- From a glTF model: MSTS shapes are left-handed, drawn with x mirrored, so
  a light node's `translation` is the `Position` with **x negated**, and
  its `rotation` (x y z w) the `QDirection` with **y and z negated** (in a
  `Rotation`, the y and z angles negated); its light's `color`,
  `intensity` and `range` are the same values, its `spot` angles
  (radians) in degrees. Such a light lights the scene exactly as the glTF
  light does. Or write the glTF's values as they are and put
  `ESD_TSREAxes ( glTF )` in the `.sd`'s `shape ( … )` block: TSRE then
  negates them itself.
- The `.sd`'s positions are in an S file's axes on every model it sits
  beside (an `.e3d` too), so the lights stay in place when the model is
  replaced by another of the same placement.

## 4. Strength and reach

Lamps are rated in candela here, as in glTF. The example's street lamp
shines 60 cd down from a 6 m pole. Blender's glTF exporter writes a point
or spot light of P watts as P x 683 / (4 pi), about 54 cd a watt: a 5 W
lamp in Blender is 272 cd.

A light reaches as far as its strength carries it, up to TSRE's default
reach; `Range` can only shorten that. For a lamp that should light farther
(a floodlit yard), set the object's light reach in the route editor's
properties of the placed object.

### Shadows and fills

With **Lamp shadows** on (the QRhi renderer), a lamp's light stops at
what stands in its way. `Shadows` says what that is:

- `Scene` (a spot's default): everything around the lamp. A street lamp,
  a platform's lamps, a locomotive's headlight. A point light on a world
  object shadows all round (six maps, a cube), the trains and people
  passing it too. On a train car a point with `Scene` is taken as `Own`
  (the world around a moving car would need its six maps drawn again each
  frame).
- `Own`: the lamp's own object alone. On a train car its shadow map moves
  with the car: the car's walls, seats and desk shadow the lamp, and its
  light leaves only through the windows and doors. For cab and saloon
  lamps. A point light shadows all round (six maps, a cube), a spot
  within its cone. On a world object it is as `Scene`.
- `None` (a point's default): nothing; the light passes through walls.

A point's shadows cost more than a spot's: six maps to draw, and with a
train or people near it, up to six to draw again each frame (a platform of
12 point lamps with people on it: about 1 ms of the GPU and 1.5 ms of the
CPU more than the same lamps as spots, on a Steam Deck). Give `Shadows (
Scene )` to the point lamps whose shadows matter (under a canopy, in a
hall), and make a lamp that only shines down a spot.

A lamp shining down leaves the ceiling and the upper walls dark, where in
a real room the light bounced off the floor and walls lights them.
`Ambient ( fraction range )` adds that light: the fraction of the lamp's
intensity lights what lies within the range (m) whatever way it faces,
falling off gently over it, in `AmbientColor3F` (the lamp's colour when
left out). The fill follows its lamp (on, off, an ENG light switching
it), is never shadowed, and on a train car lights only while the camera
is inside the car (its cab view, a character walking in it), so it never
shines out of the car seen from outside. Lamps' fills add up as their
lights do: balance both when placing a room's lamps.

A cab's two round ceiling lamps (the ET22's 3D cab, an `.e3d` with
`ESD_TSREAxes ( glTF )`): points just inside their fixtures' diffusers,
where a diffuser faces away from its lamp and does not burn white, the
curved ceiling still below them; `Radius` as large as the fixture, so the
fixture does not shadow its own lamp:

```
	ESD_TSRELight (
		Name ( "CAB_CEILING_LEFT" )
		Type ( Point )
		Position ( -0.678 3.80 7.701 )
		Color3F ( 1 0.85 0.65 )
		Intensity ( 6 )
		Range ( 20 )
		Radius ( 0.2 )
		Shadows ( Own )
		Ambient ( 0.2 3 )
	)
	ESD_TSRELight (
		Name ( "CAB_CEILING_RIGHT" )
		Type ( Point )
		Position ( 0.679 3.80 7.701 )
		Color3F ( 1 0.85 0.65 )
		Intensity ( 6 )
		Range ( 20 )
		Radius ( 0.2 )
		Shadows ( Own )
		Ambient ( 0.2 3 )
	)
```

### The shape's own light

Many interiors carry their light in their materials, painted bright: MSTS
full and half bright light materials, MaSzyna's lit sections and cab
light. Lit again by lamps placed in them, they come out
twice as bright, and their full bright walls and seats stay bright in the
shade by day. `ESD_TSRESelfLit ( Off )` in the `.sd`'s `shape ( … )` block
turns that light off: the shape is lit by the scene alone, the sun through
its windows, the sky, its own lamps.

| Shape | With `Off` |
| --- | --- |
| MSTS (`.s`) | Full and half bright light materials are lit as ordinary ones. Night textures stay: they are emissive surfaces (lit windows, signs, lamp glass); the night bit of `ESD_Alternative_Texture` drops them. |
| MaSzyna (`.e3d`, its `.sd` beside it) | Its sections and cab light (switched by the ENG's lights) light nothing. Parts glowing of their own outside sections stay: lamps (`selfillum` 1 or more: bulbs, indicators) and dusk parts (below 1, MaSzyna's night textures). |
| glTF | Not read: its emissive surfaces are its lamps. |

`On`, or left out, keeps the light as painted. A coach whose saloon is
full bright (the PKP Bhp's walls, seats and ceiling), with a lamp of its
own:

```
shape ( coach.s
	ESD_Detail_Level ( 0 )
	ESD_TSRESelfLit ( Off )
	ESD_TSRELight ( Name ( "SALOON" ) Type ( Point ) Position ( 0 2.6 0 ) Intensity ( 20 ) Shadows ( Own ) Ambient ( 0.2 4 ) )
)
```

### Far away

A light lights the scene as far as its object is drawn: up to the object
view distance, since a shape's last level is drawn on past its own
distance (Open Rails' viewing extension). A lamp seen only close by, such
as a cab's, a coach's or a station building's interior lamp, makes no
difference from afar, yet costs drawing time wherever it is. Two values
limit it:

- `ViewDistance ( m )` in the light's block: farther from the camera, the
  light lights nothing.
- `ESD_TSREDistanceLevelExtension ( … )` in the `.sd`'s `shape ( … )`
  block: what of the whole object is drawn on past the shape's last level
  (its last `dlevel_selection`, scaled by the LOD bias):

  | Value | Past the last level |
  | --- | --- |
  | `None` | Nothing drawn: no lights, no smoke (its emitters), no car lamps or loads. |
  | `MeshOnly` | The last level drawn on, its lights lighting nothing: its `.sd` lights, its glTF emissive surfaces' light, a car's ENG lamps. Glows stay. |
  | `All` | The last level drawn on with its lights. |
  | `Default`, or left out | As `All` (TSRE's default). |

```
shape ( coach.s
	ESD_Detail_Level ( 0 )
	ESD_TSREDistanceLevelExtension ( MeshOnly )
	ESD_TSRELight ( Name ( "SALOON" ) Position ( 0 2.6 0 ) Intensity ( 20 ) ViewDistance ( 150 ) )
)
```

A glTF model takes the same values as extras: `TSRE_viewDistance` (a
number), `TSRE_shadows` (a string), `TSRE_ambient` (`[fraction, range]`) and
`TSRE_ambientColor` (`[r, g, b]`) on a `KHR_lights_punctual` light, and
`TSRE_distanceLevelExtension` (a string) on its scene. Its last level ends only with `MSFT_lod` and a last
`MSFT_screencoverage` above 0; without levels it is never past them.

## 5. Headlights: lights switched by the ENG file

An ENG or WAG file's `Light` can switch a light of the car's shape: its
`ShapeHierarchy` names the shape light (its `Name`; a glTF model's light by
its `extras.OPENRAILS_light_name`, as Open Rails binds it). The ENG light
then says when the light is on (its `Conditions`); the shape light says
what it is (its place, aim, colour, strength, range and cone). The ENG
light's `State` is still written (Open Rails needs one), but its
`Position`, `Azimuth`, `Angle` and `LightColour` are not used for it.

In the `.sd`, the lamps at both ends, off unless the ENG turns them on:

```
ESD_TSRELight (
	Name ( "HEAD_FRONT" )
	Type ( Spot )
	On ( 0 )
	Position ( 0.15 3.2 9.75 )
	Rotation ( -3 180 0 )
	Intensity ( 6000 )
	Range ( 250 )
	Cone ( 4 10 )
)
ESD_TSRELight (
	Name ( "HEAD_REAR" )
	Type ( Spot )
	On ( 0 )
	Position ( 0.01 4.26 -9.65 )
	Rotation ( -3 0 0 )
	Intensity ( 6000 )
	Range ( 250 )
	Cone ( 4 10 )
)
```

In the ENG's `Lights` block, one `Light` for each end, by its `Unit`
condition (2: the train's first car; 5: the first car, running reversed,
its rear end leading):

```
Light (
	Type ( 1 )
	ShapeHierarchy ( "HEAD_FRONT" )
	Conditions ( Headlight ( 3 ) Unit ( 2 ) )
	States ( 1 State ( Duration ( 0 ) LightColour ( ffffffff ) Position ( 0 3.5 18 ) Radius ( 400 ) Angle ( 15 ) ) )
)
Light (
	Type ( 1 )
	ShapeHierarchy ( "HEAD_REAR" )
	Conditions ( Headlight ( 3 ) Unit ( 5 ) )
	States ( 1 State ( Duration ( 0 ) LightColour ( ffffffff ) Position ( 0 3.5 -18 ) Radius ( 400 ) Angle ( 15 ) ) )
)
```

- Several ENG lights may switch one shape light (dim and bright cones):
  it is on while any of them is.
- Each bound light is switched for each car on its own, by that car's
  place in the train and its controls.
- A bound cone gets no copy facing backwards (the copy MSTS and Open Rails
  add to every cone): bind each end as above.
- An ENG that binds a cone draws no headlight beam of its own from its
  other cones (TSRE's beam from the first lit cone, for content without
  bindings): bind every headlight you want.
- Fades and flashing (`FadeIn`, `FadeOut`, `Cycle`) do not apply yet: a
  bound light is switched on and off at once.
- Where no ENG drives the shape (the shape alone in the Shape Viewer, a
  locomotive's shape as scenery), its lights follow their `On`.
- A `ShapeHierarchy` naming a matrix of the shape, not a light, keeps the
  ENG light on the shape's root for now (with a message); placing ENG
  lights on matrices comes later.

## 6. Road cars: lights switched by the car spawner

A car spawner's cars switch their shape's lights by their names (any
case):

| Name starts with | On a car spawner's car |
| --- | --- |
| `HEAD`, `TAIL` | On while it drives. |
| `BRAKE` | On while it brakes (slows by more than 1 m/s²) and while it stands in a queue or at a closed level crossing. |
| `TURN_L` or `TURN_LEFT`; `TURN_R` or `TURN_RIGHT` | Turn indicators, left and right. Off for now: cars do not turn yet. Once they do (road network traffic), they flash while the car turns, with no change to the shape. |
| anything else | As its `On` says. |

The same shape placed as a parked car (a static object) keeps every light
as its `On` says. So give the car's lamps `On ( 0 )`: dark when parked,
lit when it drives.

```
ESD_TSRELight (
	Name ( "HEAD_L" )
	Type ( Spot )
	On ( 0 )
	Position ( -0.40 0.45 -1.37 )
	Rotation ( -3 0 0 )
	ColorRGBA ( fff2dcff )
	Intensity ( 350 )
	Range ( 40 )
	Cone ( 12 30 )
)
ESD_TSRELight (
	Name ( "BRAKE_L" )
	Type ( Spot )
	On ( 0 )
	Position ( -0.45 0.60 1.43 )
	Rotation ( 0 180 0 )
	ColorRGBA ( ff1a0aff )
	Intensity ( 12 )
	Range ( 8 )
	Cone ( 50 85 )
)
```

- A turn indicator's side is a word of its own right after `TURN`:
  `TURN_L`, `TURN_L2`, `TURN_LEFT_FRONT` and `TURN_R_REAR` are fine;
  `TURN_REAR_L` and `TURN_LF` are neither side.
- A glTF car's light counts by its `extras.OPENRAILS_light_name` or by its
  glTF `name`, whichever starts with one of these. (An ENG binds a glTF
  light by `OPENRAILS_light_name` only, as Open Rails does; Open Rails
  switches no lights on road cars, so here either name works.)
- A spawned car's lights shine by day too, at the daylight's share as
  every lamp does (a static object's lamps are lit at night only, unless
  told otherwise).
- A light left `On ( 0 )` with any other name stays dark on a spawned car:
  TSRE tells you once a shape (section 7).

## 7. Messages

TSRE tells the shape's author once a shape, in the messages window, and
again after the shape is reloaded:

- a block left out: no `Intensity` above 0, a `Type` other than `Point` or
  `Spot`;
- both of a pair given (the later used), a `ColorRGBA` that is not eight
  hex digits (white used), a `Cone` out of range (the nearest used);
- a `ShapeHierarchy` the shape has not (the light hangs on its root);
- a `Shadows` that is none of `Scene`, `Own` and `None` (its default
  used), an `Ambient` without a range above 0 (no fill);
- an `ESD_TSREDistanceLevelExtension` (glTF:
  `TSRE_distanceLevelExtension`) that is none of `None`, `MeshOnly`, `All`
  and `Default` (ignored);
- an `ESD_TSRESelfLit` that is neither `On` nor `Off` (`On` used; told
  with the shape's lights);
- for an ENG: a light's `ShapeHierarchy` naming a matrix (not placed there
  yet) or nothing of the shape, and the cones left without a beam when it
  binds others;
- for a car spawner's car: its lights left dark, `On ( 0 )` without a road
  car's name (section 6).

## 8. Open Rails

Open Rails skips `ESD_TSRELight` blocks without a message: the shape works
there unchanged, without the lights. It skips `ESD_TSREDistanceLevelExtension`
alike, and draws a shape's last level on as TSRE's default does, and
`ESD_TSRESelfLit`: there the shape keeps its full bright parts. Saving a material in TSRE's Shape Viewer keeps them. An ENG binding a glTF model's light by its
`OPENRAILS_light_name` binds the same light in Open Rails (which lights
only the first lit cone's).

## 9. Example

[Shape light example](../examples/shape-lights/README.md): a street lamp's
light as an S shape's `.sd` light, beside the same lamp as a glTF model.

## 10. Known limits

- Shadows need **Lamp shadows** on (the QRhi renderer). A spot's cone up
  to 75 degrees from its axis is shadowed whole, up to 100 m from the
  lamp. Point lights cast shadows with `Own` or `Scene` on a train car (as
  `Own`, the nearest four) and on a world object (as `Scene`, the
  nearest 8 at Low, 24 at Medium and High Lamp shadows; the trains and
  people passing them in the nearest 4 or 8).
- Ambient fills light inside train cars only: on a world object (a
  waiting room) "inside" needs a volume, to come.
- Lights switched by ENG lights and car spawners only: switching by the
  cab view's controls (cab lamps), fades and flashing come later.
- No directional lights (the sun lights the scene).
