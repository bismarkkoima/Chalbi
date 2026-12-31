// Runs on any desktop Vulkan driver, with the validation layer when it is installed.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <thread>

#include "../app/src/main/cpp/third_party/json.hpp"
#include "Engine.hpp"

using namespace chalbi;
static int failures = 0;
#define EXPECT(c) do { if (!(c)) { std::printf("FAIL %s:%d  %s\n", __func__, __LINE__, #c); failures++; } } while (0)

static void schedulerCoversEveryPixelOnce() {
    for (auto [w, h] : {std::pair{64u, 64u}, {130u, 70u}, {405u, 900u}, {1u, 1u}}) {
        TileScheduler s; s.restart(w, h);
        std::vector<int> hit(w * h);
        while (s.sampleIndex() == 0) {
            auto t = s.next(5);
            for (auto& k : t) for (uint32_t y = k.y; y < k.y + k.h; y++) for (uint32_t x = k.x; x < k.x + k.w; x++) hit[y * w + x]++;
            s.finish(static_cast<uint32_t>(t.size()));
        }
        EXPECT(std::all_of(hit.begin(), hit.end(), [](int v) { return v == 1; }));
        EXPECT(s.atSweepStart());
    }
}
static void schedulerCropStaysInside() {
    TileScheduler s; s.restart(400, 300, {0.26f, 0.3f, 0.7f, 0.61f});
    for (auto& t : s.next(1000)) {
        EXPECT(t.x % 8 == 0 && t.y % 8 == 0 && t.w % 8 == 0 && t.h % 8 == 0);
        EXPECT(t.x + t.w <= 288 && t.y + t.h <= 192);
    }
    s.restart(400, 300, {0.5f, 0.5f, 0.5f, 0.5f}); // empty crop means the whole picture
    EXPECT(s.tilesPerSweep() == 7 * 5);
}
static void budgetSettles() {
    for (double cost : {0.4, 1.0, 3.5, 40.0}) {
        FrameBudget b;
        for (int i = 0; i < 200; i++) b.report(cost * b.tiles(), b.tiles());
        const uint32_t settled = b.tiles();
        for (int i = 0; i < 20; i++) { b.report(cost * b.tiles(), b.tiles()); EXPECT(b.tiles() == settled); }
        EXPECT(settled >= 1 && settled <= 16);
        if (cost == 1.0 || cost == 3.5) EXPECT(cost * settled >= 10 && cost * settled <= 16);
    }
}
static void terrainRepeatsAndSinksAtEdges() {
    for (int preset = 0; preset < 4; preset++) {
        TerrainParams p; p.preset = preset;
        auto a = generateHeightmap(p, 256), b = generateHeightmap(p, 256);
        EXPECT(a->data == b->data);
        p.seed++;
        EXPECT(a->data != generateHeightmap(p, 256)->data);
        float top = 0;
        if (preset != 3) for (uint32_t i = 0; i < 256; i++) for (uint32_t k : {i, 255 * 256 + i, i * 256, i * 256 + 255}) EXPECT(a->data[k] / 65535.f < kSeaLevel);
        for (auto v : a->data) top = std::max(top, v / 65535.f);
        if (!(top > kSeaLevel + 0.1f && top < 1.f)) std::printf("preset %d top %f\n", preset, top);
        EXPECT(top > kSeaLevel + 0.1f && top < 1.f);
    }
}
static void sceneFilesRoundTrip() {
    namespace fs = std::filesystem;
    using json = nlohmann::json;
    const fs::path dir = fs::temp_directory_path() / "chalbi-scene-test";
    fs::create_directories(dir);
    const std::string path = (dir / "a.json").string();
    SceneManager a, b;
    TerrainParams t; t.preset = 2; t.seed = 41;
    Environment e; e.water = false; e.haze = 0.3f; e.dust = 0.6f;
    a.setScene(t, e, {{{1, 2, 3, 0.5f}, {0.1f, 0.2f, 0.3f, 0.4f}, 3, 1, 2, 0}, {{0, 0, 0, 1}, {1, 1, 1, 1}, 4, 0, 3, 0, {0.25f, 0.5f, 0.75f, -1.f}}});
    a.orbit(0.3f, 0.1f);
    a.save(path); b.load(path);
    auto x = a.snapshot(), y = b.snapshot();
    EXPECT(y.scene.terrain.seed == 41 && y.scene.terrain.preset == 2 && !y.scene.env.water && y.scene.env.haze == 0.3f && y.scene.env.dust == 0.6f);
    EXPECT(y.scene.camera.yaw == x.scene.camera.yaw && y.scene.primitives.size() == 2);
    EXPECT(y.scene.primitives[1].type == 4 && y.scene.primitives[1].detail[1] == 0.5f && y.scene.primitives[1].detail[3] == -1.f);
    EXPECT(y.scene.primitives[0].type == 3 && y.scene.primitives[0].boolOp == 1 && y.scene.primitives[0].positionRadius[1] == 2);
    EXPECT(x.heights->data == y.heights->data);
    // A lost or corrupt cache is rebuilt from the seed.
    std::ofstream(path + ".height", std::ios::binary) << "junk";
    b.load(path);
    EXPECT(b.snapshot().heights->data == x.heights->data);
    // Unknown fields survive a load and save.
    json j; { std::ifstream f(path); j = json::parse(f); }
    j["objects"][0].erase("detail"); // as saved before worms and walkers
    j["environment"].erase("dust");
    j["futureField"] = {{"keep", 1}}; j["environment"]["fogColor"] = "red";
    { std::ofstream f(path); f << j; }
    b.load(path); b.save(path);
    { std::ifstream f(path); j = json::parse(f); }
    EXPECT(j["futureField"]["keep"] == 1 && j["environment"]["fogColor"] == "red");
    // Newer schemas and damaged files are refused, and the open scene is left alone.
    auto refused = [&] { const auto rev = b.revision(); try { b.load(path); } catch (const std::runtime_error&) { return b.revision() == rev; } return false; };
    j["schemaVersion"] = kSceneVersion + 1; { std::ofstream f(path); f << j; }
    EXPECT(refused());
    { std::ofstream f(path); f << "{\"format\":"; }
    EXPECT(refused());
    fs::remove_all(dir);
}

