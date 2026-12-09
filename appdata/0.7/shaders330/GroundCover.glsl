// Ground cover (task terrain ground-cover, variant D), the vertex shader's
// part (TSRE_COVER). A draw holds one clump mesh at one level of detail and
// a list of cells of one tile; its instances are the places of a shared
// pattern (the same in every cell, turned and mirrored by each cell's hash),
// a cell's after another's. Each place is accepted or rejected here from
// the tile's material map (the four nearest texels, as the terrain shader
// blends them), the layer's patches, the ground's slope, the clearance from
// track and roads, the draw's distance band and the thinning with distance;
// an accepted one stands on the tile's heights, turned, sized and leaning
// by a hash of its place. coverModelView (Instancing.glsl) is the tile's
// model-view.
//
// coverValues:
//  0: the camera in the tile (x, y, z), the cell's size (m)
//  1: places a cell (this shape), its first pattern row, the pattern's
//     width, the shape's height (m)
//  2: scale min, max, align (0 upright, 1 square on the ground), lean (rad)
//  3: sink (share of the height), cos of the steepest slope, cos of the
//     gentlest, the patches' amount
//  4: the band's near and far distance, full density to, thinned to none at
//  5: patch lattice cells a tile, their size (m), the layer's seed, the
//     material map's side
//  6: the material's local ids in this tile (-1 none)
//  7: the tile's x and z, its height samples a side, their spacing (m)
//  8: clearance (m), mirrored places (1: yes), turned places (1: yes)
//  9: the ground's colour (gamma), how far far clumps take it on (0 to 1)
//
// Thinning (GroundCover::keepShare and clumpSize the same): the share kept
// falls as the square of the distance past the full distance, times a
// straight fall to none at the end; a clump shrinks over the last quarter
// of the way to where its rank is cut. Far clumps take on the ground's
// colour and its normal (coverShade's w; the fragment shader, after a
// back face's flip).
//
// TSRE_COVER_BAKED (variant C): the mesh holds a cell's clumps, each vertex
// its place in the cell (aTextureCoord1) and its rank and random number
// (alpha: whole 1024ths the rank, the fraction the random number); the
// instances are the cells; the material was decided when the mesh was made,
// the patches here.
//
// TSRE_COVER_RECORDS (variant B): the clumps were placed on the CPU (only
// those kept, on the ground, clear of track, on their slope); their
// matrices (four RGBA32F texels a clump: three columns with the position,
// then the rank) lie in coverPattern, a cell's in a run. coverCells: the
// draw's runs (first clump, clumps, instances before it); an instance finds
// its run, its clump, and is rejected only by the distance band and the
// thinning.
uniform vec4 coverValues[10];
uniform vec4 coverCells[128];
uniform sampler2D coverPattern;
uniform sampler2D coverHeights;
uniform sampler2D coverMap;
uniform sampler2D coverClearance;

uint coverHash(uint value) {
    value ^= value >> 16; value *= 0x7feb352du;
    value ^= value >> 15; value *= 0x846ca68bu;
    return value ^ (value >> 16);
}

float coverRandom(inout uint state) {
    state = coverHash(state + 0x9e3779b9u);
    return float(state >> 8) / 16777216.0;
}

float coverHeight(ivec2 at) {
    int last = int(coverValues[7].z);
    return texelFetch(coverHeights, clamp(at, ivec2(0), ivec2(last)), 0).r;
}

// The ground's height and normal at a place (metres from the tile's
// corner), as Terrain::getHeight interpolates its samples.
float coverGround(vec2 local, out vec3 groundNormal) {
    float spacing = coverValues[7].w;
    int samples = int(coverValues[7].z);
    vec2 p = clamp(local, vec2(0.0), vec2(2048.0));
    ivec2 s = clamp(ivec2(floor(p / spacing)), ivec2(0), ivec2(samples - 1));
    vec2 t = (p - vec2(s) * spacing) / spacing;
    float h00 = coverHeight(s), h10 = coverHeight(s + ivec2(1, 0));
    float h01 = coverHeight(s + ivec2(0, 1)), h11 = coverHeight(s + ivec2(1, 1));
    float dx = ((h10 - h00) * (1.0 - t.y) + (h11 - h01) * t.y) / spacing;
    float dz = ((h01 - h00) * (1.0 - t.x) + (h11 - h10) * t.x) / spacing;
    groundNormal = normalize(vec3(-dx, 1.0, -dz));
    return mix(mix(h00, h10, t.x), mix(h01, h11, t.x), t.y);
}

bool coverIsMaterial(ivec2 texel) {
    int side = int(coverValues[5].w);
    int id = int(texelFetch(coverMap, clamp(texel, ivec2(0), ivec2(side - 1)), 0).r * 255.0 + 0.5);
    vec4 ids = coverValues[6];
    return float(id) == ids.x || float(id) == ids.y || float(id) == ids.z || float(id) == ids.w;
}

