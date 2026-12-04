// Sun visibility of a lit fragment from the near, middle and far shadow
// maps. Each fragment samples one map: the near map (shadow0) covers the
// camera's surroundings in more detail, shadow1 takes over outside it and
// shadow2 beyond that. Included by the lit standard shaders after their
// shadow inputs, uniforms and poissonDisk.

// Tap spread (x near, y middle) and depth-bias (z near, w middle) scales of
// the near and middle maps; they keep the blur and the bias of surfaces
// without normals the same in world space in every map.
uniform vec4 shadowMapScale;
// Depth bias of the near and middle maps for surfaces with normals, whose
// lookups the vertex shader moves along the normal.
uniform vec2 shadowDepthBias;

// Receiver-plane depth bias: the change of the fragment's shadow-map depth
// per unit of shadow-map UV, from the screen-space derivatives of its
// shadow coordinates. Each filter tap compares against the receiver's depth
// at the tap, not at the centre, so wide filters do not shadow sloped
// surfaces themselves. Zero where the derivatives are degenerate.
vec2 receiverPlaneGradient(vec3 coord) {
    vec3 dx = dFdx(coord);
    vec3 dy = dFdy(coord);
    float det = dx.x*dy.y - dx.y*dy.x;
    if (abs(det) < 1e-14)
        return vec2(0.0);
    return vec2(dy.y*dx.z - dx.y*dy.z, dx.x*dy.z - dy.x*dx.z) / det;
}

// Receiver depth change at a tap offset, limited at grazing angles and at
// silhouettes, where the derivatives span different surfaces.
float receiverPlaneBias(vec2 gradient, vec2 offset, float limit) {
    return clamp(dot(gradient, offset), -limit, limit);
}

#ifdef TSRE_RHI
// Clouds between the sun and a point (task 28): maps of what they let
// through along the sun from a plane under them, around the camera, each
// drifting with its layer: straight through (red low, green mid; the light
// shafts') and in all, the light scattered through the cloud too (blue low,
// alpha mid; two-stream, by the cloud's optical depth: thin clouds' shadows
// light, a cumulus's about a quarter of the sun, a storm's dark).
uniform sampler2D cloudShadowMap;
// The low layer's map's centre (x, z), 1 / the maps' extent, on (1) or off
// (0).
uniform vec4 cloudShadowArea;
// The mid layer's map's centre (x, z).
uniform vec4 cloudShadowMid;
// The sun's x / y and z / y (along it to the maps' plane), the plane's y,
// the clouds' average shade (past the maps).
uniform vec4 cloudShadowSun;

// Fog lying on the ground (task 33): the floor map (floor, the share of the
// fog's depth pooled above it, ground, moisture) and the fog's shape. The sun
// reaches a point under the fog's top through the fog above it, along the
// sun: a low sun not at all, so the ground under thick fog has no shadows.
uniform sampler2D fogFloorMap;
// The fog's extinction at the floor (1/m; 0 without fog), depth (m), base
// (m), 1 / sin of the light's height.
uniform vec4 fogShape;
// The map's north-west corner (x, z), its size (m), the view's y less heights.
uniform vec4 fogPlace;
// The patches (RhiFog.cpp): the map's corner in world metres (east, north,
// wrapped), the weather's patchiness, its pooling; how far they have drifted.
uniform vec4 fogPatchPlace;
uniform vec4 fogDrift;

