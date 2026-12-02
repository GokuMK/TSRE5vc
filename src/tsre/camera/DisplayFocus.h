/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef DISPLAYFOCUS_H
#define DISPLAYFOCUS_H

// A closer look at a display (task scripting 10, the user's 2026-11-30): E
// on a display takes the camera in front of it, looking straight at it, the
// display 60 % of the view's width (85 % of its height for a tall one); E
// held takes it out gradually, Esc back at once. The geometry (where to look
// from) and the way there and back; the game view says when, the camera
// (CameraFree::setOwnPose) shows it.
class DisplayFocus {
public:
    // A display's face: its middle, the vector across its document (its
    // width, left to right) and up it (its height, bottom to top).
    struct Face {
        float centre[3] = {0.0f, 0.0f, 0.0f};
        float across[3] = {0.0f, 0.0f, 0.0f};
        float up[3] = {0.0f, 0.0f, 0.0f};
    };
    // A view: its eye, its axes (right, up, forward: unit, square to each
    // other) and how wide it sees: the tangents of half its field of view
    // across and up.
    struct View {
        float eye[3] = {0.0f, 0.0f, 0.0f};
        float right[3] = {1.0f, 0.0f, 0.0f};
        float up[3] = {0.0f, 1.0f, 0.0f};
        float forward[3] = {0.0f, 0.0f, -1.0f};
        float tanAcross = 1.0f;
        float tanUp = 1.0f;
        // Its near plane's distance (the camera goes no nearer than
        // NearShare of it).
        float nearPlane = 0.2f;
    };
    // The camera's own place and look in the frame of what it rides
    // (CameraFree::ownPose: playerPos; playerRot, yaw and pitch).
    struct Pose {
        float position[3] = {0.0f, 0.0f, 0.0f};
        float look[2] = {0.0f, 0.0f};
        // The view's zoom: its field of view's tangents times this (1: as
        // set; less for a display too small to fill its share from the
        // nearest the camera goes).
        float zoom = 1.0f;
    };

    // The display's share of the view (the user's 60 %, fixed), a tall
    // one's of its height; the camera no nearer than its view's near plane
    // times NearShare (0.25 m: the scene is drawn from 0.2 m), the view
    // zoomed in for a display smaller (a cab radio's 13 cm screen).
    static constexpr float WidthShare = 0.6f;
    static constexpr float HeightShare = 0.85f;
    static constexpr float NearShare = 1.25f;
    // In (and back on Esc) in this long, eased; out with E held, from the
    // display to the head, in this long.
    static constexpr float InSeconds = 0.35f;
    static constexpr float OutSeconds = 1.5f;
    // E let go on the way out: under this share of the way, back to the
    // display; at or over it, on out to the head.
    static constexpr float OutCommit = 0.3f;
    // The steepest look at a display (radians, 89 degrees): one lying flat
    // is looked at from this, tipped towards its top (the camera's view has
    // no roll and is lost straight down).
    static constexpr float MostSteep = 1.5533430f;

    // The view a view-projection matrix (column-major, OpenGL's) draws:
    // false for one that cannot be inverted.
    static bool viewOf(const float *viewProjection, View &view);
    // A view from its eye, the point it looks at and its up (lookAt's), with
    // its field of view's tangents and its near plane.
    static View viewFrom(const float *eye, const float *target, const float *up, float tanAcross, float tanUp,
                         float nearPlane);
    // A square's face from its matrix (Ui::ShapeDisplays::squareMatrix: the
    // unit square, the document's left at x 0.5, its top at y 0.5).
    static Face squareFace(const float *matrix);
    // A replaced texture's face from a triangle the ray met: its corners
    // (three points), their texture coordinates and the point met's
    // (`at`); the document is the whole texture (0 to 1) holding that
    // point, its top at v 1 (Eng::pickCabDisplay's y). False for a triangle
    // whose texture coordinates have no area.
    static bool textureFace(const float *corners, const float *uvs, const float *at, Face &face);
    // A face given in `from`'s space in `to`'s (one view seen in two
    // spaces: a cab's picker's and the camera's).
    static Face moved(const Face &face, const View &from, const View &to);
    // Where to look at it from, in `view`'s space: in front of its middle,
    // on the side the view's eye is, far enough for its width to take
    // WidthShare of the view (HeightShare of its height for a tall one),
    // never nearer than NearShare of the view's near plane (`zoom` the
    // view's zoom for its share from there, else 1); `forward` straight at
    // it (unit), or for one lying flat at most MostSteep, tipped towards its
    // top (the view's up is y). False for a face without area.
    static bool lookAt(const Face &face, const View &view, float *eye, float *forward, float *zoom = nullptr);

    // Going in, there, or on the way back.
    bool active() const { return mode != Mode::None; }
    // All the way in, resting there.
    bool on() const { return mode == Mode::Rest && share >= 1.0f; }
    // Taken out with E held.
    bool goingOut() const { return mode == Mode::Out; }
    // From where the camera is (`from`) to `target`; `head` where it comes
    // back to, kept while active (another display looked at from one).
    void begin(const Pose &head, const Pose &from, const Pose &target);
    // E held: out towards the head while held. Let go (the user's,
    // 2026-12-02: no stop part way), back to the display if it went less
    // than OutCommit of the way, else on to the head, as Esc.
    void out(bool held);
    // How far out: E held so many seconds past a tap (OutSeconds the whole
    // way from the display), by the clock, not the frames (a slow frame
    // would carry a short hold past OutCommit).
    void outHeld(float seconds);
    // Esc: back to the head, eased.
    void back();
    // Over at once (the camera's own place left to its owner).
    void end();
    // `seconds` on: the pose to show now; false once it is back at the head
    // (`pose` the head; over).
    bool step(float seconds, Pose &pose);
    const Pose &head() const { return headPose; }
    // How far out it is: 0 at the display, 1 at the head (logs).
    float outShare() const { return 1.0f - share; }
    const Pose &target() const { return targetPose; }

private:
    // Return: back to the display from part way out (E let go early).
    enum class Mode { None, In, Rest, Out, Back, Return };
    Mode mode = Mode::None;
    Pose headPose, fromPose, targetPose;
    // In: how far from `fromPose` (0 to 1); otherwise how far from the
    // head (0) to the display (1).
    float progress = 0.0f;
    float share = 0.0f;
    // Out: the share it went out from.
    float outFrom = 0.0f;
    static Pose mix(const Pose &a, const Pose &b, float t);
};

#endif // DISPLAYFOCUS_H
