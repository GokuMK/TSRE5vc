#version 330 core

in vec4 vertex;
in vec4 normal;
in vec2 aTextureCoord;
in float alpha;

uniform float lod;
uniform mat4 uPMatrix;
uniform mat4 uShadowPMatrix;
uniform mat4 uMVMatrix;
uniform mat4 uMSMatrix;
#include "Instancing.glsl"
#ifdef TSRE_COVER_BAKED
in vec2 aTextureCoord1;
#endif
#ifdef TSRE_COVER
#include "GroundCover.glsl"
#endif
#include "Skinning.glsl"
uniform int terrainPaged;
uniform int terrainVerticesPerPatch;
uniform int terrainPatchSide;
uniform float terrainSampleSpacing;
uniform int terrainApplyGaps;
uniform int terrainMapPass;

#include "TerrainPatch.glsl"

out vec2 vTextureCoord;
out float vTerrainGap;
// Paged terrain casts whole, its texture's alpha aside (it is drawn
// opaque, StandardFog).
out float vOpaque;

void main() {
    // QRhi has no packed 2_10_10_10 vertex format: the paged terrain normal
    // and gap flag arrive as unsigned bytes, round(v * 127) + 128. Round
    // back to the byte: GPUs may turn 128/255 * 255 into a little over 128,
    // and a gap flag above zero discards the fragment.
    vec4 vertexNormal = normal;
#if defined(TSRE_RHI)
    if (terrainPaged != 0)
        vertexNormal = (round(normal * 255.0) - 128.0) / 127.0;
#endif
    vec4 renderVertex = vertex;
    vec2 renderUv = aTextureCoord;
#ifdef TSRE_SKINNED
    renderVertex = skinMatrix() * vec4(vertex.xyz, 1.0);
#endif
    if (terrainPaged != 0) {
        int patchSlot = terrainVertexId() / terrainVerticesPerPatch;
        int localVertexId = terrainVertexId() - patchSlot * terrainVerticesPerPatch;
        int localSampleZ = localVertexId / terrainPatchSide;
        int localSampleX = localVertexId - localSampleZ * terrainPatchSide;
        vec2 terrainLocalSample = vec2(float(localSampleX), float(localSampleZ));
        TerrainPatchParams params = terrainPatchParams(patchSlot);
        renderVertex = vec4(params.uvAndOriginX.w + terrainLocalSample.x * terrainSampleSpacing,
                            vertex.x,
                            params.uvAndOriginZ.w + terrainLocalSample.y * terrainSampleSpacing,
                            1.0);
        renderUv = vec2(terrainLocalSample.x * params.uvAndOriginX.x
                        + terrainLocalSample.y * params.uvAndOriginX.y
                        + params.uvAndOriginX.z,
                        terrainLocalSample.x * params.uvAndOriginZ.x
                        + terrainLocalSample.y * params.uvAndOriginZ.y
                        + params.uvAndOriginZ.z);
    }
#ifdef TSRE_COVER
    // Ground cover (GroundCover.glsl): the place's matrix around the part's;
    // a rejected place out of the map.
    mat4 coverModel;
    mat3 coverRotation;
    vec4 coverShade;
    bool coverShown = coverPlace(coverModel, coverRotation, coverShade);
    gl_Position = coverShown ? uShadowPMatrix * instanceModelView() * coverModel * uMSMatrix * renderVertex
                             : vec4(2.0, 2.0, 2.0, 1.0);
#else
    gl_Position = uShadowPMatrix * instanceModelView() * uMSMatrix * renderVertex;
#endif
    vTextureCoord = renderUv;
    vTerrainGap = terrainPaged != 0 && terrainApplyGaps != 0 ? vertexNormal.w : 0.0;
    vOpaque = terrainPaged != 0 ? 1.0 : 0.0;
}