// The material's weight at a place: the bilinear weights of the four
// nearest map texels that carry it.
float coverMaterialWeight(vec2 local) {
    float side = coverValues[5].w;
    vec2 m = local / 2048.0 * side - vec2(0.5);
    ivec2 i = ivec2(floor(m));
    vec2 t = m - vec2(i);
    float w = 0.0;
    if (coverIsMaterial(i)) w += (1.0 - t.x) * (1.0 - t.y);
    if (coverIsMaterial(i + ivec2(1, 0))) w += t.x * (1.0 - t.y);
    if (coverIsMaterial(i + ivec2(0, 1))) w += (1.0 - t.x) * t.y;
    if (coverIsMaterial(i + ivec2(1, 1))) w += t.x * t.y;
    return w;
}

// Smooth value noise (0 to 1) on the layer's patch lattice, continuous
// across tiles: lattice cells are counted from the world's origin in whole
// tiles, so no float holds a world coordinate.
float coverPatchNoise(vec2 local, uint seed) {
    float cellsPerTile = coverValues[5].x;
    vec2 g = local / coverValues[5].y;
    vec2 f = floor(g);
    vec2 t = g - f;
    t = t * t * (3.0 - 2.0 * t);
    ivec2 base = ivec2(int(coverValues[7].x) * int(cellsPerTile), int(coverValues[7].y) * int(cellsPerTile))
            + ivec2(f);
    float c[4];
    for (int k = 0; k < 4; ++k) {
        ivec2 at = base + ivec2(k & 1, k >> 1);
        uint h = coverHash(uint(at.x) * 0x8da6b343u ^ uint(at.y) * 0xd8163841u ^ seed);
        c[k] = float(h >> 8) / 16777216.0;
    }
    return mix(mix(c[0], c[1], t.x), mix(c[2], c[3], t.x), t.y);
}

// The share of the layer's clumps kept at a distance.
float coverKeep(float distance) {
    float full = coverValues[4].z, end = coverValues[4].w;
    if (distance <= full)
        return 1.0;
    if (distance >= end)
        return 0.0;
    float t = (distance - full) / max(end - full, 1e-3);
    float r = full > 0.0 ? full / distance : 1.0;
    return r * r * (1.0 - t);
}

// A clump's size by its rank: 0 thinned out.
float coverSize(float rank, float distance) {
    float keep = coverKeep(distance);
    if (rank >= keep)
        return 0.0;
    float ahead = coverKeep(distance * 1.25);
    if (rank < ahead)
        return 1.0;
    return clamp((keep - rank) / max(keep - ahead, 1e-6), 0.0, 1.0);
}

// How far a clump goes to the ground's colour and shading: none to the full
// distance, the layer's share from half way to the end.
float coverFar(float distance) {
    float full = coverValues[4].z, end = coverValues[4].w;
    float t = clamp((distance - full) / max(0.5 * (end - full), 1e-3), 0.0, 1.0);
    return coverValues[9].w * t * t * (3.0 - 2.0 * t);
}

