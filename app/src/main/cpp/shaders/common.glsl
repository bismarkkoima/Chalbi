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
    vec4 detail;
};

layout(set = 0, binding = 0, rgba32f) uniform highp image2D accumImage;
layout(set = 0, binding = 1, rgba8) uniform writeonly highp image2D displayImage;
// The w lanes carry scalars so the block stays at seven vec4s.
layout(set = 0, binding = 2, std140) uniform CameraUBO {
    vec4 origin;     // w: terrain amplitude
    vec4 lowerLeft;  // direction from origin; w: haze density
    vec4 horizontal; // w: cloud cover 0..1
    vec4 vertical;   // w: wave phase, negative when water is off
    vec4 sunDir;     // w: exposure
    vec4 sunColor;   // w: primitive count
    vec4 look;       // x: endless orange dunes, y: dust density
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

const int TYPE_WORM = 4, TYPE_WALKER = 5, TYPE_ROCK = 6;
vec2 turned(vec2 xz, float a) { float c = cos(a), s = sin(a); return vec2(c * xz.x - s * xz.y, s * xz.x + c * xz.y); }

// ---- Giant desert worm. Unit neck radius; rises from its origin and arcs over to face +z ----
const float WB = 1.32, WY = 0.02, WL = 1.32 * 1.5708 + 0.55;
bool coarse = false; // shadow and bounce rays skip fine detail
int wormPart;        // 0 skin, 1 gullet, 2 tooth
vec3 wormAt;         // angle around the neck, distance along it, depth from the lips
float gullet(float e, float open) { return open * (0.80 - 0.46 * smoothstep(0.0, 1.5, e)); }
float worm(vec3 p, vec4 k) {
    p.xz = turned(p.xz, k.w);
    vec2 v = vec2(p.z - WB, p.y - WY); float rad, s;
    if (v.y < 0.0) { rad = -p.z; s = v.y; } else { rad = length(v) - WB; s = atan(v.y, -v.x) * WB; }
    if (v.x > 0.0) { float r2 = v.y - WB; if (v.y > 0.0 || abs(r2) < abs(rad)) { rad = r2; s = WB * 1.5708 + v.x; } }
    float rho = length(vec2(p.x, rad)), phi = atan(p.x, rad), e = WL - s;
    float open = k.x, rr = mix(0.80, 0.09, open);
    float lip = exp(-pow((e - 0.13) / 0.13, 2.0)) * open;
    float R = 0.87 + 0.10 * smoothstep(1.6, 0.2, e) + lip * (0.06 + 0.035 * sin(phi * 5.0 + 0.6) + 0.02 * sin(phi * 13.0));
    vec2 w = vec2(rho - R + rr, -e + rr);
    float d = min(max(w.x, w.y), 0.0) + length(max(w, 0.0)) - rr;
    float inner = max((rho - gullet(e, open)) * 0.85, e - 1.7);
    wormPart = (-inner > d - 0.004 && open > 0.02) ? 1 : 0; wormAt = vec3(phi, s, e);
    d = max(d, open > 0.02 ? -inner : -INF);
    if (!coarse && d < 0.16 && k.z > 0.01) {
        vec3 c = vec3(cos(phi), sin(phi), s);
        float wr = fbm(c * vec3(6.0, 6.0, 1.1), 3), rock = fbm(p * 5.5 + 3.0, 4);
        float seg = abs(fract(s / 0.30 + 0.35 * wr) - 0.5) * 2.0;
        float disp = 0.050 * smoothstep(0.0, 0.35, seg) + 0.13 * (rock - 0.45) + 0.09 * (wr - 0.45);
        d -= k.z * (wormPart == 1 ? 0.35 : 1.0) * disp;
    }
    if (k.y > 0.02 && e > -0.7 && e < 1.6 && rho < 1.0) {
        float teeth = INF;
        for (int j = 0; j < (coarse ? 3 : 5); j++) {
            float N = 84.0 - 9.0 * float(j), a = (phi / 6.2831853 + 0.5) * N + 0.37 * float(j), id = floor(a);
            float h1 = hash3(ivec3(int(mod(id, N)), j, 3)), h2 = hash3(ivec3(int(mod(id, N)), j, 8));
            float al = (a - id - 0.5 + 0.35 * (h2 - 0.5)) * 6.2831853 / N;
            float e0 = 0.10 + 0.21 * float(j) + 0.08 * h2, r0 = gullet(e0, open) + 0.02;
            float len = min(k.y * (0.36 + 0.16 * h1), r0 - 0.16 - 0.05 * h2);
            vec3 q = vec3(rho * cos(al), rho * sin(al), e), A = vec3(r0, 0.0, e0), B = vec3(r0 - len, 0.02 * (h2 - 0.5), e0 - 0.05 - 0.16 * h1);
            vec3 ab = B - A; float t = clamp(dot(q - A, ab) / dot(ab, ab), 0.0, 1.0);
            teeth = min(teeth, length(q - A - ab * t) - mix(0.014, 0.003, t));
        }
        if (teeth < d) { d = teeth; wormPart = 2; }
    }
    return max(d * 0.62, -p.y - 1.2); // flat underside, normally buried
}
// Robed figure with a staff, standing on its origin, one unit from the ground to the waist.
float walker(vec3 p, float turn) {
    p.xz = turned(p.xz, turn);
    p.x += 0.10 * p.y; // leans into the wind
    float h = clamp(p.y / 1.55, 0.0, 1.0), a = atan(p.z, p.x);
    float rad = mix(0.40 + 0.05 * sin(a * 5.0 + 4.0 * h), 0.20, smoothstep(0.0, 0.8, h)) + 0.06 * exp(-pow((h - 0.84) / 0.10, 2.0)) - 0.12 * smoothstep(0.90, 1.0, h);
    float body = max((length(p.xz) - rad) * 0.8, max(-p.y, p.y - 1.55));
    float head = length((p - vec3(-0.03, 1.72, 0.0)) / vec3(1.0, 1.25, 1.0)) - 0.15;
    float staff = max(length(p.xz - vec2(-0.5, 0.2)) - 0.022, max(-p.y, p.y - 2.1));
    return min(min(body, head), staff);
}

// Weathered boulder with a sloping top, resting on its origin.
float boulder(vec3 p, float turn) {
    p.xz = turned(p.xz, turn);
    p.y -= 0.15;
    float d = max(length(p * vec3(0.85, 1.0, 1.0)) - 1.0, dot(p, normalize(vec3(-0.35, 1.0, 0.25))) - 0.62);
    if (d < 0.3) d -= 0.42 * (fbm(p * vec3(1.6, 2.6, 1.6) + 5.0, coarse ? 3 : 5) - 0.47);
    return d * 0.6;
}

// ---- Primitive library ----
// Sphere that holds the whole shape: center, radius.
vec4 boundOf(Primitive q) {
    vec4 b = q.positionRadius;
    if (q.type == TYPE_WORM) { vec2 f = turned(vec2(0.0, 0.5), -q.detail.w); return vec4(b.xyz + vec3(f.x, 0.55, f.y) * b.w, 2.5 * b.w); }
    if (q.type == TYPE_WALKER) return vec4(b.xyz + vec3(0.0, b.w, 0.0), 1.3 * b.w);
    if (q.type == TYPE_ROCK) return vec4(b.xyz + vec3(0.0, 0.15 * b.w, 0.0), 1.55 * b.w);
    return vec4(b.xyz, 1.42 * b.w);
}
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
    if (q.type == TYPE_WORM) return worm(p / r, q.detail) * r;
    if (q.type == TYPE_WALKER) return walker(p / r, q.detail.w) * r;
    if (q.type == TYPE_ROCK) return boulder(p / r, q.detail.w) * r;
    return length(vec2(length(p.xz) - r, p.y)) - 0.35 * r; // torus
}
