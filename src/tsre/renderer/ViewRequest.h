/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef VIEWREQUEST_H
#define VIEWREQUEST_H

// A view the renderer draws into a texture (task scripting 11, view
// surfaces): a camera's on a car (shown on a monitor: a display's square or
// replaced texture, or a picture in a document), or a mirror's (shown on
// its glass). Both are a camera: a view matrix and a projection; a mirror's
// is the eye reflected in the glass, its frustum through the glass's
// corners and its near plane the glass's (Ui::ViewSurfaces::mirrorMatrices),
// so the texture lies on the glass by the glass's own texture coordinates,
// right for the eye where it is now. Made after the frame's scene is
// gathered, drawn from it (Renderer::drawViews) before the frame's own view.
struct ViewRequest {
    enum class Kind { Camera, Mirror };
    Kind kind = Kind::Camera;
    // The texture drawn into: a backend texture object, as
    // RenderItem::Material::textureObject and UiDrawList::objectTextures take
    // it. 0: the renderer makes one of `width` x `height` and puts it here
    // (kept by the surface, freed with Renderer::releaseUiTexture). Its
    // first row is the view's top, its first column the view's left, as an
    // image's (drawUiTexture's); mipmapped, clamped at its edges.
    unsigned int texture = 0;
    int width = 0;
    int height = 0;
    // Its rows bottom first instead (a camera shown on an .e3d model's
    // replaced texture, its v up: ViewSurface::bottomRowFirst).
    bool bottomRowFirst = false;
    // Submission space to the view's camera space (view) and on to clip
    // space (projection), column-major, OpenGL's clip space (z -1 to 1,
    // as QMatrix4x4::frustum).
    float view[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    float projection[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    // Where it looks from (submission space): levels of detail, sorting.
    float eye[3] = {0.0f, 0.0f, 0.0f};
    // Its near and far planes' distances (m) along its look.
    float nearest = 0.1f;
    float farthest = 1000.0f;
    // The frustum's left, right, bottom and top at a distance of 1 along
    // its look (in the view's space): the projection for another near and
    // far (a band's, Renderer::LayeredView) is QMatrix4x4::frustum(left *
    // near, right * near, bottom * near, top * near, near, far).
    float frustum[4] = {-1.0f, 1.0f, -1.0f, 1.0f};
    // A mirror's glass plane (submission space: a unit normal out of the
    // glass's face, n . p + d >= 0 kept), for the bands whose near plane is
    // nearer than the glass (as the water's LayeredView::mirrorPlane).
    bool clips = false;
    float plane[4] = {0.0f, 1.0f, 0.0f, 0.0f};
    // Its projection mirrors the picture (a mirror's, most often): its
    // triangles wind the other way, so the other face is culled.
    bool flipped = false;
    // Set by the renderer: drawn this frame (the surface then has a new
    // picture: documents showing it are drawn again).
    bool drawn = false;
};

#endif // VIEWREQUEST_H
