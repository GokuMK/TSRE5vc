#version 330 core

in vec4 vertex;
in vec4 normal;
in vec2 aTextureCoord;
in float alpha;
#ifdef TSRE_PBR
in vec4 tangent;
in vec2 aTextureCoord1;
in vec4 vertexColor;
out vec3 vWorldPosition;
out vec3 vWorldNormal;
out vec4 vWorldTangent;
out vec2 vTextureCoord1;
out vec4 vColor;
// Thin surfaces lit through (the shadow lookup's side, below): vegetation
// (set on the QRhi renderer) and diffuse transmission.
uniform int materialVegetation;
uniform vec4 pbrDiffuseTransmission;
#endif
#ifdef TSRE_WATER
out vec3 vWorldPosition;
#endif

uniform float lod;
uniform mat4 uShadowPMatrix;
uniform mat4 uShadow2PMatrix;
uniform mat4 uShadow0PMatrix;
// Normal offset in metres of the near, middle and far shadow lookups and
// the direction towards the shadow-casting sun.
uniform vec3 shadowNormalOffset;
uniform vec3 shadowLightDirection;
#ifdef TSRE_CELL
// A world cell's (renderer task 55): lit by its normals when its light kind
// (cellNight) is 0, 6 or 7; set at the start of main.
float enableNormals;
#else
uniform float enableNormals;
#endif
uniform mat4 uPMatrix;
uniform mat4 uFMatrix;
uniform mat4 uMVMatrix;
uniform mat4 uMSMatrix;
#ifdef TSRE_VELOCITY
// The pixel's motion on screen (task 38, with motion blur on): last
// frame's view-projection, and moving instances' last-frame full matrices
// (instance times part, four texels each, 256 to a row; the instance's
// index, 0 none); the reference's view-projection (the view with the object
// the camera rides where it was last frame and the head as now; else this
// frame's): where the blur's motion is from.
uniform mat4 uPrevPMatrix;
uniform mat4 uRefPMatrix;
uniform sampler2D motionMatrices;
in vec4 instanceMotion;
out vec3 vCurrentClip;
out vec3 vPreviousClip;
out vec3 vReferenceClip;
#endif
#include "Instancing.glsl"
#ifdef TSRE_COVER
#include "GroundCover.glsl"
// Far clumps as the ground (GroundCover.glsl's coverFar): its normal (the
// view's world space, as vWorldNormal) and the share, its colour.
out vec4 vCoverGround;
out vec3 vCoverColor;
#endif
#include "Skinning.glsl"
uniform float fogDensity;
// Geometry below this plane (submission space) is clipped where clip
// distance 0 is enabled: the water reflection pass.
uniform vec4 clipPlane;
#ifdef TSRE_TERRAIN
uniform int terrainPaged;
// Zero is identity. A procedural patch can sample its tile bake without a mesh rebuild.
uniform vec3 terrainTextureRemap;
uniform vec3 terrainMaterialMapRemap;
uniform int terrainVerticesPerPatch;
uniform int terrainPatchSide;
uniform float terrainSampleSpacing;
uniform int terrainApplyGaps;
uniform int terrainMapPass;

#include "TerrainPatch.glsl"
#endif

out vec2 vTextureCoord;
// Model-view of this vertex's instance, for the fragment lighting.
flat out mat4 vModelView;
out float fogFactor;
out vec3 vNormal;
out vec4 shadowPos;
out vec4 shadow2Pos;
out vec4 shadow0Pos;
#ifdef TSRE_RHI
// The cab's sun shadow map (ShadowSampling.glsl): the point's place in it.
uniform mat4 uCabShadowMatrix;
uniform vec4 cabShadowParams;
out vec4 cabShadowPos;
#endif
#ifdef TSRE_CELL
// A world cell's (renderer task 55): its texture's layer and its surface as
// one number, and its light kind and night layer as another, the same at
// every corner.
flat out float vAlpha;
in float cellNight;
flat out float vCellNight;
#else
out float vAlpha;
#endif
out float vTerrainGap;
out vec2 vTerrainMapCoord;
#ifdef TSRE_RHI
// QRhi does not enable clip distances on every backend: the fragment
// shader discards below the clip plane instead.
out float vClipDistance;
#endif
// Position in submission space, for the local lights and the view
// direction.
out vec3 vLightPosition;