// This instance's place: false when rejected. model takes the shape's
// space to the tile's; normals turn with its rotation (unscaled). shade:
// the ground's normal under it (the tile's space) and coverFar.
bool coverPlace(out mat4 model, out mat3 rotation, out vec4 shade) {
    model = mat4(1.0);
    rotation = mat3(1.0);
    shade = vec4(0.0, 1.0, 0.0, 0.0);
#ifdef TSRE_COVER_RECORDS
    {
        // The run holding this instance (binary search on instances before).
        int instance = gl_InstanceID;
        int low = 0, high = int(coverValues[1].x) - 1;
        while (low < high) {
            int middle = (low + high + 1) / 2;
            if (int(coverCells[middle].z) <= instance) low = middle;
            else high = middle - 1;
        }
        int clump = int(coverCells[low].x) + instance - int(coverCells[low].z);
        int width = int(coverValues[1].z);
        int texel = clump * 4;
        vec4 c0 = texelFetch(coverPattern, ivec2(texel % width, texel / width), 0);
        vec4 c1 = texelFetch(coverPattern, ivec2((texel + 1) % width, (texel + 1) / width), 0);
        vec4 c2 = texelFetch(coverPattern, ivec2((texel + 2) % width, (texel + 2) / width), 0);
        vec4 c3 = texelFetch(coverPattern, ivec2((texel + 3) % width, (texel + 3) / width), 0);
        vec3 position = vec3(c0.w, c1.w, c2.w);
        vec2 toCamera = position.xz - coverValues[0].xz;
        float distance = length(toCamera);
        if (distance < coverValues[4].x || distance >= coverValues[4].y)
            return false;
        float shrink = coverSize(c3.x, distance);
        if (shrink <= 0.0)
            return false;
        model = mat4(vec4(c0.xyz * shrink, 0.0), vec4(c1.xyz * shrink, 0.0), vec4(c2.xyz * shrink, 0.0),
                     vec4(position, 1.0));
        rotation = mat3(normalize(c0.xyz), normalize(c1.xyz), normalize(c2.xyz));
        // The clump's up as the ground's (placed on the CPU).
        shade = vec4(normalize(c1.xyz), coverFar(distance));
        return true;
    }
#endif
#ifdef TSRE_COVER_BAKED
    vec4 cell = coverCells[gl_InstanceID];
    float coded = alpha * 1024.0;
    vec4 entry = vec4(aTextureCoord1, floor(coded) / 1024.0, fract(coded));
    int place = int(floor(coded)) * 7919 + int(aTextureCoord1.x * 131.0) * 31 + int(aTextureCoord1.y * 131.0);
#else
    int places = int(coverValues[1].x);
    int instance = gl_InstanceID;
    int cellIndex = instance / max(places, 1);
    int place = instance - cellIndex * places;
    vec4 cell = coverCells[cellIndex];
    // The pattern's place: x, z in the cell, rank, a random number.
    int width = int(coverValues[1].z);
    int row = int(coverValues[1].y) + place / width;
    vec4 entry = texelFetch(coverPattern, ivec2(place - (place / width) * width, row), 0);
#endif
    // The cell's turn (and mirror) of the pattern, from its place.
    uint seed = uint(coverValues[5].z);
    uint cellKey = coverHash(uint(int(coverValues[7].x)) * 0x27d4eb2du ^ coverHash(uint(int(coverValues[7].y))
            + 0x165667b1u) ^ (uint(cell.z) << 16u) ^ uint(cell.w) ^ seed);
    float size = coverValues[0].w;
    vec2 p = entry.xy - vec2(0.5 * size);
    uint turn = coverValues[8].z > 0.5 ? cellKey & 3u : 0u;
    if (turn == 1u) p = vec2(-p.y, p.x);
    else if (turn == 2u) p = -p;
    else if (turn == 3u) p = vec2(p.y, -p.x);
    if (coverValues[8].y > 0.5 && coverValues[8].z > 0.5 && (cellKey & 4u) != 0u) p.x = -p.x;
    vec2 local = cell.xy + p + vec2(0.5 * size);
    // Its own random numbers: the place's and the cell's.
    uint state = coverHash(cellKey ^ (uint(place) * 0x9e3779b9u));
    float accept = fract(entry.w + coverRandom(state));
    // The pattern's own rank (its lists are by rank): a far cell draws only
    // its first places.
    float rank = entry.z;
    float yaw = coverRandom(state) * 6.2831853;
    float scale = mix(coverValues[2].x, coverValues[2].y, coverRandom(state));
    float leanTurn = coverRandom(state) * 6.2831853;
    float lean = coverRandom(state) * coverValues[2].w;
    // Distance: this draw's band, then the thinning.
    vec2 toCamera = local - 1024.0 - coverValues[0].xz;
    float distance = length(toCamera);
    if (distance < coverValues[4].x || distance >= coverValues[4].y)
        return false;
    float shrink = coverSize(rank, distance);
    if (shrink <= 0.0)
        return false;
    // The painted material (variant C: in the mesh), with the layer's
    // patches.
#ifdef TSRE_COVER_BAKED
    float weight = 1.0;
#else
    float weight = coverMaterialWeight(local);
#endif
    float amount = coverValues[3].w;
    float factor = 1.0;
    if (amount > 0.0)
        factor = 1.0 + amount * (2.0 * coverPatchNoise(local, seed) - 1.0);
    if (accept >= weight * factor / (1.0 + amount))
        return false;
    // Clear of track and roads.
    if (coverValues[8].x > 0.0
            && texelFetch(coverClearance, clamp(ivec2(floor(local)), ivec2(0), ivec2(2047)), 0).r * 25.5
                < coverValues[8].x)
        return false;
    vec3 groundNormal;
    float ground = coverGround(local, groundNormal);
    if (groundNormal.y > coverValues[3].z || groundNormal.y < coverValues[3].y)
        return false;
    // Upright to square on the ground, then leaning, then turned.
    float align = coverValues[2].z;
    vec3 up = vec3(groundNormal.x * align, 1.0 + (groundNormal.y - 1.0) * align, groundNormal.z * align);
    up += vec3(cos(leanTurn), 0.0, sin(leanTurn)) * sin(lean);
    up = normalize(up);
    float cy = cos(yaw), sy = sin(yaw);
    mat3 turned = mat3(vec3(cy, 0.0, -sy), vec3(0.0, 1.0, 0.0), vec3(sy, 0.0, cy));
    mat3 tilt = mat3(1.0);
    vec3 k = vec3(up.z, 0.0, -up.x);
    float sine = length(k);
    if (sine > 1e-6) {
        k /= sine;
        float cosine = up.y;
        mat3 skew = mat3(vec3(0.0, k.z, -k.y), vec3(-k.z, 0.0, k.x), vec3(k.y, -k.x, 0.0));
        tilt = mat3(cosine) + sine * skew + (1.0 - cosine) * outerProduct(k, k);
    }
    rotation = tilt * turned;
    mat3 scaled = rotation * (scale * shrink);
    float sink = coverValues[3].x * coverValues[1].w * scale * shrink;
    shade = vec4(groundNormal, coverFar(distance));
    model = mat4(vec4(scaled[0], 0.0), vec4(scaled[1], 0.0), vec4(scaled[2], 0.0),
                 vec4(local.x - 1024.0, ground - sink, local.y - 1024.0, 1.0));
    return true;
}
