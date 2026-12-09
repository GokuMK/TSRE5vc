/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#ifndef RHISHADERSOURCE_H
#define RHISHADERSOURCE_H

#include <tsre/shape/NightTextures.h>
#include <QByteArray>
#include <QHash>
#include <QSet>
#include <QString>
#include <QStringList>

// Turns the GLSL 3.30 programs of shaders330 into the Vulkan-style GLSL 4.40
// QShaderBaker takes, so both renderers draw with one set of shader sources:
// variant #ifdefs are evaluated, loose uniforms of both stages become one
// std140 block, samplers keep their OpenGL texture units as bindings, and
// attributes and varyings get locations.
namespace RhiShaderSource {

// Binding of the block holding the loose uniforms.
constexpr int UniformBlockBinding = 20;
// Sampler binding of the paged terrain's patch records (TerrainPatch.glsl).
constexpr int TerrainPatchDataBinding = 19;
// The clouds' shadow along the sun (task 28).
constexpr int CloudShadowBinding = 25;
// The sky enclosure's depth map (task 27).
constexpr int SkyEnclosureBinding = 26;
// The far sky enclosure map behind it.
constexpr int SkyEnclosureFarBinding = 27;
// How open the sky is around points of the near and the far map.
constexpr int SkyEnclosureOpenBinding = 28;
constexpr int SkyEnclosureFarOpenBinding = 29;
// The fog volume of the main view (task 33).
constexpr int FogVolumeBinding = 30;
// The fog's floor map, for the sun under the fog (task 33).
constexpr int FogFloorBinding = 31;
// The terrain's shade of a low sun past the shadow maps (TerrainShade).
constexpr int TerrainShadeBinding = 32;
// Vegetation's shadow maps, near, middle and far (task 37): 34 to 36.
constexpr int VegetationShadowBinding = 34;
// Last frame's full matrices of moving instances (task 38), four RGBA32F
// texels each, 256 to a row.
constexpr int MotionMatricesBinding = 37;
constexpr int MotionMatricesPerRow = 256;
// The smoke and steam particles of the light pass (task 41, RhiExhaust.cpp).
constexpr int ExhaustParticlesBinding = 38;
// The lamps' static shadow maps (task 46): 2D arrays, fine and coarse.
constexpr int LampShadowBinding = 39;
constexpr int LampShadowCoarseBinding = 40;
// The cab's sun shadow map (TARGET_SHADOW_CAB).
constexpr int CabShadowBinding = 41;
// The dynamic shadow maps, near, middle and far (task 48): 42 to 44, what
// moves beside the static maps (shadow0, shadow1, shadow2: the caches).
constexpr int DynamicShadowBinding = 42;
// The trains passing through the cab's or car's map's column (task renderer
// 50, TARGET_SHADOW_PASSING).
constexpr int PassingShadowBinding = 45;
// Ground cover (task terrain ground-cover, variant D): the pattern, the
// tile's heights, material map and clearance, read by the vertex shader.
constexpr int CoverPatternBinding = 46;
constexpr int CoverHeightsBinding = 47;
constexpr int CoverMapBinding = 48;
constexpr int CoverClearanceBinding = 49;
// MSTS night textures (task 35), as OpenGL binds them.
constexpr int NightTextureBinding = NightTextures::TextureUnit;

// Vertex attribute locations (as GLUU binds them), and the per-instance
// matrix columns the QRhi renderer adds.
const QHash<QString, int> &attributeLocations();
// Sampler bindings: the texture unit each sampler uses in OpenGL.
const QHash<QString, int> &samplerBindings();

// Keeps the lines of the branches whose #ifdef / #ifndef / #if defined /
// #elif defined conditions hold for the defines.
QByteArray preprocess(const QByteArray &source, const QSet<QString> &defines);

struct Program {
    QByteArray vertex;
    QByteArray fragment;
    // Problems found while converting; empty when it worked.
    QString error;
};
// Converts a program from its include-expanded GLSL 3.30 stage sources.
Program convert(const QByteArray &vertex, const QByteArray &fragment,
                const QStringList &defines);

}

#endif
