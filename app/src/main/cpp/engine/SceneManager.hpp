#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace chalbi {

// ---- GPU structs: byte-identical to shaders/common.glsl ----
struct alignas(16) PushConstants {
    uint32_t imageWidth, imageHeight, tileOffsetX, tileOffsetY;
    uint32_t sampleIndex, maxBounces, rngSeed, resetAccum;
};
struct alignas(16) CameraUBO {
    float origin[4], lowerLeft[4], horizontal[4], vertical[4];
    float sunDir[4], sunColor[4];
    float look[4]; // endless orange dunes 0 or 1, dust density
};
struct alignas(16) Primitive {
    float positionRadius[4], colorRough[4];
    int32_t type, boolOp, materialId, pad;
    float detail[4]; // worm: mouth, teeth, rough skin (0..1), turn (radians); buildings: half width, height, depth, turn; column: top radius, half height, bottom radius
};
static_assert(sizeof(PushConstants) == 32 && offsetof(PushConstants, sampleIndex) == 16);
static_assert(sizeof(CameraUBO) == 112 && offsetof(CameraUBO, sunDir) == 64);
static_assert(sizeof(Primitive) == 64 && offsetof(Primitive, type) == 32 && offsetof(Primitive, detail) == 48);

constexpr float kTerrainHalf = 10.f; // TERRAIN_HALF
constexpr float kSeaLevel = 0.25f;   // SEA_LEVEL
constexpr uint32_t kMaxPrimitives = 32;
constexpr uint32_t kHeightmapSize = 1024;
constexpr int kSceneVersion = 1;

enum class TerrainPreset : int { Island, Coast, Ridges, Dunes, Count };

struct TerrainParams {
    int preset = 0;
    uint32_t seed = 7;
    float height = 3.2f, roughness = 0.5f, erosion = 0.35f;
    bool sameShape(const TerrainParams& o) const {
        return preset == o.preset && seed == o.seed && roughness == o.roughness && erosion == o.erosion;
    }
};
struct Environment {
    float sunAzimuth = 0.9f, sunElevation = 0.5f; // radians
    float haze = 0.12f, clouds = 0.45f, exposure = 1.f;
    bool water = true;
    float dust = 0;
};
struct Camera {
    std::array<float, 3> target{0.f, 0.7f, 0.f};
    float yaw = 0.5f, pitch = 0.24f, distance = 15.f, fov = 0.80f;
};
struct Heightmap {
    uint32_t size = 0;
    std::vector<uint16_t> data;
    float sample(float x, float z) const; // world xz, returns 0..1
};
struct Scene {
    TerrainParams terrain;
    Environment env;
    Camera camera;
    std::vector<Primitive> primitives;
};

std::shared_ptr<const Heightmap> generateHeightmap(const TerrainParams& p, uint32_t size = kHeightmapSize);

// The editable scene. Any thread may call it; the renderer copies a snapshot when it starts a new sweep.
class SceneManager {
public:
    SceneManager();

    struct Snapshot { Scene scene; std::shared_ptr<const Heightmap> heights; uint64_t revision; };
    Snapshot snapshot() const;
    uint64_t revision() const;

    // Regenerates terrain when its shape changed, so call it off the UI thread.
    void setScene(TerrainParams terrain, Environment env, std::vector<Primitive> primitives);
    void orbit(float dYaw, float dPitch);
    void zoom(float factor);
    void pan(float dx, float dy);
    void raise(float dy);
    void resetCamera();

    // Writes <path> (JSON) and <path>.height (16-bit terrain cache). Throws with a readable message on failure.
    void save(const std::string& path) const;
    void load(const std::string& path);

    static CameraUBO buildUniforms(const Scene& s, const Heightmap& h, float aspect);

private:
    mutable std::mutex mutex_;
    Scene scene_;
    std::shared_ptr<const Heightmap> heights_;
    uint64_t revision_ = 1;
    std::string originalJson_; // keeps fields this version doesn't know, so saving again won't drop them
};

} // namespace chalbi
