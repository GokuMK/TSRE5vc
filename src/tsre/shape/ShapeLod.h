/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef SHAPELOD_H
#define SHAPELOD_H

class ComplexShape;
class QString;

// The distance levels (levels of detail) of shapes: which one an object
// draws.
//
// MSTS shapes as Open Rails picks them: the most detailed level whose
// distance (dlevel_selection), with the shape's radius, reaches the camera's
// horizontal distance; past them all the last one.
//
// glTF shapes (MSFT_lod) by screen coverage: the object's relative height on
// the screen, its largest extent over the view's height at its distance
// (Unity's measure, which Open Rails follows); the most detailed level whose
// coverage (MSFT_screencoverage) it still reaches, past them all the last
// one.
//
// TSRE_SHAPE_LOD (read once) chooses: unset or 1 picks the levels, the last
// one drawn as far as objects are (Open Rails' default, its viewing
// extension); 0 always draws the most detailed level (TSRE before); 2 also
// hides an object past its last level's distance or coverage (MSTS, Open
// Rails without the extension: small objects vanish from a high editor
// camera). A shape may choose for itself past its last level (Extension).
namespace ShapeLod {

enum class Mode { Off, Levels, Cull };
Mode mode();

// The level of detail bias (core.rendering.lodBias, -100 to 100), as Open
// Rails' LOD bias: distances scaled and coverages divided by 1 + bias / 100,
// so above 0 the detailed levels reach farther, below 0 less far (weaker
// hardware); 100 always draws the most detailed level, -100 the least
// detailed (tree impostors). Read once and when the profile changes.
int lodBias();
// TSRE_SHAPE_LEVEL (read once, -1 unset): every shape with levels draws this
// one (its last when it has fewer), to compare the levels in captures.
int forcedLevel();

// Where an object is from the camera: the horizontal distance to its origin
// and the height of its origin above the camera (metres); for impostors, the
// direction from it to the camera and its transform (shape to world).
struct Place {
    float distance = 0.0f;
    float height = 0.0f;
    float toCamera[3] = {0.0f, 0.0f, 0.0f};
    const float *transform = nullptr;
};

// An object's screen coverage at this place: its largest extent over the
// height the view spans at its distance (vertical field of view, degrees).
float coverage(const ComplexShape &shape, const Place &place, float fieldOfView);

// How far an object's last level is drawn on, past its distance or
// coverage (task shapes 16): the .sd's ESD_TSREDistanceLevelExtension, a
// glTF scene's extras.TSRE_distanceLevelExtension. Default: as the mode
// has it (Levels: on to the object distance with its lights; Cull: not at
// all); None: not at all, nor its smoke; MeshOnly: on, its lights lighting
// nothing (the shape's, emissive surfaces', a car's lamps; glows and discs
// stay); All: on with its lights in either mode. Unknown: none of these
// names, as Default, told to the author.
enum class Extension : unsigned char { Default, None, MeshOnly, All, Unknown };
// A value's name (any case; empty: Default).
Extension extensionFrom(const QString &name);

// What an object draws at its place: its shape (false: nothing, nor its
// smoke), and whether its lights light the scene.
struct Drawing {
    bool shape = true;
    bool lights = true;
    explicit operator bool() const { return shape; }
};
// What an object draws at this place, no level set (its smoke's check).
Drawing drawing(const ComplexShape &shape, const Place &place);

// The level an MSTS shape's object draws at this horizontal distance, as
// level() picks it (the forced level, the bias's ends, its levels' distances
// scaled by 1 + bias / 100 with its radius), the last past them all, 0 in the
// Off mode; for copies made on workers (world cells, renderer task 55): any
// thread, the bias given (lodBias() on the main thread).
int levelAtDistance(const float *distances, int count, float radius, float distance, int bias);

// The level to draw at this place, -1 for none (past the last level in Cull
// mode, or a shape whose extension is None).
int level(const ComplexShape &shape, const Place &place);
// How many times farther away the shadow's level is chosen (task renderer 37).
constexpr float ShadowDistanceScale = 3.0f;
// The level cast into the shadow maps for the view's level at this place, -1
// for the view's own: the level the view would choose ShadowDistanceScale
// times farther away, down to the shape's shadowFloorLevel(). An impostor in
// the view casts itself.
int shadowLevel(const ComplexShape &shape, const Place &place, int viewLevel);

// The level for this object, set on its shape state with the direction to
// the camera in the shape's space and its shadow's level; what it draws
// (none: no level set). No level is set while the mode is Off.
Drawing apply(ComplexShape &shape, unsigned int stateId, const Place &place);

}

#endif