// Patches (step 5): fog thinning into holes and its top rising and falling,
// a sum of value noise at 600, 240 and 90 m in world metres (east, north,
// wrapped every 36 km, which each scale repeats over exactly), drifting
// together with the wind near the ground, so that the fog's history can
// follow them (each at its own pace, they smeared in it with the clock
// running fast, unlike newly seen fog). 0-1, about 0.5.
float fogHash(vec2 i) {
    vec3 p3 = fract(vec3(i.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float fogNoise(vec2 p, float period) {
    vec2 i = floor(p);
    vec2 f = p - i;
    vec2 u = f * f * (3.0 - 2.0 * f);
    float a = fogHash(mod(i, period)), b = fogHash(mod(i + vec2(1.0, 0.0), period));
    float c = fogHash(mod(i + vec2(0.0, 1.0), period)), d = fogHash(mod(i + vec2(1.0, 1.0), period));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y);
}

float fogPatches(vec2 q, vec2 drift) {
    vec2 p = q - drift;
    return fogNoise(p / 600.0, 60.0) * 0.55 + fogNoise(p / 240.0 + 17.0, 150.0) * 0.3
            + fogNoise(p / 90.0 + 41.0, 400.0) * 0.15;
}

// The patches' noise at a fragment's place, kept for the fog's other uses
// there (Haze.glsl).
vec3 fogNoisePosition;
float fogNoiseValue;
bool fogNoiseKept = false;

float fogPatchesAt(vec3 position) {
    if (!fogNoiseKept || fogNoisePosition != position) {
        fogNoiseValue = fogPatches(vec2(position.x - fogPlace.x, fogPlace.y - position.z) + fogPatchPlace.xy, fogDrift.xy);
        fogNoisePosition = position;
        fogNoiseKept = true;
    }
    return fogNoiseValue;
}

float fogSunThrough(vec3 position) {
    if (fogShape.x <= 0.0)
        return 1.0;
    vec2 m = (position.xz - fogPlace.xy) / fogPlace.z;
    if (any(lessThan(m, vec2(0.0))) || any(greaterThan(m, vec2(1.0))))
        return 1.0;
    vec4 cell = textureLod(fogFloorMap, m, 0.0);
    float height = position.y - fogPlace.w;
    float top = max(cell.x + fogShape.y * cell.y * fogPatchPlace.w, cell.z + fogShape.y * 0.5 * cell.w);
    // The fog's patches, as the fog's volume has them.
    float n = fogPatchesAt(position);
    top += (n - 0.5) * fogShape.y * (0.15 + 0.45 * fogPatchPlace.z);
    float holes = mix(1.0, smoothstep(0.3, 0.6, n), fogPatchPlace.z);
    float above = max(top - max(height, cell.x + fogShape.z), 0.0);
    return exp(-fogShape.x * (1.0 + 0.5 * cell.w) * holes * min(above * fogShape.w, 3000.0));
}

// The terrain's shade of a low sun or moon past the shadow maps' 700 m
// (TerrainShade): over 16 km, the height under which the ground towards the
// light hides it (a hill the sun has set behind).
uniform sampler2D terrainShadeMap;
// The map's north-west corner (x, z), its size (m), the view's y less heights.
uniform vec4 terrainShadePlace;
// On (1) or off (0), the map's reference height (m), 1 / the light's fading
// band (m).
uniform vec4 terrainShadeParams;

float terrainShade(vec3 position) {
    if (terrainShadeParams.x <= 0.0)
        return 1.0;
    vec2 m = (position.xz - terrainShadePlace.xy) / terrainShadePlace.z;
    if (any(lessThan(m, vec2(0.0))) || any(greaterThan(m, vec2(1.0))))
        return 1.0;
    float top = textureLod(terrainShadeMap, m, 0.0).r + terrainShadeParams.y;
    return clamp((position.y - terrainShadePlace.w - top) * terrainShadeParams.z + 1.0, 0.0, 1.0);
}

float cloudShadow(vec3 position) {
    float fog = fogSunThrough(position) * terrainShade(position);
    if (cloudShadowArea.w <= 0.0)
        return fog;
    vec2 p = position.xz + cloudShadowSun.xy * (cloudShadowSun.z - position.y);
    vec2 low = (p - cloudShadowArea.xy) * cloudShadowArea.z + 0.5;
    vec2 mid = (p - cloudShadowMid.xy) * cloudShadowArea.z + 0.5;
    // Past the maps the clouds' average shade (their clamped edges would
    // stretch into stripes), with no hard border.
    float inside = smoothstep(0.5, 0.45, max(max(abs(low.x - 0.5), abs(low.y - 0.5)),
                                             max(abs(mid.x - 0.5), abs(mid.y - 0.5))));
    // The two layers' optical depths add: 1 / (1 + k (d1 + d2)) from each
    // 1 / (1 + k d).
    float lowThrough = max(textureLod(cloudShadowMap, low, 0.0).b, 1e-3);
    float midThrough = max(textureLod(cloudShadowMap, mid, 0.0).a, 1e-3);
    float through = 1.0 / max(1.0 / lowThrough + 1.0 / midThrough - 1.0, 1.0);
    float shade = mix(cloudShadowSun.w, through, inside);
    return mix(1.0, shade, cloudShadowArea.w) * fog;
}
#endif

#ifdef TSRE_RHI
// The sky enclosure (task 27): the depth of the highest surface seen from
// straight above around the camera. A point with something over it (terrain
// over a tunnel, a deck, a roof) is enclosed: it gets less of the sky's
// ambient light, and lamps keep their night strength there by day.
uniform sampler2D skyEnclosureMap;
uniform mat4 skyEnclosureMatrix;
// On (1) or off (0), metres per unit of the map's depth, the filter's
// spacing (map coordinates), the ambient light left where fully enclosed.
uniform vec4 skyEnclosureParams;
// The daylight scale of lamps where the sky is open (1 without the map).
uniform float localLightDay;
// The far map behind it (wider, coarser; terrain and large objects): on (1)
// or off (0), its filter's spacing.
uniform sampler2D skyEnclosureFarMap;
uniform mat4 skyEnclosureFarMatrix;
uniform vec2 skyEnclosureFar;
// How open the sky is around each point of the near and the far map (0 deep
// under cover, towards 1 near open sky), on (1) or off (0) each.
uniform sampler2D skyEnclosureOpenMap;
uniform sampler2D skyEnclosureFarOpenMap;
uniform vec2 skyEnclosureOpen;
// Vegetation (1): trees, bushes and hedges are never under a roof, and the
// maps leave them out; open sky without lookups (task 37). A world cell's
// (renderer task 55) from its vertex's light kind (StandardFog.fs's main).
#ifdef TSRE_CELL
int materialVegetation;
#else
uniform int materialVegetation;
#endif
// Vegetation's own shadow maps (task 37), with the main maps' matrices:
// whether they are drawn, and the share of the sun vegetation itself loses
// deep in their shade.
uniform sampler2DShadow vegetationShadow0;
uniform sampler2DShadow vegetationShadow1;
uniform sampler2DShadow vegetationShadow2;
uniform int vegetationShadowsOn;
uniform float vegetationSelfShadow;
// The depth into a crown from where its shade is the deep one (the depth
// units of the near, middle and far map) and the share of the sun a leaf
// nearer the crown's lit side loses.
uniform vec4 vegetationCrown;
#ifdef TSRE_RHI
// The dynamic shadow maps (task 48): what moves (trains, animated objects),
// drawn every frame with the static maps' matrices beside the cached static
// casters (shadow0, shadow1, shadow2); their depth bias against the static
// maps' (1 at the same size, more at half: larger texels).
uniform sampler2DShadow dynamicShadow0;
uniform sampler2DShadow dynamicShadow1;
uniform sampler2DShadow dynamicShadow2;
uniform vec3 dynamicShadowBias;
// Where each dynamic map holds something (32 x 32 cells over its square, a
// bit a cell, near, middle, far: RhiRenderer::markDynamicCells): its taps
// elsewhere are skipped (an empty map's everywhere).
uniform uvec4 dynamicShadowCells[24];
bool dynamicCell(int map, vec2 uv) {
    ivec2 c = ivec2(clamp(uv, 0.0, 0.99999)*32.0);
    int bit = c.y*32 + c.x;
    int word = bit >> 5;
    uvec4 v = dynamicShadowCells[map*8 + (word >> 2)];
    int lane = word & 3;
    uint w = lane == 0 ? v.x : lane == 1 ? v.y : lane == 2 ? v.z : v.w;
    return ((w >> uint(bit & 31)) & 1u) != 0u;
}
#endif
// The cab's sun shadow map (TARGET_SHADOW_CAB, while the view rides a cab;
// a car's, four times as wide as high, while the camera is in one: task
// renderer 49): its weight (x: 0 off, fading in to 1), normal offset (y, m,
// the vertex shader's), depth bias (z, its depth units) and tap spread (w, its
// UV across). Fine texels moving with the train: its own frames and pillars
// do not crawl over the near map's grid.
uniform sampler2DShadow cabShadowMap;
uniform vec4 cabShadowParams;
// The cab's or car's map holding the train alone, drawn when its cache asks
// (task renderer 50): inside its box the world's shadows come from the
// static maps (x 1), and trains passing through its column from a small map
// of their own (cabPassingMap, y 1 while one passes; z, w a texel in its
// UV). x 0: the map holds everything in its column, as before.
uniform sampler2DShadow cabPassingMap;
uniform vec4 cabShadowWorld;
// Its filter (RouteEditorGLWidget's cab tuning): the kernel (0 the 16-point
// disc of cabShadowParams.w; 3, 5 or 7 a tent over so many texels), a texel
// in its UV across (y) and up (w; 0: as across), the per-tap receiver-plane
// correction (1 on, 0 off).
uniform vec4 cabShadowFilter;

// A tap of the cab map at uv: a filtered 2 x 2 comparison, its depth moved
// along the receiver's plane by the tap's distance from the point.
float cabTap(vec2 uv, vec3 c, float depth, vec2 gradient, float limit) {
    return texture(cabShadowMap, vec3(uv, depth + cabShadowFilter.z*receiverPlaneBias(gradient, uv - c.xy, limit)));
}

// The lit share under a tent over 3, 5 or 7 texels (Castaño's, as The
// Witness filtered its maps): taps between texels weighted so that the sum
// is the tent's, even over whole texels: an edge moving a fraction of a
// texel changes the result gently, no steps.
float cabTentLit(vec3 c, float depth, vec2 gradient, float limit) {
    vec2 texel = vec2(cabShadowFilter.y, cabShadowFilter.w > 0.0 ? cabShadowFilter.w : cabShadowFilter.y);
    vec2 uv = c.xy/texel;
    vec2 base = floor(uv + 0.5);
    float s = uv.x + 0.5 - base.x;
    float t = uv.y + 0.5 - base.y;
    base = (base - 0.5)*texel;
    float sum = 0.0;
    int kernel = int(cabShadowFilter.x + 0.5);
    // One filtered 2 x 2 comparison (task renderer 50: a finer cached map's
    // cheapest lookup).
    if (kernel == 1)
        return texture(cabShadowMap, vec3(c.xy, depth));
    if (kernel == 3) {
        vec2 uw = vec2(3.0 - 2.0*s, 1.0 + 2.0*s);
        vec2 u = vec2((2.0 - s)/uw.x - 1.0, s/uw.y + 1.0);
        vec2 vw = vec2(3.0 - 2.0*t, 1.0 + 2.0*t);
        vec2 v = vec2((2.0 - t)/vw.x - 1.0, t/vw.y + 1.0);
        for (int j = 0; j < 2; j++)
            for (int i = 0; i < 2; i++)
                sum += uw[i]*vw[j]*cabTap(base + vec2(u[i], v[j])*texel, c, depth, gradient, limit);
        return sum/16.0;
    }
    if (kernel == 5) {
        vec3 uw = vec3(4.0 - 3.0*s, 7.0, 1.0 + 3.0*s);
        vec3 u = vec3((3.0 - 2.0*s)/uw.x - 2.0, (3.0 + s)/uw.y, s/uw.z + 2.0);
        vec3 vw = vec3(4.0 - 3.0*t, 7.0, 1.0 + 3.0*t);
        vec3 v = vec3((3.0 - 2.0*t)/vw.x - 2.0, (3.0 + t)/vw.y, t/vw.z + 2.0);
        for (int j = 0; j < 3; j++)
            for (int i = 0; i < 3; i++)
                sum += uw[i]*vw[j]*cabTap(base + vec2(u[i], v[j])*texel, c, depth, gradient, limit);
        return sum/144.0;
    }
    vec4 uw = vec4(5.0*s - 6.0, 11.0*s - 28.0, -(11.0*s + 17.0), -(5.0*s + 1.0));
    vec4 u = vec4((4.0*s - 5.0)/uw.x - 3.0, (4.0*s - 16.0)/uw.y - 1.0, -(7.0*s + 5.0)/uw.z + 1.0, -s/uw.w + 3.0);
    vec4 vw = vec4(5.0*t - 6.0, 11.0*t - 28.0, -(11.0*t + 17.0), -(5.0*t + 1.0));
    vec4 v = vec4((4.0*t - 5.0)/vw.x - 3.0, (4.0*t - 16.0)/vw.y - 1.0, -(7.0*t + 5.0)/vw.z + 1.0, -t/vw.w + 3.0);
    for (int j = 0; j < 4; j++)
        for (int i = 0; i < 4; i++)
            sum += uw[i]*vw[j]*cabTap(base + vec2(u[i], v[j])*texel, c, depth, gradient, limit);
    return sum/2704.0;
}

// Where a map has the point: its map coordinates and depth, and how much the
// map counts there (1 inside, fading to 0 towards its edge; 0 outside it or
// its depth range, where it knows nothing: below its far plane every tap
// read as covered).
float enclosureShare(mat4 matrix, vec3 p, float fadeStart, float fadeEnd, out vec3 m) {
    vec4 clip = matrix * vec4(p, 1.0);
    m = clip.xyz / clip.w * 0.5 + 0.5;
    if (m.z <= 0.0 || m.z >= 1.0)
        return 0.0;
    return 1.0 - smoothstep(fadeStart, fadeEnd, max(abs(m.x - 0.5), abs(m.y - 0.5)));
}

// 0 open to 1 enclosed in one map: the share of 16 taps around the point
// with something more than 1.5-4 m above it. Only wide cover counts: a roof
// or the terrain over a tunnel covers all the taps (half at its edge), while
// thin things overhead (wires, lamp heads, gantries) cover a few, which lit
// the ground under them in the map's texels with lamps at night strength by
// day (user, 2026-10-12).
// The 16 texels come in 4 gathers (2 x 2 texels each, a filter step
// apart): a quarter of the fetches of 16 taps (5-7 ms at 4K).
float enclosureTaps(sampler2D map, vec3 m, float spacing) {
    float sum = 0.0;
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i) {
            vec4 top = textureGather(map, m.xy + (vec2(i, j) - 0.5) * 2.0 * spacing);
            sum += dot(smoothstep(vec4(1.5), vec4(4.0), (m.z - top) * skyEnclosureParams.y), vec4(1.0));
        }
    return smoothstep(0.3, 0.9, sum / 16.0);
}

// The same in the far map, coarse anyway: one gather.
float enclosureTapsCoarse(sampler2D map, vec3 m, float spacing) {
    vec4 top = textureGather(map, m.xy);
    float sum = dot(smoothstep(vec4(1.5), vec4(4.0), (m.z - top) * skyEnclosureParams.y), vec4(1.0));
    return smoothstep(0.3, 0.9, sum / 4.0);
}

// Cover 0.5-2 m and more over a point of a map (spacing: 2 texels), from
// the 4 texels around it weighted as the texture's filter weights a colour:
// along a roof's outline a smooth edge rather than its texels' squares,
// which close by showed as stepped blocks (the user, 2026-10-28).
float overFiltered(sampler2D map, vec3 m, float spacing) {
    vec4 top = textureGather(map, m.xy);
    vec4 over = smoothstep(vec4(0.5), vec4(2.0), (m.z - top) * skyEnclosureParams.y);
    vec2 f = fract(m.xy * (2.0 / spacing) - 0.5);
    return mix(mix(over.w, over.z, f.x), mix(over.x, over.y, f.x), f.y);
}

// How open the sky is around a point of a map (its openness map, RhiRenderer
// OpennessFragment): measured from the floor on the ground (r) where the
// point lies over it, from the lowest floor (a) a metre and more under it
// (b: that floor's height over the map's middle height, m; the point's from
// its depth, the middle's 0.5). On and over the ground the floor is the
// ground, whatever lies buried under it (an embankment shape at Prudnik
// darkened a platform roof's sunlit edge in its outline, the user
// 2026-10-28); in a tunnel, under a hill or a house on it, its own floor.
float pointOpenness(sampler2D openMap, vec3 m) {
    vec4 o = textureLod(openMap, m.xy, 0.0);
    float under = o.b - (0.5 - m.z) * skyEnclosureParams.y;
    return mix(o.r, o.a, smoothstep(0.5, 1.5, under));
}

// 0 open to 1 enclosed: the near map, fading into the far one towards its
// edge, the far one into open sky towards its own. The point is moved 2 m off
// walls first, past the eaves, so they do not count their own roof.
// shade: how deep under cover, for the sky's ambient light and the lamps:
// the enclosure less where open sky is near, so a tunnel darkens from its
// portals in and the arches of a viaduct, open at both sides, stay lighter
// (user, 2026-10-12).
float skyEnclosed(vec3 position, vec3 normal, out float shade) {
    shade = 0.0;
    if (skyEnclosureParams.x <= 0.0 || materialVegetation != 0)
        return 0.0;
    vec2 side = normal.xz;
    float sideLength = length(side);
    vec3 p = position;
    if (sideLength > 1e-3)
        p += vec3(side.x, 0.0, side.y) / sideLength * min(sideLength * 3.0, 1.0) * 2.0;
    vec3 m;
    float near = enclosureShare(skyEnclosureMatrix, p, 0.35, 0.48, m);
    float enclosed = 0.0;
    // The openness is a column's (its hollow, between its highest and
    // lowest surfaces): it darkens a point only with cover over the point
    // itself. On top of its own column (open ground, a platform) a point
    // took the openness of a hollow under it: an embankment shape under a
    // Prudnik platform made one, and the sun on the open platform beside
    // the roof's end dimmed in the map's blocks (the user, 2026-10-28).
    if (near > 0.0) {
        float e = enclosureTaps(skyEnclosureMap, m, skyEnclosureParams.z) * near;
        enclosed = e;
        float over = overFiltered(skyEnclosureMap, m, skyEnclosureParams.z);
        shade = skyEnclosureOpen.x > 0.0 ? e * over * (1.0 - pointOpenness(skyEnclosureOpenMap, m)) : e;
    }
    if (near < 1.0 && skyEnclosureFar.x > 0.0) {
        vec3 f;
        float far = enclosureShare(skyEnclosureFarMatrix, p, 0.4, 0.49, f);
        if (far > 0.0) {
            float e = enclosureTapsCoarse(skyEnclosureFarMap, f, skyEnclosureFar.y) * far * (1.0 - near);
            enclosed += e;
            float over = overFiltered(skyEnclosureFarMap, f, skyEnclosureFar.y);
            shade += skyEnclosureOpen.y > 0.0
                    ? e * over * (1.0 - pointOpenness(skyEnclosureFarOpenMap, f)) : e;
        }
    }
    return enclosed;
}

// Whether the maps have cover more than 0.5-2 m over a point (0-1): the
// near map, else the far one, else none.
float coverOver(vec3 q) {
    vec3 m;
    if (enclosureShare(skyEnclosureMatrix, q, 0.45, 0.48, m) > 0.5)
        return smoothstep(0.5, 2.0, (m.z - textureLod(skyEnclosureMap, m.xy, 0.0).r) * skyEnclosureParams.y);
    if (skyEnclosureFar.x > 0.0 && enclosureShare(skyEnclosureFarMatrix, q, 0.45, 0.49, m) > 0.5)
        return smoothstep(0.5, 2.0, (m.z - textureLod(skyEnclosureFarMap, m.xy, 0.0).r) * skyEnclosureParams.y);
    return 0.0;
}

// The sun past the covers the shadow maps miss (terrain casts no shadow;
// tunnel tubes, seen from inside, face the sun with their backs): where a
// point lies deep under cover (shade, from skyEnclosed), the points 3 and
// 12 m higher on its way to the sun are looked up; cover over either blocks
// the sun (deep in a tunnel), none lets it in. Weighted by shade, not the
// plain enclosure: under a viaduct, open at its sides, the sun passes the
// deck before it gets that high, and the shadow maps cast the deck's
// shadow (this drew a band under its footprint, user 2026-10-12). 1 in the
// open, with no lookups (user, 2026-10-12: a tunnel floor in the noon sun).
float enclosureSun(vec3 position, float shade, vec3 sunDirection) {
    if (shade <= 0.0)
        return 1.0;
    vec3 s = normalize(sunDirection);
    if (s.y < 0.05)
        return 1.0;
    float blocked = max(coverOver(position + s * (3.0 / s.y)), coverOver(position + s * (12.0 / s.y)));
    return 1.0 - blocked * shade;
}

float skyAmbient(float enclosed) {
    return mix(1.0, skyEnclosureParams.w, enclosed);
}

// Under cover the shade's light turns this far to the neutral ambient's
// colour, and down to this share of the sky's light (the user, 2026-10-28:
// less colour, some darkening).
const float UnderCoverColour = 0.5;
const float UnderCoverLight = 0.7;

// How far in under cover a point lies: 0 at the cover's edge to 1 4.5 m in,
// from the openness maps' distance to the cover's edge (g), filtered between
// their texels; only with cover over the point itself. The shade's colour
// and light change under a roof gradually from its edge, not at once (the
// user, 2026-10-28); under a narrow platform roof or an eave only part way.
// (8 points looked up here moved it in steps; without the cover over the
// point, open ground over a deep floor, a hollow with its neighbours as
// high, read as deep under cover.)
float underCover(vec3 position) {
    vec3 m;
    float near = enclosureShare(skyEnclosureMatrix, position, 0.35, 0.48, m);
    float around = 0.0, over = 0.0;
    if (near > 0.0 && skyEnclosureOpen.x > 0.0) {
        around = textureLod(skyEnclosureOpenMap, m.xy, 0.0).g * near;
        over = overFiltered(skyEnclosureMap, m, skyEnclosureParams.z) * near;
    }
    if (near < 1.0 && skyEnclosureFar.x > 0.0 && skyEnclosureOpen.y > 0.0) {
        vec3 f;
        float far = enclosureShare(skyEnclosureFarMatrix, position, 0.4, 0.49, f);
        if (far > 0.0) {
            float weight = far * (1.0 - near);
            around += textureLod(skyEnclosureFarOpenMap, f.xy, 0.0).g * weight;
            over += overFiltered(skyEnclosureFarMap, f, skyEnclosureFar.y) * weight;
        }
    }
    return smoothstep(0.0, 1.0, around) * over;
}

float lampScale(float enclosed) {
    return mix(localLightDay, 1.0, enclosed);
}
#endif

// A near or middle map's filter tap i: the point moved by the disc's
// offset, its depth along the receiver's plane.
vec3 cascadeTap(vec3 pos, float res, float bias, vec2 gradient, float limit, int i) {
    return vec3(pos.xy + poissonDisk[i]/res,
            pos.z - bias + receiverPlaneBias(gradient, poissonDisk[i]/res, limit));
}

#ifdef TSRE_RHI
// A near or middle map's 16 taps: the share in shadow in its static map
// (occludedStatic) and, lit where both are, with its dynamic map's taps at
// the same places (occluded; task 48), those only where dynamicTaps (its
// cells); vegetation's every fourth (task 37). The test stands outside the
// loops: an `if` round each dynamic tap in the one loop left the Deck
// fetching them all (task renderer 50).
void cascadeTaps(sampler2DShadow staticMap, sampler2DShadow dynamicMap, sampler2DShadow vegetationMap,
        bool dynamicTaps, vec3 pos, float res, float bias, vec2 gradient, float limit, float dynamicBias,
        float crown, out float occluded, out float occludedStatic, out float vegetation,
        out float vegetationDeep) {
    occluded = 0.0;
    occludedStatic = 0.0;
    vegetation = 0.0;
    vegetationDeep = 0.0;
#ifdef TSRE_SHADOW_CHEAP
    // The environment cube's programs: one filtered tap of each map at the
    // point (a 256 px face's texel is far wider than the filter).
    vec3 tap = vec3(pos.xy, pos.z - bias);
    float lit = texture(staticMap, tap);
    occludedStatic = 1.0 - lit;
    occluded = occludedStatic;
    if (dynamicTaps)
        occluded = 1.0 - lit*texture(dynamicMap, vec3(tap.xy, tap.z - dynamicBias));
    if (vegetationShadowsOn != 0) {
        vegetation = 1.0 - texture(vegetationMap, tap);
        if (materialVegetation != 0 && vegetation > 0.0)
            vegetationDeep = 1.0 - texture(vegetationMap, vec3(tap.xy, tap.z - crown));
    }
#else
    if (dynamicTaps) {
        for (int i = 0; i < 16; i++) {
            vec3 tap = cascadeTap(pos, res, bias, gradient, limit, i);
            float lit = texture(staticMap, tap);
            occludedStatic += (1.0 - lit)/16.0;
            occluded += (1.0 - lit*texture(dynamicMap, vec3(tap.xy, tap.z - dynamicBias)))/16.0;
        }
    } else {
        for (int i = 0; i < 16; i++)
            occludedStatic += (1.0 - texture(staticMap, cascadeTap(pos, res, bias, gradient, limit, i)))/16.0;
        occluded = occludedStatic;
    }
    if (vegetationShadowsOn != 0) {
        for (int i = 0; i < 16; i += 4) {
            vec3 tap = cascadeTap(pos, res, bias, gradient, limit, i);
            float leaves = 1.0 - texture(vegetationMap, tap);
            vegetation += leaves/4.0;
            if (materialVegetation != 0 && (i & 7) == 0 && leaves > 0.0)
                vegetationDeep += (1.0 - texture(vegetationMap, vec3(tap.xy, tap.z - crown)))/2.0;
        }
    }
#endif
}
#endif

float shadowedVisibility(float cosTheta) {
    float visibility = (1.0-enableNormals) + cosTheta*enableNormals;
    // The shadow's contrast: the near and mid maps' sum reaches 1.6, the far
    // one's 0.8, so a filter partly in shadow is dark through: the shadow
    // maps stand in for occlusion. PBR too (it averaged the samples, a 50%
    // occluded filter keeping 50% of the sun: thin casters such as rails
    // threw half the shadow of the rest; the user, 2026-10-27); vegetation
    // has its own share below (task 37).
    float shadowIntensity = 0.1;
    float farShadowIntensity = 0.4;
    // Constant bias of surfaces without normals, scaled per map below.
    float bias = 0.0025;

    vec4 shadowPos2 = shadowPos*0.5+0.5;
    vec4 shadow2Pos2 = shadow2Pos*0.5+0.5;
    float camdist = length(shadowPos.xyz);
    camdist = clamp(camdist, 0, 1.0);
    float camdist2 = length(shadow2Pos.xyz);
    camdist2 = clamp(camdist2, 0, 1.0);
    vec4 shadow0Pos2 = shadow0Pos*0.5+0.5;
    float t0 = 1.0 - floor(clamp(length(shadow0Pos.xyz), 0, 1.0));
#ifdef TSRE_SHADOW_CHEAP
    // The cube's programs from the middle map on (task renderer 50): the
    // near map's texels are far finer than a face's, and its lookups missed
    // the cache most (the whole cube 0.7 to 1.1 ms less at a 2048 near map,
    // 1.1 to 2.5 at 4096; the view's images the same).
    t0 = 0.0;
#endif
    float shadow0Res = shadow1Res*shadowMapScale.x;
    float shadowMidRes = shadow1Res*shadowMapScale.y;
    // Without normals keep the tuned bias.
    float bias0 = mix(bias*shadowMapScale.z, shadowDepthBias.x, enableNormals);
    float biasMid = mix(bias*shadowMapScale.w, shadowDepthBias.y, enableNormals);
    float tMid = 1.0 - floor(camdist);
    float t = tMid*(1.0 - t0);
    float t2 = 1.0 - floor(camdist2);

    float shadowsEnabled2 = shadowsEnabled;
    float bias2 = shadow2Bias;
    // Derivatives need all fragments of a quad, so take them before branching.
    vec2 gradient0 = receiverPlaneGradient(shadow0Pos2.xyz);
    vec2 gradientMid = receiverPlaneGradient(shadowPos2.xyz);
#ifdef TSRE_RHI
    vec3 cab = cabShadowPos.xyz*0.5+0.5;
    vec2 gradientCab = receiverPlaneGradient(cab);
    // The dynamic maps' taps where they hold something; not at all inside
    // a cached cab's or car's box once faded in (the static maps' share
    // and its own map make it there: task renderer 50). Each map's cell
    // tested in its own branch, for the map in use only (0.5 ms less in
    // the ET22 cab's view, up to 1.7 at Prudnik's freight station).
    vec2 cabEdge = abs(cab.xy - 0.5)*2.0;
    bool cabWhole = cabShadowWorld.x > 0.5 && cabShadowParams.x >= 1.0 && max(cabEdge.x, cabEdge.y) <= 0.85
            && cab.z >= 0.0 && cab.z <= 1.0;
#endif
    // Up to a slope of about 70 degrees across the filter.
    float limit0 = 3.0*shadowDepthBias.x;
    float limitMid = 3.0*shadowDepthBias.y;
#ifdef TSRE_RHI
    // The dynamic maps' extra bias (task 48): a tap of the static map and
    // one of the dynamic map at the same place, lit where both are.
    float dynamic0 = bias0*(dynamicShadowBias.x - 1.0);
    float dynamicMid = biasMid*(dynamicShadowBias.y - 1.0);
    float dynamic2 = bias2*(dynamicShadowBias.z - 1.0);
#endif
    // The share of the filter's taps in shadow, in the main maps and in
    // vegetation's at the same places (task 37; every fourth tap, soft
    // anyway), then the weight and contrast of the map the fragment uses.
    // One map per fragment: the weights are 0 or 1.
    float occluded = 0.0;
#ifdef TSRE_RHI
    // The static maps' share alone: the world inside the cab's or car's box
    // while its map holds the train (task renderer 50).
    float occludedStatic = 0.0;
#endif
    float vegetation = 0.0;
    float vegetationDeep = 0.0;
    float weight = 0.0;
    float contrast = 0.0;
    // The dynamic maps' taps in loops of their own, chosen outside them
    // (cascadeTaps).
    if (t0 > 0.0) {
#ifdef TSRE_RHI
        bool dynamic0Taps = !cabWhole && dynamicCell(0, shadow0Pos2.xy);
        cascadeTaps(shadow0, dynamicShadow0, vegetationShadow0, dynamic0Taps, shadow0Pos2.xyz, shadow0Res,
                bias0, gradient0, limit0, dynamic0, vegetationCrown.x, occluded, occludedStatic, vegetation,
                vegetationDeep);
#else
        for (int i = 0; i < 16; i++)
            occluded += (1.0 - texture(shadow0, cascadeTap(shadow0Pos2.xyz, shadow0Res, bias0, gradient0, limit0, i)))/16.0;
#endif
        weight = t0;
        contrast = 16.0*shadowIntensity;
    } else if (t > 0.0) {
#ifdef TSRE_RHI
        bool dynamicMidTaps = !cabWhole && dynamicCell(1, shadowPos2.xy);
        cascadeTaps(shadow1, dynamicShadow1, vegetationShadow1, dynamicMidTaps, shadowPos2.xyz, shadowMidRes,
                biasMid, gradientMid, limitMid, dynamicMid, vegetationCrown.y, occluded, occludedStatic,
                vegetation, vegetationDeep);
#else
        for (int i = 0; i < 16; i++)
            occluded += (1.0 - texture(shadow1, cascadeTap(shadowPos2.xyz, shadowMidRes, biasMid, gradientMid, limitMid, i)))/16.0;
#endif
        weight = t;
        contrast = 16.0*shadowIntensity;
    } else {
#ifdef TSRE_RHI
        bool dynamic2Taps = !cabWhole && dynamicCell(2, shadow2Pos2.xy);
#endif
#if defined(TSRE_RHI) && defined(TSRE_SHADOW_CHEAP)
        // The cube's programs: one tap of each map at the point.
        vec3 tap = vec3(shadow2Pos2.xy, shadow2Pos2.z - bias2);
        float lit = texture(shadow2, tap);
        occludedStatic = 1.0 - lit;
        occluded = occludedStatic;
        if (dynamic2Taps)
            occluded = 1.0 - lit*texture(dynamicShadow2, vec3(tap.xy, tap.z - dynamic2));
        if (vegetationShadowsOn != 0) {
            vegetation = 1.0 - texture(vegetationShadow2, tap);
            if (materialVegetation != 0 && vegetation > 0.0)
                vegetationDeep = 1.0 - texture(vegetationShadow2, vec3(tap.xy, tap.z - vegetationCrown.z));
        }
#elif defined(TSRE_RHI)
        if (dynamic2Taps) {
            for (int i = 0; i < 2; i++) {
                vec3 tap = vec3(shadow2Pos2.xy + poissonDisk[i]/shadow2Res, shadow2Pos2.z - bias2);
                float lit = texture(shadow2, tap);
                occludedStatic += (1.0 - lit)/2.0;
                occluded += (1.0 - lit*texture(dynamicShadow2, vec3(tap.xy, tap.z - dynamic2)))/2.0;
            }
        } else {
            for (int i = 0; i < 2; i++)
                occludedStatic += (1.0 - texture(shadow2, vec3(shadow2Pos2.xy + poissonDisk[i]/shadow2Res,
                        shadow2Pos2.z - bias2)))/2.0;
            occluded = occludedStatic;
        }
        if (vegetationShadowsOn != 0) {
            for (int i = 0; i < 2; i++) {
                vec3 tap = vec3(shadow2Pos2.xy + poissonDisk[i]/shadow2Res, shadow2Pos2.z - bias2);
                float leaves = 1.0 - texture(vegetationShadow2, tap);
                vegetation += leaves/2.0;
                if (materialVegetation != 0 && leaves > 0.0)
                    vegetationDeep += (1.0 - texture(vegetationShadow2,
                            vec3(tap.xy, tap.z - vegetationCrown.z)))/2.0;
            }
        }
#else
        for (int i = 0; i < 2; i++)
            occluded += (1.0 - texture(shadow2, vec3(shadow2Pos2.xy + poissonDisk[i]/shadow2Res,
                    shadow2Pos2.z - bias2)))/2.0;
#endif
        weight = (1.0 - tMid)*t2;
        contrast = 2.0*farShadowIntensity;
    }
#ifdef TSRE_RHI
    // The world alone (the static maps), for the cab's or car's box below.
    float visibilityWorld = visibility;
    if (materialVegetation != 0) {
        // Vegetation itself takes vegetation's maps as light passing its own
        // crown and its neighbours', whichever way a leaf faces: behind
        // leaves up to the crown depth towards the sun (the crown's lit rim)
        // it loses the rim's share of the sun, behind more the deep one. As
        // a share of the occluders it went through the contrast above and,
        // in the PBR shading, the division by N.L: half came out as nearly
        // all (bbb's oaks at 17:00, the crowns' linear green: 0.027 at a
        // half, 0.021 at the whole, 0.078 with none; 2026-11-19). One share
        // for every depth lit the crowns but flat from beneath (0.5: the
        // leaves' bright tenth 4 times the dark one, from 41).
        float deep = min(vegetationDeep, vegetation);
        float lost = vegetationCrown.w*(vegetation - deep) + vegetationSelfShadow*deep;
        visibility -= shadowsEnabled2*weight*contrast*occluded;
        visibility = max(visibility, 0.0)*(1.0 - shadowsEnabled2*weight*lost);
        visibilityWorld -= shadowsEnabled2*weight*contrast*occludedStatic;
        visibilityWorld = max(visibilityWorld, 0.0)*(1.0 - shadowsEnabled2*weight*lost);
    } else
#endif
    {
        float shaded = occluded + vegetation - occluded*vegetation;
        visibility -= shadowsEnabled2*weight*contrast*shaded;
#ifdef TSRE_RHI
        float shadedWorld = occludedStatic + vegetation - occludedStatic*vegetation;
        visibilityWorld -= shadowsEnabled2*weight*contrast*shadedWorld;
#endif
    }
#ifdef TSRE_RHI
    // In the cab's map's box: its lookup instead (everything in the column
    // towards the sun is drawn in it), faded in at the box's sides and as
    // the map starts, with the near map's contrast.
    if (cabShadowParams.x > 0.0) {
        vec2 edge = abs(cab.xy - 0.5)*2.0;
        float inside = (1.0 - smoothstep(0.85, 1.0, max(edge.x, edge.y)))
                * step(0.0, cab.z) * step(cab.z, 1.0);
        if (inside > 0.0) {
            float cabBias = cabShadowParams.z;
            float occludedCab = 0.0;
#ifdef TSRE_SHADOW_CHEAP
            // The cube's programs: one filtered tap.
            occludedCab = 1.0 - texture(cabShadowMap, vec3(cab.xy, cab.z - cabBias));
#else
            if (cabShadowFilter.x > 0.5) {
                occludedCab = 1.0 - cabTentLit(cab, cab.z - cabBias, gradientCab, 3.0*cabBias);
            } else {
                for (int i = 0; i < 16; i++) {
                    vec2 offset = poissonDisk[i]*cabShadowParams.w
                            *vec2(1.0, cabShadowFilter.w > 0.0 ? cabShadowFilter.w/cabShadowFilter.y : 1.0);
                    vec3 tap = vec3(cab.xy + offset, cab.z - cabBias
                            + cabShadowFilter.z*receiverPlaneBias(gradientCab, offset, 3.0*cabBias));
                    occludedCab += (1.0 - texture(cabShadowMap, tap))/16.0;
                }
            }
#endif
            // Trains passing through the column (task renderer 50): four
            // filtered taps of their small map (half the texels across, so
            // twice the bias), a texel apart, while one passes.
            if (cabShadowWorld.y > 0.5) {
#ifdef TSRE_SHADOW_CHEAP
                float occludedPassing = 1.0 - texture(cabPassingMap, vec3(cab.xy, cab.z - 2.0*cabBias));
#else
                float occludedPassing = 0.0;
                for (int i = 0; i < 4; i++) {
                    vec2 offset = vec2(i == 1 || i == 3 ? 1.0 : -1.0, i >= 2 ? 1.0 : -1.0)*cabShadowWorld.zw;
                    occludedPassing += (1.0 - texture(cabPassingMap, vec3(cab.xy + offset, cab.z - 2.0*cabBias)))/4.0;
                }
#endif
                occludedCab = occludedCab + occludedPassing - occludedCab*occludedPassing;
            }
            float cabVisibility = (1.0-enableNormals) + cosTheta*enableNormals
                    - shadowsEnabled2*16.0*shadowIntensity*occludedCab;
            // The map holding the train alone: the world's shadows from the
            // static maps (the dynamic ones hold the train's coarse copy).
            if (cabShadowWorld.x > 0.5)
                cabVisibility = min(cabVisibility, visibilityWorld);
            visibility = mix(visibility, cabVisibility, inside*cabShadowParams.x);
        }
    }
#endif
    return visibility;
}
