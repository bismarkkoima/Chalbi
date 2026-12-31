#include "SceneManager.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <thread>

#include "../third_party/json.hpp"

namespace chalbi {

using json = nlohmann::json;
using Vec3 = std::array<float, 3>;

// ---- Terrain generation ----
static uint32_t mix32(uint32_t v) {
    v ^= v >> 16; v *= 0x7feb352du; v ^= v >> 15; v *= 0x846ca68bu; return v ^ (v >> 16);
}
static float gradientDot(int x, int y, uint32_t seed, float dx, float dy) {
    static const auto table = [] {
        std::array<std::array<float, 2>, 64> t{};
        for (int i = 0; i < 64; i++) t[i] = {std::cos(i * 6.2831853f / 64), std::sin(i * 6.2831853f / 64)};
        return t;
    }();
    const auto& g = table[mix32(static_cast<uint32_t>(x) + mix32(static_cast<uint32_t>(y) + mix32(seed))) & 63];
    return g[0] * dx + g[1] * dy;
}
static float perlin(float x, float y, uint32_t seed) {
    const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
    const float fx = x - ix, fy = y - iy;
    auto fade = [](float t) { return t * t * t * (t * (t * 6 - 15) + 10); };
    const float u = fade(fx), v = fade(fy);
    return 1.41f * std::lerp(std::lerp(gradientDot(ix, iy, seed, fx, fy), gradientDot(ix + 1, iy, seed, fx - 1, fy), u),
                             std::lerp(gradientDot(ix, iy + 1, seed, fx, fy - 1), gradientDot(ix + 1, iy + 1, seed, fx - 1, fy - 1), u), v);
}
static float fbm(float x, float y, uint32_t seed, int octaves, float gain) {
    float a = 1, s = 0, n = 0;
    for (int i = 0; i < octaves; i++) { s += a * perlin(x, y, seed + i); n += a; a *= gain; x *= 2.03f; y *= 2.03f; }
    return s / n;
}
static float ridged(float x, float y, uint32_t seed, int octaves, float gain) {
    float a = 1, s = 0, n = 0, w = 1;
    for (int i = 0; i < octaves; i++) {
        float r = 1.f - std::min(std::fabs(perlin(x, y, seed + i)) * 1.35f, 1.f);
        r *= r;
        s += a * r * w; n += a;
        w = std::clamp(r * 1.8f, 0.f, 1.f);
        a *= gain; x *= 2.07f; y *= 2.07f;
    }
    return s / n;
}
static float smooth(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

// Splits rows [from, to) over a few threads. fn(y) must touch only its own row's output.
template <class F> static void forRows(int from, int to, F fn) {
    const int workers = static_cast<int>(std::clamp(std::thread::hardware_concurrency(), 1u, 4u));
    std::vector<std::thread> threads;
    auto band = [&](int w) { for (int y = from + (to - from) * w / workers; y < from + (to - from) * (w + 1) / workers; y++) fn(y); };
    for (int w = 1; w < workers; w++) threads.emplace_back(band, w);
    band(0);
    for (auto& t : threads) t.join();
}

// Moves material down slopes steeper than the talus angle. Borders are left alone.
static void erode(std::vector<float>& h, int n, int iterations) {
    const float talus = 1.6f / n;
    std::vector<float> next(h.size());
    for (int it = 0; it < iterations; it++) {
        next = h;
        forRows(1, n - 1, [&](int y) {
            for (int x = 1; x < n - 1; x++) {
                const int i = y * n + x;
                float flow = 0;
                for (int j : {i - 1, i + 1, i - n, i + n}) {
                    const float d = h[j] - h[i];
                    if (d > talus) flow += d - talus;
                    else if (d < -talus) flow += d + talus;
                }
                next[i] = h[i] + 0.12f * flow;
            }
        });
        h.swap(next);
    }
}

std::shared_ptr<const Heightmap> generateHeightmap(const TerrainParams& p, uint32_t size) {
    const int n = static_cast<int>(size);
    const uint32_t seed = mix32(p.seed * 7919u + 13u);
    const float gain = 0.36f + 0.22f * std::clamp(p.roughness, 0.f, 1.f);
    std::vector<float> h(static_cast<size_t>(n) * n);
    forRows(0, n, [&](int y) {
        for (int x = 0; x < n; x++) {
            const float u = (x + 0.5f) / n, v = (y + 0.5f) / n, cx = u * 2 - 1, cy = v * 2 - 1;
            const float px = u * 4.2f, py = v * 4.2f;
            const float warp = fbm(px * 0.8f + 5, py * 0.8f, seed + 100, 3, 0.5f);
            // Lands sink below the sea before the map edge, so the edge is never seen. Dunes repeat, mirrored, to the horizon.
            const float edge = static_cast<TerrainPreset>(p.preset) == TerrainPreset::Dunes ? 1.f : 1 - smooth(0.72f, 0.97f, std::max(std::fabs(cx), std::fabs(cy)) + 0.10f * warp);
            float e = 0;
            switch (static_cast<TerrainPreset>(p.preset)) {
                case TerrainPreset::Coast: {
                    const float shore = smooth(-0.25f, 0.55f, -cx * 0.75f - cy * 0.35f + 0.55f * warp);
                    e = shore * (0.30f + 0.60f * ridged(px * 0.8f + warp, py * 0.8f, seed, 9, gain)) + 0.09f * fbm(px, py, seed + 50, 6, gain) + 0.05f;
                    break;
                }
                case TerrainPreset::Ridges:
                    e = 0.24f + 0.80f * ridged(px * 0.75f + 0.5f * warp, py * 0.75f + 0.3f * warp, seed, 10, gain) - 0.10f;
                    break;
                case TerrainPreset::Dunes: { // long windward climb, knife crest, steep slip face
                    const float x = cx * kTerrainHalf, z = cy * kTerrainHalf;
                    auto dune = [&](float dx, float wave, float bend, uint32_t salt) {
                        const float phase = (dx * 0.93f + z * 0.36f) / wave + bend * fbm(dx / wave * 0.55f, z / wave * 0.55f, seed + salt, 3, 0.45f);
                        const float t = phase - std::floor(phase), up = t / 0.74f, down = (1 - t) / 0.26f;
                        const float crest = t < 0.74f ? up * up * (1.55f - 0.55f * up) : down * (0.86f + 0.14f * down);
                        return crest * std::clamp(0.62f + 1.1f * fbm(dx / wave * 0.42f + 9, z / wave * 0.42f, seed + salt + 40, 2, 0.5f), 0.12f, 1.25f);
                    };
                    const float big = dune(x, 5.2f, 1.25f, 0), small = dune(x + 0.4f * z, 1.55f, 0.9f, 7);
                    e = kSeaLevel - 0.02f + 0.31f * big + 0.065f * p.roughness * small * (0.35f + 0.65f * big) + 0.09f * fbm(x * 0.13f, z * 0.13f, seed + 3, 3, 0.5f);
                    break;
                }
                default: {
                    const float r = std::sqrt(cx * cx + cy * cy) + 0.28f * warp;
                    const float mass = 1 - smooth(0.10f, 0.72f, r);
                    e = mass * (0.34f + 0.72f * ridged(px + warp * 0.4f, py, seed, 9, gain)) + 0.07f * fbm(px * 1.5f, py * 1.5f, seed + 50, 6, gain) + 0.08f;
                }
            }
            // Bend the tallest summits under 1 instead of slicing them flat.
            if (e > 0.75f) e = 0.75f + 0.24f * (1 - std::exp(-(e - 0.75f) / 0.24f));
            h[static_cast<size_t>(y) * n + x] = e * edge;
        }
    });
    if (static_cast<TerrainPreset>(p.preset) != TerrainPreset::Dunes)
        erode(h, n, static_cast<int>(std::clamp(p.erosion, 0.f, 1.f) * 60.f * n / 1024.f));
    auto out = std::make_shared<Heightmap>();
    out->size = size;
    out->data.resize(h.size());
    for (size_t i = 0; i < h.size(); i++) out->data[i] = static_cast<uint16_t>(std::clamp(h[i], 0.f, 1.f) * 65535.f + 0.5f);
    return out;
}

float Heightmap::sample(float x, float z) const {
    auto coord = [this](float w) { return std::clamp((w / (2 * kTerrainHalf) + 0.5f) * size - 0.5f, 0.f, size - 1.001f); };
    const float u = coord(x), v = coord(z);
    const uint32_t i = static_cast<uint32_t>(u), j = static_cast<uint32_t>(v);
    auto at = [this](uint32_t a, uint32_t b) { return data[static_cast<size_t>(b) * size + a] / 65535.f; };
    return std::lerp(std::lerp(at(i, j), at(i + 1, j), u - i), std::lerp(at(i, j + 1), at(i + 1, j + 1), u - i), v - j);
}

// ---- Scene state ----
static float finite(float v, float lo, float hi, float fallback) { return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback; }
static void sanitize(Scene& s) {
    auto& t = s.terrain;
    t.preset = std::clamp(t.preset, 0, static_cast<int>(TerrainPreset::Count) - 1);
    t.height = finite(t.height, 0.2f, 8, 3.2f);
    t.roughness = finite(t.roughness, 0, 1, 0.5f);
    t.erosion = finite(t.erosion, 0, 1, 0.35f);
    auto& e = s.env;
    e.sunAzimuth = finite(e.sunAzimuth, -7, 7, 0.9f);
    e.sunElevation = finite(e.sunElevation, -0.05f, 1.5f, 0.5f);
    e.haze = finite(e.haze, 0, 1, 0.12f);
    e.clouds = finite(e.clouds, 0, 1, 0.45f);
    e.exposure = finite(e.exposure, 0.1f, 5, 1);
    e.dust = finite(e.dust, 0, 1, 0);
    auto& c = s.camera;
    c.yaw = std::remainder(finite(c.yaw, -1e4f, 1e4f, 0.5f), 6.2831853f);
    c.pitch = finite(c.pitch, -0.15f, 1.45f, 0.24f);
    c.distance = finite(c.distance, 1.2f, 40, 15);
    c.fov = finite(c.fov, 0.3f, 1.6f, 0.8f);
    for (int i : {0, 2}) c.target[i] = finite(c.target[i], -12, 12, 0);
    c.target[1] = finite(c.target[1], 0, 10, 0.7f);
    if (s.primitives.size() > kMaxPrimitives) throw std::runtime_error("A scene can hold at most 32 objects.");
    for (auto& p : s.primitives) {
        for (int i = 0; i < 3; i++) p.positionRadius[i] = finite(p.positionRadius[i], -50, 50, 0);
        p.positionRadius[3] = finite(p.positionRadius[3], 0.05f, 10, 1);
        for (float& v : p.colorRough) v = finite(v, 0, 1, 0.5f);
        p.type = std::clamp(p.type, 0, 13); p.boolOp = std::clamp(p.boolOp, 0, 2); p.materialId = std::clamp(p.materialId, 0, 4);
        p.pad = 0;
        for (int i = 0; i < 3; i++) p.detail[i] = finite(p.detail[i], 0, 1, 1);
        p.detail[3] = finite(p.detail[3], -7, 7, 0);
    }
}

SceneManager::SceneManager() : heights_(generateHeightmap(scene_.terrain)) {}

SceneManager::Snapshot SceneManager::snapshot() const {
    std::lock_guard lock(mutex_);
    return {scene_, heights_, revision_};
}
uint64_t SceneManager::revision() const { std::lock_guard lock(mutex_); return revision_; }

void SceneManager::setScene(TerrainParams terrain, Environment env, std::vector<Primitive> primitives) {
    Scene next{terrain, env, {}, std::move(primitives)};
    sanitize(next);
    std::shared_ptr<const Heightmap> heights;
    {
        std::lock_guard lock(mutex_);
        if (scene_.terrain.sameShape(next.terrain)) heights = heights_;
    }
    if (!heights) heights = generateHeightmap(next.terrain); // slow, so outside the lock
    std::lock_guard lock(mutex_);
    next.camera = scene_.camera;
    scene_ = std::move(next); heights_ = std::move(heights); revision_++;
}
void SceneManager::orbit(float dYaw, float dPitch) {
    std::lock_guard lock(mutex_);
    scene_.camera.yaw += dYaw; scene_.camera.pitch += dPitch; sanitize(scene_); revision_++;
}
void SceneManager::zoom(float factor) {
    std::lock_guard lock(mutex_);
    scene_.camera.distance *= factor; sanitize(scene_); revision_++;
}
void SceneManager::pan(float dx, float dy) {
    std::lock_guard lock(mutex_);
    auto& c = scene_.camera;
    const float s = std::sin(c.yaw), k = std::cos(c.yaw), d = c.distance;
    c.target[0] += (-k * dx - s * dy) * d; c.target[2] += (s * dx - k * dy) * d;
    sanitize(scene_); revision_++;
}
void SceneManager::raise(float dy) {
    std::lock_guard lock(mutex_);
    scene_.camera.target[1] += dy; sanitize(scene_); revision_++;
}
void SceneManager::resetCamera() { std::lock_guard lock(mutex_); scene_.camera = {}; revision_++; }

CameraUBO SceneManager::buildUniforms(const Scene& s, const Heightmap& h, float aspect) {
    const auto& c = s.camera;
    // back points from the target to the eye
    const Vec3 back{std::cos(c.pitch) * std::sin(c.yaw), std::sin(c.pitch), std::cos(c.pitch) * std::cos(c.yaw)};
    Vec3 eye;
    for (int i = 0; i < 3; i++) eye[i] = c.target[i] + back[i] * c.distance;
    float ground = s.env.water ? 0.f : -kSeaLevel * s.terrain.height;
    const bool endless = static_cast<TerrainPreset>(s.terrain.preset) == TerrainPreset::Dunes;
    auto fold = [](float w) { return std::fabs(std::remainder(w + kTerrainHalf, 4 * kTerrainHalf)) - kTerrainHalf; }; // mirrored repeat
    if (endless || std::max(std::fabs(eye[0]), std::fabs(eye[2])) < kTerrainHalf)
        ground = std::max(ground, (h.sample(fold(eye[0]), fold(eye[2])) - kSeaLevel) * s.terrain.height);
    eye[1] = std::max(eye[1], ground + 0.2f);
    const Vec3 right{std::cos(c.yaw), 0, -std::sin(c.yaw)};
    const Vec3 up{back[1] * right[2], back[2] * right[0] - back[0] * right[2], -back[1] * right[0]}; // back x right
    // fov spans the short side, so portrait and landscape frame the scene alike.
    const float shortSide = 2 * std::tan(c.fov / 2);
    const float vh = aspect >= 1 ? shortSide : shortSide / aspect, vw = vh * aspect;
    CameraUBO u{};
    for (int i = 0; i < 3; i++) {
        u.origin[i] = eye[i];
        u.horizontal[i] = right[i] * vw;
        u.vertical[i] = up[i] * vh;
        u.lowerLeft[i] = -back[i] - 0.5f * u.horizontal[i] - 0.5f * u.vertical[i];
    }
    const auto& e = s.env;
    const Vec3 sun{std::cos(e.sunElevation) * std::sin(e.sunAzimuth), std::sin(e.sunElevation),
                   std::cos(e.sunElevation) * std::cos(e.sunAzimuth)};
    const Vec3 beta{0.058f, 0.135f, 0.331f};
    const float path = 1.1f / (std::max(sun[1], 0.f) + 0.12f), strength = 2.7f * smooth(-0.05f, 0.12f, sun[1]);
    for (int i = 0; i < 3; i++) { u.sunDir[i] = sun[i]; u.sunColor[i] = strength * std::exp(-beta[i] * path); }
    u.origin[3] = s.terrain.height;
    u.lowerLeft[3] = e.haze * e.haze;
    u.horizontal[3] = e.clouds;
    u.vertical[3] = e.water ? 1.f : -1.f;
    u.sunDir[3] = e.exposure;
    u.sunColor[3] = static_cast<float>(s.primitives.size());
    u.look[0] = endless ? 1.f : 0.f;
    u.look[1] = e.dust * e.dust * 0.12f;
    return u;
}

// ---- Files ----
namespace {
struct HeightHeader { char magic[4]; uint32_t version, size, checksum; };

uint32_t checksum(const std::vector<uint16_t>& d) {
    uint32_t h = 2166136261u;
    for (uint16_t v : d) h = (h ^ v) * 16777619u;
    return h;
}
// Write beside the target, then rename, so a crash can't leave half a file.
void writeFile(const std::string& path, const void* a, size_t an, const void* b = nullptr, size_t bn = 0) {
    const std::string tmp = path + ".tmp";
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write(static_cast<const char*>(a), static_cast<std::streamsize>(an));
        if (bn) f.write(static_cast<const char*>(b), static_cast<std::streamsize>(bn));
        f.flush();
        if (!f) throw std::runtime_error("Couldn't write the scene. Is storage full?");
    }
    if (std::rename(tmp.c_str(), path.c_str()) != 0) throw std::runtime_error("Couldn't replace the scene file.");
}
std::shared_ptr<const Heightmap> readHeights(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    HeightHeader h{};
    if (!f.read(reinterpret_cast<char*>(&h), sizeof h) || std::memcmp(h.magic, "CHTM", 4) != 0 || h.version != 1 ||
        h.size != kHeightmapSize) return nullptr;
    auto map = std::make_shared<Heightmap>();
    map->size = h.size;
    map->data.resize(static_cast<size_t>(h.size) * h.size);
    if (!f.read(reinterpret_cast<char*>(map->data.data()), static_cast<std::streamsize>(map->data.size() * 2))) return nullptr;
    return checksum(map->data) == h.checksum ? map : nullptr;
}
} // namespace

void SceneManager::save(const std::string& path) const {
    Scene s; std::shared_ptr<const Heightmap> heights; std::string original;
    { std::lock_guard lock(mutex_); s = scene_; heights = heights_; original = originalJson_; }
    json j = original.empty() ? json::object() : json::parse(original);
    const uint32_t sum = checksum(heights->data);
    json objects = json::array();
    for (const auto& p : s.primitives)
        objects.push_back({{"type", p.type}, {"op", p.boolOp}, {"material", p.materialId},
                           {"position", {p.positionRadius[0], p.positionRadius[1], p.positionRadius[2]}}, {"radius", p.positionRadius[3]},
                           {"color", {p.colorRough[0], p.colorRough[1], p.colorRough[2]}}, {"roughness", p.colorRough[3]},
                           {"detail", {p.detail[0], p.detail[1], p.detail[2], p.detail[3]}}});
    // update(..., true) merges into nested objects, which keeps unknown keys. Objects are user-edited, so replaced whole.
    j.update({{"format", "chalbi-scene"}, {"schemaVersion", kSceneVersion},
              {"terrain", {{"preset", s.terrain.preset}, {"seed", s.terrain.seed}, {"height", s.terrain.height},
                           {"roughness", s.terrain.roughness}, {"erosion", s.terrain.erosion}, {"checksum", sum}}},
              {"environment", {{"sunAzimuth", s.env.sunAzimuth}, {"sunElevation", s.env.sunElevation}, {"haze", s.env.haze},
                               {"clouds", s.env.clouds}, {"exposure", s.env.exposure}, {"water", s.env.water}, {"dust", s.env.dust}}},
              {"camera", {{"target", s.camera.target}, {"yaw", s.camera.yaw}, {"pitch", s.camera.pitch},
                          {"distance", s.camera.distance}, {"fov", s.camera.fov}}}}, true);
    j["objects"] = std::move(objects);
    const HeightHeader h{{'C', 'H', 'T', 'M'}, 1, heights->size, sum};
    writeFile(path + ".height", &h, sizeof h, heights->data.data(), heights->data.size() * 2);
    const std::string text = j.dump(2);
    writeFile(path, text.data(), text.size());
}

void SceneManager::load(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) throw std::runtime_error("That scene file is missing.");
    Scene s;
    json j;
    uint32_t expected = 0;
    try {
        j = json::parse(f);
        if (j.at("format") != "chalbi-scene") throw std::runtime_error("That file isn't a Chalbi 3D scene.");
        if (j.at("schemaVersion").get<int>() > kSceneVersion)
            throw std::runtime_error("This scene was made by a newer Chalbi 3D. Update the app to open it.");
        const auto& t = j.at("terrain");
        s.terrain = {t.at("preset"), t.at("seed"), t.at("height"), t.at("roughness"), t.at("erosion")};
        expected = t.value("checksum", 0u);
        const auto& e = j.at("environment");
        s.env = {e.at("sunAzimuth"), e.at("sunElevation"), e.at("haze"), e.at("clouds"), e.at("exposure"), e.at("water"), e.value("dust", 0.f)};
        const auto& c = j.at("camera");
        s.camera = {c.at("target"), c.at("yaw"), c.at("pitch"), c.at("distance"), c.at("fov")};
        for (const auto& o : j.at("objects")) {
            const Vec3 p = o.at("position"), k = o.at("color");
            const auto d = o.value("detail", std::array<float, 4>{}); // absent in scenes saved before worms and walkers
            s.primitives.push_back({{p[0], p[1], p[2], o.at("radius")}, {k[0], k[1], k[2], o.at("roughness")},
                                    o.at("type"), o.at("op"), o.at("material"), 0, {d[0], d[1], d[2], d[3]}});
        }
    } catch (const json::exception&) {
        throw std::runtime_error("That scene file is damaged.");
    }
    sanitize(s);
    // The cache is only a shortcut: if it is missing or belongs to another terrain, the seed rebuilds it.
    auto heights = readHeights(path + ".height");
    if (heights && checksum(heights->data) != expected) heights = nullptr;
    if (!heights) { // the land on screen may already be the right one
        std::lock_guard lock(mutex_);
        if (scene_.terrain.sameShape(s.terrain) && (!expected || checksum(heights_->data) == expected)) heights = heights_;
    }
    if (!heights) heights = generateHeightmap(s.terrain);
    std::lock_guard lock(mutex_);
    scene_ = std::move(s); heights_ = std::move(heights); originalJson_ = j.dump(); revision_++;
}

} // namespace chalbi
