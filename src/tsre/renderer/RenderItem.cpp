/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors. 
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later. 
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/renderer/RenderItem.h>
#include <tsre/renderer/RenderStats.h>
#include <tsre/Game.h>
#include <tsre/texture/TexLib.h>
#include <tsre/texture/Texture.h>
#include <tsre/texture/TextureAlpha.h>
#include <tsre/math3d/Vector3f.h>
#include <tsre/math3d/Vector4f.h>
#include <QOpenGLFunctions>
#include <algorithm>
#include <cmath>

RenderItem::RenderItem() {
    RenderStats::countRenderItem();
}

RenderItem::RenderItem(const RenderItem& orig) {
    RenderStats::countRenderItem();
    *this = orig;
}

RenderItem::~RenderItem() {
}

void RenderItem::setVertexAttributes(VertexAttr attr){
    mesh.layout = attr;
    material.lit = attr == VNT || attr == VNTA;
}

void RenderItem::disableTextures(Vector4f* color){
    disableTextures(color->x, color->y, color->z, color->c);
}

void RenderItem::disableTextures(Vector3f* color){
    disableTextures(color->x, color->y, color->z, 1.0f);
}

void RenderItem::disableTextures(float x, float y, float z, float a){
    material.textured = false;
    material.color[0] = x;
    material.color[1] = y;
    material.color[2] = z;
    material.color[3] = a;
}

void RenderItem::setSelectionId(quint32 id){
    selectionId = id;
}

void RenderItem::enableTextures(unsigned int textureObject){
    material.textured = true;
    material.textureObject = textureObject;
}

void RenderItem::enableTextureId(int id){
    material.textured = true;
    material.textureId = id;
}

unsigned char RenderItem::drawSurface() const{
    if(material.opacity < 1.0f && material.surface != SURFACE_TERRAIN)
        return SURFACE_BLENDED;
    if((material.surface != SURFACE_BLENDED && material.surface != SURFACE_ALPHA_TEST)
            || !material.textured || pbr.enabled || Game::blendedParts == 0)
        return material.surface;
    // Until the texture has loaded the part stays as its material says.
    unsigned char alpha = material.textureAlpha;
    if(material.textureId >= 0){
        const auto found = TexLib::mtex.find(material.textureId);
        // A texture released for memory keeps its class until it is back.
        alpha = found != TexLib::mtex.end() && found->second != nullptr
                        && (found->second->loaded || found->second->released)
                ? found->second->alphaClass.load() : TextureAlpha::Unknown;
    }
    // A texture without transparent texels cuts nothing out: opaque (so it
    // also counts in the opaque-only passes, as the sky enclosure).
    if(alpha == TextureAlpha::Opaque)
        return SURFACE_OPAQUE;
    if(material.surface == SURFACE_ALPHA_TEST)
        return SURFACE_ALPHA_TEST;
    if(alpha == TextureAlpha::Binary && Game::blendedParts >= 2)
        return SURFACE_ALPHA_TEST;
    return SURFACE_BLENDED;
}

bool RenderItem::blendsInTwoParts() const{
    return material.surface == SURFACE_BLENDED && material.textured && material.opacity >= 1.0f
            && !material.decal && (!pbr.enabled || pbr.inTwoParts) && !water.enabled
            && drawSurface() == SURFACE_BLENDED;
}

void RenderItem::setBounds(const float *center, float radius, const float *transform){
    if(radius < 0.0f){
        bounds = Bounds();
        return;
    }
    if(transform == nullptr){
        std::copy(center, center + 3, bounds.center);
        bounds.radius = radius;
        return;
    }
    float scale = 0.0f;
    for(int column = 0; column < 3; ++column){
        const float *axis = transform + column * 4;
        scale = std::max(scale, axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
    }
    for(int i = 0; i < 3; ++i)
        bounds.center[i] = transform[i] * center[0] + transform[4 + i] * center[1]
                + transform[8 + i] * center[2] + transform[12 + i];
    bounds.radius = radius * std::sqrt(scale);
}

void RenderItem::addCopy(const float *matrix, const float *center, float radius){
    setBounds(center, radius, matrix);
    copies.matrices.append(QVector<float>(matrix, matrix + 16));
    copies.spheres.append({bounds.center[0], bounds.center[1], bounds.center[2], bounds.radius});
}

void RenderItem::boundCopies(){
    const int count = copies.count();
    if(count == 0)
        return;
    const float *spheres = copies.spheres.constData();
    // Around the middle of their box.
    float low[3], high[3];
    for(int i = 0; i < 3; ++i){
        low[i] = spheres[i] - spheres[3];
        high[i] = spheres[i] + spheres[3];
    }
    for(int k = 1; k < count; ++k)
        for(int i = 0; i < 3; ++i){
            low[i] = std::min(low[i], spheres[k * 4 + i] - spheres[k * 4 + 3]);
            high[i] = std::max(high[i], spheres[k * 4 + i] + spheres[k * 4 + 3]);
        }
    for(int i = 0; i < 3; ++i)
        bounds.center[i] = 0.5f * (low[i] + high[i]);
    bounds.radius = 0.0f;
    for(int k = 0; k < count; ++k){
        float squared = 0.0f;
        for(int i = 0; i < 3; ++i)
            squared += (spheres[k * 4 + i] - bounds.center[i]) * (spheres[k * 4 + i] - bounds.center[i]);
        bounds.radius = std::max(bounds.radius, std::sqrt(squared) + spheres[k * 4 + 3]);
    }
    // Over the rounding: a copy in view must never be refused with them all.
    bounds.radius *= 1.0001f;
}

RenderItem::Primitive RenderItem::primitiveFromGl(unsigned int mode){
    switch(mode){
    case GL_TRIANGLE_STRIP: return PRIMITIVE_TRIANGLE_STRIP;
    case GL_TRIANGLE_FAN: return PRIMITIVE_TRIANGLE_FAN;
    case GL_LINES: return PRIMITIVE_LINES;
    case GL_LINE_STRIP: return PRIMITIVE_LINE_STRIP;
    case GL_LINE_LOOP: return PRIMITIVE_LINE_LOOP;
    case GL_POINTS: return PRIMITIVE_POINTS;
    default: return PRIMITIVE_TRIANGLES;
    }
}

RenderItem::IndexType RenderItem::indexTypeFromGl(unsigned int type){
    return type == GL_UNSIGNED_INT ? INDEX_U32 : INDEX_U16;
}