void main() {
#ifdef TSRE_CELL
    float cellKind = mod(floor(cellNight + 0.5), 8.0);
    enableNormals = cellKind < 0.5 || cellKind > 5.5 ? 1.0 : 0.0;
    vCellNight = cellNight;
#endif
    // QRhi has no packed 2_10_10_10 vertex format: the paged terrain normal
    // and gap flag arrive as unsigned bytes, round(v * 127) + 128. Round
    // back to the byte: GPUs may turn 128/255 * 255 into a little over 128,
    // and a gap flag above zero discards the fragment.
    vec4 vertexNormal = normal;
#if defined(TSRE_RHI) && defined(TSRE_TERRAIN)
    if (terrainPaged != 0)
        vertexNormal = (round(normal * 255.0) - 128.0) / 127.0;
#endif
    mat4 modelView = instanceModelView();
    vModelView = modelView;
    vec4 renderVertex = vertex;
    // The part's matrix: ground cover places the part itself (below).
    mat4 msMatrix = uMSMatrix;
    vec2 renderUv = aTextureCoord;
#ifdef TSRE_PBR
    vec3 renderTangent = tangent.xyz;
#endif
#ifdef TSRE_SKINNED
    // A skinned vertex, its normal and tangent in shape space.
    mat4 skin = skinMatrix();
    renderVertex = skin * vec4(vertex.xyz, 1.0);
    vertexNormal = vec4(mat3(skin) * normal.xyz, normal.w);
#ifdef TSRE_PBR
    renderTangent = mat3(skin) * tangent.xyz;
#endif
#endif
#ifdef TSRE_COVER
    // Ground cover (GroundCover.glsl): the place's matrix, the part's within.
    mat4 coverModel;
    mat3 coverRotation;
    vec4 coverShade;
    bool coverShown = coverPlace(coverModel, coverRotation, coverShade);
    renderVertex = coverModel * (uMSMatrix * renderVertex);
    vertexNormal = vec4(coverRotation * (mat3(uMSMatrix) * vertexNormal.xyz), vertexNormal.w);
#ifdef TSRE_PBR
    renderTangent = coverRotation * (mat3(uMSMatrix) * renderTangent);
#endif
    msMatrix = mat4(1.0);
#endif
#ifdef TSRE_TERRAIN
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
#endif
    // Look up the shadow maps from a point moved along the normal, further
    // where the surface turns from the sun, so a small depth bias is enough.
    vec4 shadowVertex = modelView * msMatrix * renderVertex;
    vec3 shadowNormal = mat3(modelView) * mat3(msMatrix) * vertexNormal.xyz;
    float shadowNormalLength = length(shadowNormal);
    shadowNormal = shadowNormalLength > 1e-6
            ? shadowNormal/shadowNormalLength*enableNormals : vec3(0.0);
#ifdef TSRE_PBR
    // Thin foliage can receive transmitted sunlight on either side. Move
    // the receiver towards the light-facing side of the surface: an offset
    // away from the sun creates self-shadowing, worse in coarser cascades.
    // Only surfaces lit through: a solid one facing away from the sun has
    // no sun to lose, and turned towards it its lookup went through a thin
    // roof above (a 3D cab's ceiling, 5-8 cm under ET22's roof, read the
    // map as open and took the sunlit ground's light; the user, 2026-11-11).
    if ((materialVegetation != 0 || pbrDiffuseTransmission.a > 0.0)
            && dot(shadowNormal, shadowLightDirection) < 0.0)
        shadowNormal = -shadowNormal;
#endif
    float sunCos = max(dot(shadowNormal, shadowLightDirection), 0.0);
    vec3 shadowOffset = shadowNormal*sqrt(1.0 - sunCos*sunCos);
    shadowPos = uShadowPMatrix * (shadowVertex + vec4(shadowOffset*shadowNormalOffset.y, 0.0));
    shadow2Pos = uShadow2PMatrix * (shadowVertex + vec4(shadowOffset*shadowNormalOffset.z, 0.0));
    shadow0Pos = uShadow0PMatrix * (shadowVertex + vec4(shadowOffset*shadowNormalOffset.x, 0.0));
#ifdef TSRE_RHI
    cabShadowPos = uCabShadowMatrix * (shadowVertex + vec4(shadowOffset*cabShadowParams.y, 0.0));
#endif
#ifdef TSRE_PBR
    vWorldPosition = shadowVertex.xyz;
    vWorldNormal = mat3(modelView) * mat3(msMatrix) * vertexNormal.xyz;
#ifdef TSRE_COVER
    vCoverGround = vec4(mat3(modelView) * coverShade.xyz, coverShade.w);
    vCoverColor = coverValues[9].rgb;
#endif
    vWorldTangent = vec4(mat3(modelView) * mat3(msMatrix) * renderTangent, tangent.w);
    vTextureCoord1 = aTextureCoord1;
    vColor = vertexColor;
#endif
#ifdef TSRE_WATER
    vWorldPosition = shadowVertex.xyz;
#endif
    gl_Position = uPMatrix * modelView * msMatrix * renderVertex;
#ifdef TSRE_COVER
    // A rejected place: out of the view.
    if (!coverShown)
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
#endif
    vLightPosition = shadowVertex.xyz;
#ifdef TSRE_VELOCITY
    vec4 previousWorld = shadowVertex;
    int motion = int(instanceMotion.x + 0.5);
    if (motion > 0) {
        int m = motion - 1;
        ivec2 at = ivec2((m % 256) * 4, m / 256);
        mat4 previous = mat4(texelFetch(motionMatrices, at, 0), texelFetch(motionMatrices, at + ivec2(1, 0), 0),
                             texelFetch(motionMatrices, at + ivec2(2, 0), 0),
                             texelFetch(motionMatrices, at + ivec2(3, 0), 0));
        previousWorld = previous * renderVertex;
    }
    vec4 previousClip = uPrevPMatrix * previousWorld;
    vec4 referenceClip = uRefPMatrix * previousWorld;
    vCurrentClip = gl_Position.xyw;
    vPreviousClip = previousClip.xyw;
    vReferenceClip = referenceClip.xyw;
#endif
#ifdef TSRE_RHI
    vClipDistance = dot(shadowVertex, clipPlane);
#else
    gl_ClipDistance[0] = dot(shadowVertex, clipPlane);
#endif
    vec4 fogPosition = uFMatrix * modelView * msMatrix * renderVertex;
#ifdef TSRE_TERRAIN
    vTextureCoord = renderUv * (1.0 + terrainTextureRemap.x) + terrainTextureRemap.yz;
    vTerrainMapCoord = renderUv * terrainMaterialMapRemap.x + terrainMaterialMapRemap.yz;
#else
    vTextureCoord = renderUv;
    vTerrainMapCoord = vec2(0.0);
#endif

    fogFactor = sqrt((fogPosition.x)*(fogPosition.x) + (fogPosition.z)*(fogPosition.z))/(lod*1.4);
    fogFactor = clamp(fogFactor, 0.0, fogDensity);
    fogFactor = min(fogFactor, lod);
    fogFactor = abs(fogFactor);


    vNormal = vertexNormal.xyz;
#ifdef TSRE_TERRAIN
    vAlpha = terrainPaged != 0
            ? (terrainMapPass != 0 ? -0.01 : 0.0) : alpha;
    vTerrainGap = terrainPaged != 0 && terrainApplyGaps != 0 ? vertexNormal.w : 0.0;
#else
    vAlpha = alpha;
    vTerrainGap = 0.0;
#endif
#ifdef TSRE_COVER_BAKED
    // Its alpha and second texture coordinates carry its place (above).
    vAlpha = 1.0;
    vTextureCoord1 = vec2(0.0);
#endif

}
