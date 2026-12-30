// Shared by every compute stage. Struct layouts mirror engine/SceneManager.hpp byte for byte.
layout(local_size_x = 8, local_size_y = 8) in;

layout(push_constant) uniform PushConstants {
    uint imageWidth, imageHeight, tileOffsetX, tileOffsetY;
    uint sampleIndex, maxBounces, rngSeed, resetAccum;
} pc;

struct Primitive {
    vec4 positionRadius;
    vec4 colorRough;
    int type, boolOp, materialId, pad;
};

layout(set = 0, binding = 0, rgba32f) uniform highp image2D accumImage;
layout(set = 0, binding = 1, rgba8) uniform writeonly highp image2D displayImage;
// The w lanes carry scalars so the block stays at six vec4s.
layout(set = 0, binding = 2, std140) uniform CameraUBO {
    vec4 origin;     // w: terrain amplitude
    vec4 lowerLeft;  // direction from origin; w: haze density
    vec4 horizontal; // w: cloud cover 0..1
    vec4 vertical;   // w: wave phase, negative when water is off
    vec4 sunDir;     // w: exposure
    vec4 sunColor;   // w: primitive count
} cam;
layout(set = 0, binding = 3, std430) readonly buffer Primitives { Primitive prims[]; };
layout(set = 0, binding = 4) uniform highp sampler2D heightMap;

const float PI = 3.14159265;
const float TERRAIN_HALF = 10.0; // kTerrainHalf
const float SEA_LEVEL = 0.25;    // kSeaLevel, in height map units
const float INF = 1e9;

// ---- PCG random numbers ----
uint rngState;
uint pcg(uint v) {
    uint s = v * 747796405u + 2891336453u;
    uint w = ((s >> ((s >> 28u) + 4u)) ^ s) * 277803737u;
    return (w >> 22u) ^ w;
}
float rand01() {
    rngState = pcg(rngState);
    return float(rngState >> 8u) * (1.0 / 16777216.0);
}

// ---- Value noise ----
float hash3(ivec3 p) {
    uvec3 u = uvec3(p);
    return float(pcg(u.x + pcg(u.y + pcg(u.z))) >> 8u) * (1.0 / 16777216.0);
}
float noise3(vec3 p) {
    ivec3 i = ivec3(floor(p));
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(mix(hash3(i), hash3(i + ivec3(1,0,0)), f.x),
                   mix(hash3(i + ivec3(0,1,0)), hash3(i + ivec3(1,1,0)), f.x), f.y),
               mix(mix(hash3(i + ivec3(0,0,1)), hash3(i + ivec3(1,0,1)), f.x),
                   mix(hash3(i + ivec3(0,1,1)), hash3(i + ivec3(1,1,1)), f.x), f.y), f.z);
}
float fbm(vec3 p, int octaves) {
    float a = 0.5, s = 0.0;
    for (int i = 0; i < octaves; i++) { s += a * noise3(p); p = p * 2.03 + 17.1; a *= 0.5; }
    return s;
}

// ---- Ray helpers ----
float rayPlaneY(vec3 ro, vec3 rd, float y) {
    if (abs(rd.y) < 1e-6) return INF;
    float t = (y - ro.y) / rd.y;
    return t > 1e-3 ? t : INF;
}
bool rayBox(vec3 ro, vec3 rd, vec3 lo, vec3 hi, out float t0, out float t1) {
    vec3 inv = 1.0 / (mix(vec3(-1.0), vec3(1.0), greaterThanEqual(rd, vec3(0.0))) * max(abs(rd), vec3(1e-7)));
    vec3 a = (lo - ro) * inv, b = (hi - ro) * inv;
    vec3 mn = min(a, b), mx = max(a, b);
    t0 = max(max(mn.x, mn.y), max(mn.z, 0.0));
    t1 = min(mx.x, min(mx.y, mx.z));
    return t1 > t0;
}
bool raySphere(vec3 ro, vec3 rd, vec3 c, float r, out float t0, out float t1) {
    vec3 o = ro - c;
    float b = dot(o, rd), d = b * b - dot(o, o) + r * r;
    if (d < 0.0) return false;
    d = sqrt(d);
    t0 = max(-b - d, 0.0); t1 = -b + d;
    return t1 > 0.0;
}

// ---- Primitive library ----
float primitiveDistance(Primitive q, vec3 p) {
    float r = q.positionRadius.w;
    p -= q.positionRadius.xyz;
    if (q.type == 0) return length(p) - r;
    if (q.type == 1) {
        vec3 d = abs(p) - vec3(0.8 * r);
        return length(max(d, 0.0)) + min(max(d.x, max(d.y, d.z)), 0.0);
    }
    if (q.type == 2) { // cone: base radius r, height 2r, apex up
        vec2 k = vec2(length(p.xz), p.y);
        vec2 k1 = vec2(0.0, r), k2 = vec2(-r, 2.0 * r);
        vec2 ca = vec2(k.x - min(k.x, k.y < 0.0 ? r : 0.0), abs(k.y) - r);
        vec2 cb = k - k1 + k2 * clamp(dot(k1 - k, k2) / dot(k2, k2), 0.0, 1.0);
        float s = (cb.x < 0.0 && ca.y < 0.0) ? -1.0 : 1.0;
        return s * sqrt(min(dot(ca, ca), dot(cb, cb)));
    }
    return length(vec2(length(p.xz) - r, p.y)) - 0.35 * r; // torus
}