static bool waitFor(Engine& e, auto cond) {
    for (int i = 0; i < 3000; i++) { if (e.status().failed || cond(e.status())) return !e.status().failed; std::this_thread::sleep_for(std::chrono::milliseconds(10)); }
    return false;
}
static double difference(const Engine::Picture& a, const Engine::Picture& b, auto inside) {
    double sum = 0; size_t n = 0;
    for (uint32_t y = 0; y < a.height; y++) for (uint32_t x = 0; x < a.width; x++) if (inside(x, y)) {
        for (int c = 0; c < 3; c++) sum += std::abs(int(a.rgba[(size_t(y) * a.width + x) * 4 + c]) - int(b.rgba[(size_t(y) * a.width + x) * 4 + c]));
        n++;
    }
    return n ? sum / (n * 3.0) : 0;
}
static auto everywhere = [](uint32_t, uint32_t) { return true; };

static void rendersAndConverges(Engine& e) {
    EXPECT(waitFor(e, [](auto s) { return s.sample >= 2; }));
    auto early = e.capture();
    EXPECT(waitFor(e, [](auto s) { return s.sample >= 24; }));
    auto mid = e.capture();
    EXPECT(waitFor(e, [](auto s) { return s.sample >= 60; }));
    auto late = e.capture();
    EXPECT(late.width == 202 && late.height == 150);
    EXPECT(difference(mid, late, everywhere) < difference(early, late, everywhere));
    std::set<uint32_t> colors;
    for (size_t i = 0; i < late.rgba.size(); i += 4) colors.insert(late.rgba[i] << 16 | late.rgba[i + 1] << 8 | late.rgba[i + 2]);
    EXPECT(colors.size() > 1000);
}
static void dragPreviewsThenRefines(Engine& e) {
    e.setInteractive(true);
    const uint32_t before = e.status().sweeps;
    for (int i = 0; i < 25; i++) { e.scene().orbit(0.02f, 0); e.sceneChanged(); std::this_thread::sleep_for(std::chrono::milliseconds(12)); }
    EXPECT(waitFor(e, [&](auto s) { return s.sweeps > before + 1; })); // edits must not starve the preview
    e.setInteractive(false);
    EXPECT(waitFor(e, [](auto s) { return s.sample >= 3; }));
}
static void cropKeepsOutsidePixels(Engine& e) {
    e.setPaused(true);
    auto a = e.capture();
    e.setCrop({0.25f, 0.25f, 0.75f, 0.75f});
    TerrainParams t; Environment env; env.sunElevation = 0.1f; env.exposure = 2.5f;
    e.scene().setScene(t, env, {});
    const auto before = e.status().sweeps;
    e.setPaused(false);
    EXPECT(waitFor(e, [&](auto s) { return s.sweeps >= before + 2; }));
    auto b = e.capture();
    auto inside = [&](uint32_t x, uint32_t y) { return x >= 48 && x < 152 && y >= 32 && y < 120; };
    EXPECT(difference(a, b, [&](uint32_t x, uint32_t y) { return !inside(x, y); }) == 0);
    EXPECT(difference(a, b, [&](uint32_t x, uint32_t y) { return x > 60 && x < 140 && y > 40 && y < 110; }) > 3);
    e.setCrop({});
}
static void booleanCutsAHole(Engine& e) {
    e.scene().resetCamera();
    TerrainParams t; t.height = 0.4f;
    auto shot = [&](std::vector<Primitive> p) {
        const auto s = e.status().sweeps;
        e.scene().setScene(t, {}, std::move(p)); e.sceneChanged();
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        EXPECT(waitFor(e, [&](auto st) { return st.sweeps > s && st.sample >= 6; }));
        return e.capture();
    };
    const Primitive box{{0, 1.5f, 0, 2}, {0.9f, 0.05f, 0.05f, 1}, 1, 0, 0, 0};
    Primitive cut{{0, 1.5f, 0, 2.9f}, {1, 1, 1, 1}, 0, 1, 0, 0}; // larger than the box, so nothing is left
    auto red = [](const Engine::Picture& p) { int n = 0; for (size_t i = 0; i < p.rgba.size(); i += 4) n += p.rgba[i] > 2 * p.rgba[i + 1] + 20; return n; };
    const int solid = red(shot({box})), gone = red(shot({box, cut}));
    cut.boolOp = 2;
    const int kept = red(shot({box, cut}));
    EXPECT(solid > 300); EXPECT(gone == 0); EXPECT(kept > 300);
}
static void desertShapesAndDustAppear(Engine& e) {
    e.scene().resetCamera();
    TerrainParams t; t.preset = 3; t.height = 0.4f;
    Environment env; env.water = false;
    auto shot = [&](std::vector<Primitive> p) {
        const auto s = e.status().sweeps;
        e.scene().setScene(t, env, std::move(p)); e.sceneChanged();
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        EXPECT(waitFor(e, [&](auto st) { return st.sweeps > s && st.sample >= 6; }));
        return e.capture();
    };
    auto dark = [](const Engine::Picture& p) { int n = 0; for (size_t i = 0; i < p.rgba.size(); i += 4) n += p.rgba[i] < 90; return n; };
    auto worm = [](float mouth, float teeth, float turn) { return Primitive{{0, 0, 0, 1.5f}, {0.8f, 0.8f, 0.8f, 1}, 4, 0, 0, 0, {mouth, teeth, 0, turn}}; };
    const auto empty = shot({}), closed = shot({worm(0, 0, 0.5f)}), open = shot({worm(1, 0, 0.5f)}), toothed = shot({worm(1, 1, 0.5f)}), away = shot({worm(1, 0, 3.6f)});
    EXPECT(difference(empty, closed, everywhere) > 2);
    EXPECT(dark(open) > dark(closed) + 200);       // the gullet
    EXPECT(difference(open, toothed, everywhere) > 0.5);
    EXPECT(dark(open) > dark(away) + 200);         // turned round, the mouth is hidden
    const auto person = shot({{{0, 0, 6, 0.8f}, {0.02f, 0.02f, 0.02f, 1}, 5, 0, 0, 0, {0, 0, 0, 0.5f}}});
    EXPECT(dark(person) > dark(empty) + 60);
    EXPECT(difference(empty, shot({{{0, 0, 6, 1.2f}, {0.02f, 0.02f, 0.02f, 1}, 6, 0, 0, 0, {}}}), everywhere) > 2);
    // Dunes are orange and reach the horizon; dust veils them.
    auto warmth = [](const Engine::Picture& p) { double d = 0; for (size_t i = p.rgba.size() * 3 / 4; i < p.rgba.size(); i += 4) d += int(p.rgba[i]) - int(p.rgba[i + 2]); return d / (p.rgba.size() / 16); };
    EXPECT(warmth(empty) > 40);
    env.dust = 1;
    EXPECT(difference(empty, shot({}), everywhere) > 5);
}
static void buildingShapesAppear(Engine& e) {
    e.scene().resetCamera();
    TerrainParams t; t.height = 0.4f;
    Environment env;
    auto shot = [&](std::vector<Primitive> p) {
        const auto s = e.status().sweeps;
        e.scene().setScene(t, env, std::move(p)); e.sceneChanged();
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        EXPECT(waitFor(e, [&](auto st) { return st.sweeps > s && st.sample >= 4; }));
        return e.capture();
    };
    auto shape = [](int type, float turn, int material = 0) { return Primitive{{0, 0, 0, 2}, {0.9f, 0.1f, 0.05f, 1}, type, 0, material, 0, {0.8f, 0.9f, 0.2f, turn}}; };
    const auto empty = shot({});
    std::vector<Engine::Picture> seen;
    for (int type = 7; type <= 13; type++) {
        const auto p = shot({shape(type, 0.5f)});
        EXPECT(difference(empty, p, everywhere) > 1.5);
        for (const auto& other : seen) EXPECT(difference(other, p, everywhere) > 0.7); // each shape is its own
        if (type != 9) EXPECT(difference(p, shot({shape(type, 1.9f)}), everywhere) > 0.7); // turning shows
        seen.push_back(p);
    }
    // After sunset a glowing shape shines and a matte one doesn't.
    env.sunElevation = -0.05f;
    auto bright = [](const Engine::Picture& p) { int n = 0; for (size_t i = 0; i < p.rgba.size(); i += 4) n += p.rgba[i] > 180; return n; };
    const int matte = bright(shot({shape(7, 0.5f)})), glow = bright(shot({shape(7, 0.5f, 4)}));
    EXPECT(glow > matte + 500);
}
static void templatesLoad() {
    int found = 0;
    for (const auto& f : std::filesystem::directory_iterator(TEMPLATES)) {
        if (f.path().extension() != ".json") continue;
        SceneManager m;
        m.load(f.path().string());
        const auto s = m.snapshot().scene;
        EXPECT(s.primitives.size() >= 4 && s.primitives.size() <= kMaxPrimitives);
        for (const auto& p : s.primitives) // inside what the app's sliders can reach
            EXPECT(std::fabs(p.positionRadius[0]) <= 10 && std::fabs(p.positionRadius[2]) <= 10 && p.positionRadius[1] >= -5 && p.positionRadius[1] <= 12 && p.positionRadius[3] <= 8);
        found++;
    }
    EXPECT(found == 20);
}
static void survivesResizesAndResets(Engine& e) {
    for (int i = 0; i < 20; i++) {
        e.setQuality(static_cast<Quality>(i % 3));
        e.setOutputSize(80 + i * 7, 160 - i * 3);
        TerrainParams t; t.seed = i % 2; t.height = 1.f + i * 0.1f;
        e.scene().setScene(t, {}, {});
        e.sceneChanged();
    }
    EXPECT(waitFor(e, [](auto s) { return s.sample >= 1; }));
    auto p = e.capture(40);
    EXPECT(std::max(p.width, p.height) == 40);
}

