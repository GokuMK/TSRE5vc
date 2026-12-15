# What Would Help TSRE's Levels Of Detail In The Y Coach GLBs

For consideration. Nothing here blocks TSRE: the first steps work from the
files as they are.

## What TSRE will do

A bake tool on TSRE's side will read your finished GLB and write a separate
runtime GLB. Your file stays the master. The tool will:

- merge parts into about 20 groups per coach: each bogie, and interior and
  shell in lengths of about 3 m;
- store a repeated assembly (a seat, a table) once, with its placements;
- simplify each group automatically into levels with a geometric error of
  2, 8 and 32 mm, and draw each group at the level its distance allows;
- draw one merged mesh for a coach far away.

So please **do not** merge parts, author levels, shorten names or strip
metadata for TSRE.

## What already works

- `TSRE_instance` names the assemblies and covers 98 % of the triangles.
- Node names are unique.
- The uniform coach grid (report 94) lets parts be merged without moving a
  vertex.
- Structured `TSRE_motion` (doors, for example) can be read as it is.

The figures below are from 174A-10 and 111A-20 as built before report 94.
Some may already have changed.

## Most useful

**1. A part that moves with another is its child.** The bake takes motion
from the hierarchy. These parts say they follow something but are its
siblings or sit higher up, so they would stay behind when it moves:

| Coach | Parts | Example | Follows |
|---|---:|---|---|
| 174A-10 | 32 | `passage.2.hinge.1550.tab.-1` | hinge axis |
| 174A-10 | 20 | `room.10.right.film` | host glass |
| 174A-10 | 20 | `table.room.10.face.cup.1` | host panel |
| 111A-20 | 144 | `seat.98.hem` | head pad |
| 111A-20 | 96 | `table.room.1085.leaf.-1.-1.lid.pin` | its own board |
| 111A-20 | 72 | `seat.98.pan` | cushion |
| 111A-20 | 16 | `table.room.1085.face.cup.3` | host panel |

If the host is not meant to move, saying "Fixed" is just as good.

**2. Bogie motion as data.** 902 nodes of 174A-10 and 838 of 111A-20
describe their motion in words ("follow journal without wheel rotation",
"telescope between seats"). An object as on the doors would do, with few
kinds: `fixed` to the bogie frame, `follow` a named node, `spin` about an
axis, `telescope` between two named nodes. Until then TSRE will turn the
wheels and swivel the bogies, and keep the rest of the suspension rigid.

**3. Inside or outside.** One tag per `TSRE_instance`, for example
`TSRE_space`: `exterior`, `interior`, or `both` for what is seen from both
sides (doors, windows, gangways). TSRE can then skip the bogies for a
seated viewer and the interior from afar. The body, lining and floor have
no `TSRE_instance`; a tag on those nodes completes it.

## Useful for quality

**4. Facets by chord error instead of a fixed count.** Simplifying with an
error of only 0.5 mm removes 46 % of 174A-10's triangles, and 1 mm removes
62 %. Much of that is round parts: a wheel has 18,432 triangles, an axle
spring 7,228, a secondary spring 10,684, a ventilation grille 4,215.
111A-20's two rack decks have 72,160 each. Choosing segments so that the
facet stays within about 0.25-0.5 mm of the true curve would lighten the
nearest level, the only one simplification cannot help.

**5. Thin layers marked.** Prints, films, labels and display backings lie
under a millimetre from their host. In a level with 2 mm of error the host
can come through them. A tag such as `TSRE_layer` with the host's node name
lets the tool drop the layer at the right level or hold its host still.
The sign behind the window of 174A-10's end door already has two layers
that swap under 0.03 mm of rounding.

**6. Copies that stay identical on the grid.** Report 94 needs more mesh
variants than the mixed packing, because copies round differently. Where
the design allows it, place repeated assemblies (seats, tables,
compartments) a whole number of grid steps apart, turned by quarter or
half turns only. Every copy then has the same codes, and one mesh serves
all of them.

**7. Under 256 materials per coach.** The material becomes one byte in the
vertex. 180 and 215 today, so this is only a ceiling to remember.

## Later, if you like the idea

**8. A far shell per coach.** One closed mesh of about 2,000-5,000
triangles with its own small textures (colour, roughness, normals), the
windows dark and opaque, no interior, on the coach's origin. TSRE's
automatic far level keeps about 28,000 triangles and all the materials, so
a shell made for the purpose would be lighter and look better beyond about
50 m. A separate GLB beside the coach is fine.

**9. Textures that do not tile.** Only `seat.dot` and `glazing.frit` repeat
across a surface. While that stays so, the others can share one atlas.

If only one of these is worth doing, take number 1: the others cost quality
or speed, that one shows as parts left hanging in the air.
