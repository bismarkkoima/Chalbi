// Renders a demo scene to a PPM file on any desktop Vulkan driver:
//   render_scene out.ppm scene.json [samples] [width] [height]
//   render_scene out.ppm [preset 0-3] [samples] [objects 0-2, 2 = worm and walkers] [sun elevation] [width] [height] [dust]
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

#include "Engine.hpp"

int main(int argc, char** argv) {
    using namespace chalbi;
    auto arg = [&](int i, double d) { return argc > i ? std::atof(argv[i]) : d; };
    Engine engine(false);
    TerrainParams t; t.preset = static_cast<int>(arg(2, 0));
    Environment e; e.sunElevation = static_cast<float>(arg(5, 0.5));
    if (t.preset == 3) { e.water = false; e.dust = static_cast<float>(arg(8, 0.35)); }
    std::vector<Primitive> p;
    if (arg(4, 0) == 2) {
        p.push_back({{0, 0.2f, 0, 1.5f}, {0.5f, 0.5f, 0.5f, 1}, 4, 0, 3, 0, {1, 1, 1, 0.5f}});
        for (float side : {0.f, 0.55f}) p.push_back({{2.23f + 0.88f * side, 0.35f, 4.08f - 0.48f * side, 0.3f}, {0.05f, 0.05f, 0.05f, 1}, 5, 0, 0, 0, {0, 0, 0, 0.5f}});
        p.push_back({{0.5f, 0.2f, 5.5f, 0.8f}, {0.5f, 0.5f, 0.5f, 1}, 6, 0, 3, 0, {}});
    } else if (arg(4, 0) > 0) {
        p.push_back({{-1.8f, 2.6f, 5.6f, 0.9f}, {0.95f, 0.93f, 0.9f, 0.02f}, 0, 0, 1, 0});
        p.push_back({{0.6f, 2.5f, 6.0f, 0.8f}, {0.8f, 0.95f, 0.95f, 0.f}, 0, 0, 2, 0});
        p.push_back({{2.6f, 2.5f, 4.8f, 1.0f}, {0.75f, 0.3f, 0.12f, 1.f}, 1, 0, 0, 0});
        p.push_back({{2.6f, 2.5f, 4.8f, 0.95f}, {1, 1, 1, 1}, 0, 1, 0, 0});
        p.push_back({{4.7f, 2.2f, 3.0f, 0.7f}, {0.5f, 0.5f, 0.5f, 1}, 3, 0, 3, 0});
        p.push_back({{-3.9f, 2.4f, 4.4f, 0.8f}, {0.1f, 0.45f, 0.42f, 1}, 2, 0, 0, 0});
    }
    const std::string file = argc > 2 ? argv[2] : "";
    const bool json = file.ends_with(".json");
    if (json) engine.scene().load(file); else engine.scene().setScene(t, e, p);
    engine.setQuality(Quality::Ultra);
    engine.setOutputSize(static_cast<uint32_t>(arg(json ? 4 : 6, 480)), static_cast<uint32_t>(arg(json ? 5 : 7, 480)));
    const uint32_t want = static_cast<uint32_t>(arg(3, 24));
    while (engine.status().sample < want && !engine.status().failed) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    auto pic = engine.capture();
    std::FILE* f = std::fopen(argc > 1 ? argv[1] : "out.ppm", "wb");
    if (!f) return 1;
    std::fprintf(f, "P6\n%u %u\n255\n", pic.width, pic.height);
    for (size_t i = 0; i < pic.rgba.size(); i += 4) std::fwrite(&pic.rgba[i], 1, 3, f);
    std::fclose(f);
}