static void withEngine(std::initializer_list<void (*)(Engine&)> tests) {
    Engine e(true);
    e.setQuality(Quality::Ultra);
    e.setOutputSize(202, 150); // not a multiple of the tile or workgroup size
    for (auto t : tests) t(e);
    EXPECT(e.validationErrors() == 0);
    EXPECT(!e.status().failed);
}

// Groups are separate CTest entries so they can run side by side. No argument runs everything.
int main(int argc, char** argv) {
    const std::string group = argc > 1 ? argv[1] : "";
    auto on = [&](const char* g) { return group.empty() || group == g; };
    if (on("logic")) {
        schedulerCoversEveryPixelOnce();
        schedulerCropStaysInside();
        budgetSettles();
        terrainRepeatsAndSinksAtEdges();
        sceneFilesRoundTrip();
    }
    if (on("templates")) templatesLoad();
    if (on("buildings")) withEngine({buildingShapesAppear});
    if (on("picture")) withEngine({rendersAndConverges});
    if (on("editing")) withEngine({dragPreviewsThenRefines, cropKeepsOutsidePixels});
    if (on("solids")) withEngine({booleanCutsAHole});
    if (on("creatures")) withEngine({desertShapesAndDustAppear});
    if (on("lifecycle")) {
        withEngine({survivesResizesAndResets});
        for (int i = 0; i < 3; i++) { Engine e(true); e.setOutputSize(64, 64); EXPECT(e.validationErrors() == 0); }
    }
    std::printf(failures ? "%d checks failed\n" : "all checks passed\n", failures);
    return failures != 0;
}
