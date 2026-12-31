// Writes the built-in template scenes as JSON:  make_templates ../app/src/main/assets/templates
// Everything stands on the generated land, so rerun this after changing the land generator.
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>

#include "../app/src/main/cpp/third_party/json.hpp"
#include "SceneManager.hpp"

using namespace chalbi;
using Vec = std::array<float, 3>;

namespace {
enum Type { Sphere, Box, Cone, Ring, Worm, Walker, Rock, Block, Brick, Column, Arch, Tower, Hero, Florida };
enum Material { Matte, Chrome, Glass, Stone, Glow };
enum Op { Add, Cut, Keep };
enum Land { Island, Coast, Ridges, Dunes };
constexpr float kPi = 3.14159265f;

constexpr Vec kWhite{.80f, .79f, .76f}, kSand{.62f, .43f, .25f}, kDark{.05f, .055f, .065f}, kBronze{.55f, .33f, .14f}, kGold{.95f, .66f, .22f}, kMarble{.74f, .73f, .70f};
constexpr Vec kRed{.62f, .03f, .02f}, kYellow{.86f, .52f, .02f}, kBlue{.02f, .13f, .52f}, kGreen{.03f, .32f, .07f}, kOrange{.82f, .22f, .02f}, kGrey{.30f, .32f, .34f}, kBrickWhite{.76f, .76f, .74f};

struct Maker {
    Scene s;
    std::shared_ptr<const Heightmap> map;
    Maker(Land land, uint32_t seed, float height, float rough = .5f, float erosion = .35f) {
        s.terrain = {land, seed, height, rough, erosion};
        map = generateHeightmap(s.terrain);
        if (land == Dunes) { s.env.water = false; s.env.dust = .35f; }
    }
    float ground(float x, float z) const {
        const float h = (map->sample(x, z) - kSeaLevel) * s.terrain.height;
        return s.env.water ? std::max(h, 0.f) : h;
    }
    void sky(float azimuth, float elevation, float clouds, float haze = .12f, float exposure = 1) {
        s.env.sunAzimuth = azimuth; s.env.sunElevation = elevation; s.env.clouds = clouds; s.env.haze = haze; s.env.exposure = exposure;
    }
    void camera(float yaw, float pitch, float distance, Vec target) { s.camera = {target, yaw, pitch, distance, .8f}; }
    void put(Type t, Vec at, float size, Vec color, Material m = Matte, std::array<float, 4> d = {}, Op op = Add, float rough = .02f) {
        s.primitives.push_back({{at[0], at[1], at[2], size}, {color[0], color[1], color[2], rough}, t, op, m, 0, {d[0], d[1], d[2], d[3]}});
    }
    /** Building shapes in world units: full width, height and depth. */
    void build(Type t, Vec at, float w, float h, float d, Vec color, Material m = Matte, float turn = 0, Op op = Add) {
        const float r = std::max({w, h, d}) / 2;
        put(t, at, r, color, m, {w / 2 / r, h / 2 / r, d / 2 / r, turn}, op);
    }
    void column(Vec at, float radius, float h, Vec color, Material m = Matte, float top = -1) {
        const float r = std::max({radius, h / 2, top});
        put(Column, at, r, color, m, {(top < 0 ? radius : top) / r, h / 2 / r, radius / r, 0});
    }
};

using Recipe = std::function<Maker()>;
const std::vector<std::pair<const char*, Recipe>> kTemplates = {
    {"worm_rising", [] {
        Maker m(Dunes, 7, 3.2f); m.sky(1.5f, .30f, .35f, .2f);
        const float turn = .7f;
        m.put(Worm, {0, m.ground(0, 0) - .1f, 0}, 1.7f, kSand, Stone, {1, 1, 1, turn}, Add, 1);
        for (float side : {-1.f, -.35f, .3f, .95f}) {
            const float x = std::sin(turn) * 5.6f + std::cos(turn) * side, z = std::cos(turn) * 5.6f - std::sin(turn) * side;
            m.put(Walker, {x, m.ground(x, z), z}, .3f, kDark, Matte, {0, 0, 0, turn}, Add, 1);
        }
        m.put(Rock, {-3.6f, m.ground(-3.6f, 3.2f), 3.2f}, .9f, kSand, Stone, {0, 0, 0, 1}, Add, 1);
        m.camera(.95f, .13f, 11.5f, {1.2f, 1.5f, 1.6f}); return m; }},
    {"twin_worms", [] {
        Maker m(Dunes, 21, 3.6f); m.sky(1.6f, .16f, .5f, .22f, 1.6f); m.s.env.dust = .5f;
        m.put(Worm, {-2.7f, m.ground(-2.7f, 0) - .1f, 0}, 1.6f, kSand, Stone, {1, 1, 1, 1.25f}, Add, 1);
        m.put(Worm, {3.1f, m.ground(3.1f, -1.6f) - .1f, -1.6f}, 1.25f, kSand, Stone, {.75f, 1, 1, -.55f}, Add, 1);
        for (float x : {.2f, .8f}) m.put(Walker, {x, m.ground(x, 4.6f), 4.6f}, .3f, kDark, Matte, {0, 0, 0, .2f}, Add, 1);
        m.camera(.2f, .14f, 13, {.3f, 1.6f, 0}); return m; }},
    {"desert_citadel", [] {
        Maker m(Dunes, 12, 1.8f); m.sky(-.9f, .32f, .25f, .25f); m.s.env.dust = .4f;
        const float y = -.5f; const Vec c{.60f, .40f, .23f};
        m.build(Block, {0, y, -1}, 8.4f, 1.9f, 5.4f, c);
        m.build(Block, {0, y, -1.4f}, 6.4f, 3.2f, 4.2f, c);
        m.build(Block, {0, y, -1.8f}, 4.2f, 4.7f, 3.0f, c);
        m.build(Block, {0, y, -2.1f}, 2.2f, 6.4f, 1.9f, c);
        m.build(Arch, {0, y, 1.75f}, 2.2f, 2.5f, .5f, c); m.build(Block, {0, y, 1.80f}, 1.5f, 2.0f, .1f, kDark);
        for (float x : {-4.1f, 4.1f}) { m.column({x, y, 1.5f}, .75f, 3.9f, c, Matte, .52f); m.put(Sphere, {x, y + 3.9f, 1.5f}, .52f, kGold, Chrome, {}, Add, .25f); }
        for (float x : {-3.1f, 3.1f}) m.column({x, y, -3.0f}, .55f, 5.6f, c, Matte, .30f);
        for (float x : {-1.5f, -.9f, 0.f, .9f, 1.5f}) m.build(Block, {x, y + 3.5f, -.32f}, .14f, .8f, .08f, kDark);
        for (float x : {-.5f, .7f, 1.2f}) m.put(Walker, {x, m.ground(x, 5.2f), 5.2f}, .27f, kDark, Matte, {0, 0, 0, .1f}, Add, 1);
        m.camera(.42f, .12f, 15, {0, 2.3f, 0}); return m; }},
    {"buried_giant", [] {
        Maker m(Dunes, 33, 2.8f); m.sky(1.9f, .22f, .45f, .22f, 1.1f);
        m.put(Hero, {0, m.ground(0, 0) - 2.9f, 0}, 3.4f, kSand, Stone, {1, 0, 0, .5f}, Add, 1);
        m.put(Rock, {2.9f, m.ground(2.9f, 2.4f) - .2f, 2.4f}, .8f, kSand, Stone, {0, 0, 0, 2}, Add, 1);
        m.build(Column, {-3.4f, m.ground(-3.4f, 1.5f) - .5f, 1.5f}, .9f, 2.0f, .9f, kSand, Stone);
        m.build(Column, {-4.6f, m.ground(-4.6f, -.4f) - .5f, -.4f}, .9f, 3.1f, .9f, kSand, Stone);
        for (float x : {1.3f, 1.8f}) m.put(Walker, {x, m.ground(x, 4.4f), 4.4f}, .26f, kDark, Matte, {0, 0, 0, .4f}, Add, 1);
        m.camera(.75f, .10f, 13, {-.3f, 2.1f, 0}); return m; }},
    {"red_planet_base", [] {
        Maker m(Dunes, 5, 1.2f); m.sky(1.1f, .42f, .0f, .3f); m.s.env.dust = .45f;
        const float y = m.ground(0, 0) + .05f;
        auto dome = [&](float x, float z, float r) { m.column({x, y - .4f, z}, r * 1.12f, .75f, kWhite); m.put(Sphere, {x, y + .30f, z}, r, {.75f, .92f, .95f}, Glass, {}, Add, 0); m.put(Cone, {x, y + .30f + r * .38f, z}, r * .42f, kGreen); };
        dome(0, 0, 1.9f); dome(-4.0f, 1.0f, 1.2f); dome(3.7f, 1.6f, 1.1f);
        m.build(Block, {-2.2f, y, .5f}, 2.2f, .55f, .5f, kWhite, Matte, .24f); m.build(Block, {2.1f, y, .9f}, 1.9f, .55f, .5f, kWhite, Matte, -.4f);
        m.column({-5.6f, y - .5f, -4.2f}, 1.5f, .75f, kGrey); // launch pad and rocket
        m.column({-5.6f, y + .3f, -4.2f}, .52f, 3.6f, kWhite); m.put(Cone, {-5.6f, y + 4.4f, -4.2f}, .52f, kRed);
        for (float a : {0.f, 1.5708f}) m.build(Block, {-5.6f, y + .25f, -4.2f}, 1.9f, .8f, .08f, kRed, Matte, a + .5f);
        for (float x : {4.2f, 5.6f}) m.build(Block, {x, y + .35f, -2.6f}, 1.2f, .06f, 2.0f, {.02f, .05f, .22f}, Chrome, .3f);
        for (float x : {4.2f, 5.6f}) m.column({x, y - .3f, -2.6f}, .06f, .65f, kGrey);
        m.camera(.35f, .24f, 15, {0, 1.0f, -.6f}); return m; }},

    {"brick_florida", [] {
        Maker m(Island, 7, .5f); m.sky(.9f, .75f, .35f);
        m.build(Brick, {0, 0, 0}, 8.0f, .96f, 3.2f, kBrickWhite);
        m.build(Brick, {0, .96f, -.2f}, 6.8f, .48f, .8f, kYellow);
        m.put(Florida, {0, 1.44f, -.2f}, 3.1f, {.05f, .45f, .10f}, Matte);
        for (float x : {-4.6f, 4.6f}) { m.build(Brick, {x, 0, .6f}, .4f, 2.88f, .4f, {.35f, .16f, .05f}); m.build(Brick, {x, 2.88f, .6f}, 1.6f, .48f, 1.6f, kGreen); m.build(Brick, {x, 3.36f, .6f}, .8f, .48f, .8f, kGreen); }
        m.build(Brick, {-2.8f, .96f, 1.4f}, .8f, .48f, .4f, kOrange); m.build(Brick, {2.8f, .96f, 1.4f}, .8f, .48f, .4f, kOrange);
        m.camera(.26f, .10f, 15.5f, {0, 3.7f, 0}); return m; }},
    {"brick_castle", [] {
        Maker m(Island, 11, .6f); m.sky(.8f, .6f, .5f);
        m.build(Brick, {0, 0, 0}, 9.6f, .48f, 9.6f, kGreen);
        const float y = .48f;
        for (float x : {-3.2f, 3.2f}) for (float z : {-3.2f, 3.2f}) {
            m.build(Brick, {x, y, z}, 1.6f, 3.84f, 1.6f, kGrey); m.build(Brick, {x, y + 3.84f, z}, 2.0f, .48f, 2.0f, kBrickWhite);
            m.put(Cone, {x, y + 5.32f, z}, 1.0f, x < 0 ? kRed : kBlue);
        }
        for (float x : {-3.2f, 3.2f}) m.build(Brick, {x, y, 0}, .8f, 2.4f, 4.8f, kGrey);
        m.build(Brick, {0, y, -3.2f}, 4.8f, 2.4f, .8f, kGrey);
        for (float x : {-1.8f, 1.8f}) m.build(Brick, {x, y, 3.2f}, 1.2f, 2.4f, .8f, kGrey);
        m.build(Brick, {0, y + 1.92f, 3.2f}, 2.4f, .96f, .8f, kYellow);
        m.build(Brick, {0, y, -.4f}, 3.2f, 3.84f, 2.8f, kBrickWhite); m.build(Brick, {0, y + 3.84f, -.4f}, 2.4f, 1.92f, 2.0f, kYellow);
        m.build(Brick, {0, y + 5.76f, -.4f}, 1.6f, .96f, 1.2f, kRed);
        m.build(Brick, {0, y, 1.02f}, .8f, 1.44f, .4f, {.25f, .10f, .03f});
        m.camera(.5f, .32f, 16.5f, {0, 2.6f, 0}); return m; }},
    {"brick_city", [] {
        Maker m(Island, 9, .5f); m.sky(.6f, .55f, .4f);
        m.build(Brick, {0, 0, 0}, 11.2f, .48f, 11.2f, kGrey);
        const Vec colors[] = {kRed, kYellow, kBlue, kBrickWhite, kOrange, kGreen};
        const float tall[4][4] = {{4.32f, 6.72f, 5.28f, 3.36f}, {2.88f, 7.68f, 3.84f, 5.76f}, {3.36f, 1.92f, 4.80f, 2.40f}, {1.44f, 2.88f, .96f, 1.92f}};
        for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++)
            m.build(Brick, {-4.2f + 2.8f * i, .48f, -4.2f + 2.8f * j}, i % 2 ? 1.6f : 2.0f, tall[j][i], j % 2 ? 2.0f : 1.6f, colors[(i * 2 + j * 3 + i * j) % 6]);
        for (int k : {0, 1, 3}) m.build(Brick, {-4.2f + 2.8f * k, .48f + tall[0][k], -4.2f}, .8f, .96f, .8f, colors[(k + 4) % 6]);
        m.build(Brick, {-1.4f, .48f + 7.68f, -1.4f}, .8f, 1.44f, .8f, kBrickWhite);
        m.camera(.55f, .34f, 19.5f, {0, 3.5f, 0}); return m; }},
    {"brick_rainbow", [] {
        Maker m(Dunes, 7, 1.0f); m.sky(.7f, .8f, .5f); m.s.env.dust = 0;
        const Vec colors[] = {{.35f, .03f, .42f}, kBlue, kGreen, kYellow, kOrange, kRed};
        for (int side : {-1, 1}) for (int i = 0; i < 6; i++) m.build(Brick, {side * (1.0f + .8f * i), -.4f, 0}, .8f, 2.4f + .96f * i, 1.6f, colors[i]);
        const float base = -.4f;
        for (int i = 0; i < 6; i++) m.build(Brick, {0, base + 2.4f + .96f * i, 0}, 2.8f + 1.6f * i, .96f, 1.6f, colors[i]);
        for (float x : {-5.6f, 5.6f}) m.build(Brick, {x, -.4f, .6f}, 2.4f, 1.44f, 2.8f, kBrickWhite);
        m.camera(.35f, .14f, 17, {0, 3.0f, 0}); return m; }},

    {"hall_of_heroes", [] {
        Maker m(Island, 7, .6f); m.sky(.7f, .5f, .45f);
        m.build(Block, {0, 0, 0}, 13, .35f, 9, kMarble); m.build(Block, {0, .35f, -.6f}, 10.6f, .3f, 5.6f, kMarble);
        const float y = .65f;
        m.build(Block, {0, y, -1.6f}, 9.6f, 2.3f, 3.0f, kWhite);
        m.column({0, y, -1.4f}, 2.5f, 3.2f, kWhite); m.put(Sphere, {0, y + 3.2f, -1.4f}, 2.3f, kGold, Chrome, {}, Add, .22f); m.column({0, y + 5.2f, -1.4f}, .22f, 1.7f, kGold, Chrome, .03f);
        for (int i = 0; i < 6; i++) m.column({-2.5f + i, y, 1.5f}, .20f, 2.7f, kMarble, Matte, .17f);
        m.build(Block, {0, y + 2.7f, .8f}, 6.0f, .5f, 2.0f, kWhite);
        m.build(Block, {0, y, .0f}, 1.4f, 2.1f, .7f, {.03f, .10f, .22f});
        for (float x : {-4.9f, 4.9f}) { m.build(Tower, {x, y, -1.6f}, 1.7f, 6.4f, 1.7f, kWhite); }
        const Vec cape[] = {kBlue, kRed, kGreen, kGold};
        for (int i = 0; i < 4; i++) { const float x = -4.8f + 3.2f * i; m.build(Block, {x, .35f, 3.5f}, .9f, .7f, .9f, kGrey); m.put(Hero, {x, 1.05f, 3.5f}, .85f, cape[i], i == 3 ? Chrome : Matte, {i % 2 ? 1.f : 0.f, 0, 0, .25f}, Add, .2f); }
        m.build(Block, {0, .02f, 5.6f}, 3.4f, .2f, 2.6f, kMarble);
        m.camera(.38f, .16f, 17, {0, 2.7f, 0}); return m; }},
    {"circle_of_champions", [] {
        Maker m(Ridges, 7, 2.2f); m.sky(1.3f, .35f, .5f, .2f, 1.05f);
        const float y = m.ground(0, 0) + .9f;
        m.column({0, y - 3, 0}, 4.6f, 3, kGrey); m.column({0, y, 0}, 3.9f, .25f, kMarble);
        const Vec c[] = {kRed, kBlue, kGold, kGreen, {.35f, .03f, .42f}, kBronze, kOrange};
        for (int i = 0; i < 7; i++) { const float a = .5f + (i - 3) * .40f, r = 3.5f; m.put(Hero, {std::sin(a) * r - .3f, y + .25f, std::cos(a) * r - .6f}, i == 3 ? 1.15f : .95f, c[i], i % 3 == 2 ? Chrome : Matte, {i % 2 ? 1.f : 0.f, 0, 0, a}, Add, .18f); }
        m.column({-.3f, y + .25f, -1.5f}, .5f, 5.2f, kMarble, Matte, .32f); m.put(Sphere, {-.3f, y + 6.0f, -1.5f}, .62f, {1, .72f, .30f}, Glow);
        m.camera(.5f, .16f, 13.5f, {0, y + 2.1f, 0}); return m; }},
    {"sky_fortress", [] {
        Maker m(Coast, 7, 3.0f); m.sky(1.2f, .3f, .55f, .3f, 1.05f);
        const float y = 4.6f;
        m.column({0, y - 2.6f, 0}, .5f, 2.6f, kGrey, Matte, 3.6f); // hull widens upward
        m.column({0, y, 0}, 3.9f, .4f, kWhite); m.column({0, y + .12f, 0}, 3.98f, .13f, {.05f, .45f, 1}, Glow);
        m.build(Tower, {0, y + .4f, -.4f}, 1.7f, 4.6f, 1.7f, kWhite);
        for (float a : {.4f, 2.5f, 4.6f}) m.build(Tower, {std::sin(a) * 2.2f, y + .4f, std::cos(a) * 2.2f}, 1.0f, 2.4f, 1.0f, kGrey, Matte, a);
        for (float a : {1.45f, 3.55f, 5.65f}) m.put(Sphere, {std::sin(a) * 2.4f, y + .4f, std::cos(a) * 2.4f}, .75f, {.7f, .9f, 1}, Glass, {}, Add, 0);
        m.put(Sphere, {0, y - 2.8f, 0}, .55f, {.05f, .45f, 1}, Glow);
        for (float x : {-6.4f, 6.6f}) { m.column({x, y - 1.2f, 1}, .25f, .8f, kGrey, Matte, 1.1f); m.column({x, y - .4f, 1}, 1.1f, .2f, kWhite); m.build(Tower, {x, y - .2f, 1}, .7f, 1.8f, .7f, kWhite); }
        m.camera(.6f, .06f, 19, {0, 3.9f, 0}); return m; }},

    {"floating_isles", [] {
        Maker m(Island, 23, 2.4f); m.sky(1.0f, .45f, .6f, .22f);
        const std::array<float, 4> at[] = {{0, 5.2f, 0, 2.1f}, {-4.7f, 3.9f, 1.4f, 1.3f}, {4.5f, 4.3f, .6f, 1.4f}, {1.9f, 2.8f, 3.6f, .9f}};
        for (const auto& a : at) {
            m.column({a[0], a[1] - a[3] * 1.5f, a[2]}, a[3] * .06f, a[3] * 1.5f, kSand, Stone, a[3]);
            m.column({a[0], a[1], a[2]}, a[3] * 1.04f, .16f, {.10f, .24f, .04f});
        }
        m.build(Tower, {0, 5.36f, -.5f}, .9f, 2.6f, .9f, kWhite); m.build(Arch, {0, 5.36f, .9f}, 1.2f, 1.2f, .3f, kMarble);
        for (const Vec& t : {Vec{-1.2f, 5.36f, .4f}, Vec{1.3f, 5.36f, -.2f}, Vec{-4.9f, 4.06f, 1.2f}, Vec{-4.1f, 4.06f, 1.9f}, Vec{4.9f, 4.46f, .3f}, Vec{2.1f, 2.96f, 3.5f}}) {
            m.column(t, .07f, .4f, {.20f, .09f, .03f}); m.put(Cone, {t[0], t[1] + .85f, t[2]}, .5f, {.04f, .20f, .05f});
        }
        m.put(Hero, {4.1f, 4.46f, .9f}, .45f, kGold, Chrome, {1, 0, 0, .4f}, Add, .15f);
        m.camera(.4f, .10f, 17, {0, 4.0f, 0}); return m; }},
    {"neon_city", [] {
        Maker m(Island, 4, .4f); m.sky(2.6f, -.02f, .35f, .25f, 2.3f);
        m.build(Block, {0, 0, 0}, 13, .3f, 11, kDark);
        const float tall[3][5] = {{5.2f, 7.4f, 9.2f, 6.6f, 4.8f}, {3.6f, 5.4f, 4.2f, 7.0f, 3.4f}, {2.2f, 3.2f, 1.8f, 2.6f, 3.0f}};
        for (int j = 0; j < 3; j++) for (int i = 0; i < 5; i++) m.build(Tower, {-4.8f + 2.4f * i, .3f, -3.4f + 3.0f * j}, 1.6f, tall[j][i], 1.5f, {.10f, .11f, .14f});
        const Vec pink{1, .01f, .16f}, cyan{.01f, .38f, .85f}, violet{.24f, .02f, 1};
        const Vec neon[] = {pink, cyan, violet};
        for (int i = 0; i < 4; i++) m.build(Block, {-3.6f + 2.4f * i, .3f, 3.4f}, .10f, .06f, 3.8f, neon[i % 3], Glow);
        m.build(Block, {0, .3f, 4.7f}, 11.4f, .06f, .10f, cyan, Glow); m.build(Block, {0, .3f, 1.1f}, 11.4f, .06f, .10f, pink, Glow);
        for (int i = 0; i < 3; i++) m.build(Block, {-2.4f + 2.4f * i, 1.2f + .5f * i, .39f}, .16f, 1.5f, .10f, neon[(i + 1) % 3], Glow);
        m.put(Sphere, {0, 9.5f, -3.4f}, .16f, pink, Glow);
        m.camera(.42f, .20f, 17.5f, {0, 3.4f, 0}); return m; }},
    {"the_portal", [] {
        Maker m(Ridges, 16, 3.0f); m.sky(2.2f, .06f, .5f, .3f, 1.7f);
        const float y = m.ground(0, 0) + .3f;
        m.column({0, y - 3, 0}, 3.6f, 3, kSand, Stone); m.column({0, y, 0}, 2.8f, .3f, kSand, Stone);
        m.build(Arch, {0, y + .3f, 0}, 4.0f, 5.0f, .8f, kSand, Stone, .4f);
        m.build(Arch, {0, y + .3f, 0}, 2.75f, 4.36f, .5f, {.02f, .28f, 1}, Glow, .4f);
        for (int i = 0; i < 6; i++) { const float a = .4f + (i < 3 ? -1.f : 1.f) * (.75f + .5f * (i % 3)); m.column({std::sin(a) * 3.1f, y, std::cos(a) * 3.1f}, .20f, 1.5f, kSand, Stone, .12f); m.put(Sphere, {std::sin(a) * 3.1f, y + 1.7f, std::cos(a) * 3.1f}, .17f, {.03f, .32f, 1}, Glow); }
        m.put(Walker, {.55f, y + .3f, 1.5f}, .34f, kDark, Matte, {0, 0, 0, .4f}, Add, 1);
        m.camera(.62f, .12f, 11.5f, {0, y + 2.1f, 0}); return m; }},
    {"crystal_island", [] {
        Maker m(Island, 15, 1.4f); m.sky(1.4f, .28f, .4f, .15f, 1.1f);
        const std::array<float, 5> c[] = {{0, 0, .62f, 5.4f, 0}, {-1.3f, .7f, .45f, 3.6f, 1}, {1.4f, .4f, .48f, 4.0f, 2}, {.4f, 1.8f, .36f, 2.3f, 1}, {-2.6f, -.6f, .36f, 2.6f, 2}, {2.8f, -.7f, .34f, 2.7f, 0}, {-.6f, -1.8f, .5f, 4.4f, 2}, {2.2f, 2.2f, .26f, 1.5f, 1}, {-2.0f, 2.3f, .28f, 1.7f, 0}};
        const Vec tint[] = {{.35f, .85f, 1}, {.80f, .45f, 1}, {.40f, 1, .75f}};
        for (const auto& k : c) { const float y = m.ground(k[0], k[1]) - .3f; const Vec t = tint[static_cast<int>(k[4])]; m.column({k[0], y, k[1]}, k[2], k[3] * .8f, t, Glass, k[2] * .8f); m.column({k[0], y + k[3] * .8f, k[1]}, k[2] * .8f, k[3] * .28f, t, Glass, .02f); }
        for (const Vec& g : {Vec{-.7f, 0, 1.6f}, Vec{1.7f, 0, 1.5f}, Vec{-1.7f, 0, -.2f}}) m.put(Sphere, {g[0], m.ground(g[0], g[2]) + .12f, g[2]}, .2f, {.35f, .8f, 1}, Glow);
        m.camera(.5f, .13f, 12.5f, {0, 2.0f, 0}); return m; }},
    {"ice_palace", [] {
        Maker m(Ridges, 8, 5.2f, .6f); m.sky(1.0f, .35f, .45f, .2f);
        const float y = 2.3f; const Vec ice{.72f, .90f, 1}, snow{.80f, .85f, .92f};
        m.column({0, y - 5, 0}, 4.6f, 5, snow, Matte, 4.0f);
        m.build(Block, {0, y, -.6f}, 4.4f, 1.8f, 2.6f, snow);
        const std::array<float, 4> t[] = {{0, -.8f, .85f, 4.6f}, {-2.3f, .5f, .55f, 3.0f}, {2.3f, .5f, .55f, 3.0f}, {-1.3f, -1.9f, .5f, 3.8f}, {1.3f, -1.9f, .5f, 3.8f}, {-3.2f, -1.2f, .4f, 2.2f}, {3.2f, -1.2f, .4f, 2.2f}};
        for (const auto& a : t) { m.column({a[0], y, a[1]}, a[2], a[3], snow, Matte, a[2] * .8f); m.column({a[0], y + a[3], a[1]}, a[2] * 1.15f, a[2] * 3.6f, ice, Glass, .02f); }
        m.build(Arch, {0, y, 1.0f}, 1.5f, 1.9f, .5f, ice, Chrome); m.build(Block, {0, y, .72f}, 1.0f, 1.5f, .1f, {.03f, .16f, .36f});
        m.camera(.35f, .12f, 14.5f, {0, y + 2.2f, 0}); return m; }},
    {"stone_circle", [] {
        Maker m(Island, 7, 1.0f, .1f, 1); m.sky(1.9f, .16f, .55f, .22f, 1.5f);
        const float cx = 0, cz = 0;
        for (int i = 0; i < 10; i++) { const float a = i * kPi / 5, x = cx + std::sin(a) * 3, z = cz + std::cos(a) * 3; m.build(Block, {x, m.ground(cx, cz) - .5f, z}, .85f, 2.9f, .5f, kSand, Stone, a); }
        for (int i : {0, 2, 3, 6, 8}) { const float a = (i + .5f) * kPi / 5, r = 3 * std::cos(kPi / 10); m.build(Block, {cx + std::sin(a) * r, m.ground(cx, cz) + 2.4f, cz + std::cos(a) * r}, 2.5f, .42f, .55f, kSand, Stone, a); }
        for (float s : {-1.f, 1.f}) m.build(Block, {cx + .7f * s, m.ground(cx, cz) - .4f, cz - .6f}, .8f, 3.5f, .5f, kSand, Stone, .1f);
        m.build(Block, {cx, m.ground(cx, cz) + 3.1f, cz - .6f}, 2.6f, .45f, .6f, kSand, Stone, .1f);
        m.build(Block, {cx, m.ground(cx, cz) - .1f, cz + .9f}, 1.5f, .5f, .8f, kSand, Stone, .3f);
        m.camera(.45f, .15f, 12, {cx, 1.7f, cz}); return m; }},
    {"lost_temple", [] {
        Maker m(Island, 31, 2.2f); m.sky(.9f, .5f, .5f, .28f);
        const float y = m.ground(0, 0) - 1.2f;
        for (int i = 0; i < 6; i++) m.build(Block, {0, y, 0}, 7.4f - 1.05f * i, 1.7f + .75f * i, 7.4f - 1.05f * i, kSand, Stone);
        m.build(Block, {0, y, 0}, 1.7f, 1.7f + 4.5f, 1.7f, kSand, Stone); m.build(Block, {0, y + 6.2f, 0}, 2.1f, .25f, 2.1f, kSand, Stone);
        for (int i = 0; i < 6; i++) m.build(Block, {0, y, 1.9f - .53f * i + 1.95f}, 1.3f, 1.25f + .75f * i, 1.1f, {.42f, .36f, .27f}); // stairs
        m.build(Block, {0, y + 5.45f, .84f}, .6f, .65f, .1f, kDark);
        for (float x : {-2.6f, 2.6f}) { const float g = m.ground(x, 5.0f); m.column({x, g - .3f, 5.0f}, .28f, 1.7f, kSand, Stone); m.put(Sphere, {x, g + 1.6f, 5.0f}, .24f, {1, .45f, .10f}, Glow); }
        m.put(Sphere, {0, y + 7.0f, 0}, .42f, kGold, Chrome, {}, Add, .08f);
        m.camera(.45f, .22f, 15.5f, {0, 2.0f, 0}); return m; }},
    {"lighthouse_point", [] {
        Maker m(Coast, 7, 2.2f); m.sky(2.3f, .10f, .55f, .28f, 1.6f);
        float x = 0, z = 0, best = -1; // the highest spot near the shore
        for (float a = -4; a <= 4; a += .25f) for (float b = -2; b <= 5; b += .25f) if (const float g = m.ground(a, b); g > best && g < .75f) { best = g; x = a; z = b; }
        const float y = best - .2f;
        m.column({x, y - 1, z}, 1.7f, 1.25f, kGrey);
        const float r[] = {.80f, .73f, .66f, .59f, .52f, .45f};
        for (int i = 0; i < 5; i++) m.column({x, y + .2f + .85f * i, z}, r[i], .85f, i % 2 ? kRed : kWhite, Matte, r[i + 1]);
        const float top = y + .2f + 4.25f;
        m.column({x, top, z}, .72f, .14f, kDark); m.column({x, top + .14f, z}, .36f, .7f, {.95f, .97f, 1}, Glass); m.put(Sphere, {x, top + .48f, z}, .22f, {1, .78f, .35f}, Glow);
        m.column({x, top + .84f, z}, .55f, .5f, kRed, Matte, .04f);
        m.build(Block, {x - 1.0f, y + .25f, z + .9f}, 1.1f, .7f, .8f, kWhite, Matte, .4f); m.put(Ring, {x + 1.1f, y + .3f, z + 1.0f}, .22f, kOrange);
        for (float s : {-1.9f, 2.0f}) m.put(Rock, {x + s, std::max(m.ground(x + s, z + 1.6f), 0.f) - .1f, z + 1.6f}, .55f, kSand, Stone, {0, 0, 0, s}, Add, 1);
        m.camera(.6f, .10f, 12, {x, 2.6f, z}); return m; }},
};
} // namespace

int main(int argc, char** argv) {
    const std::filesystem::path out = argc > 1 ? argv[1] : "templates";
    std::filesystem::create_directories(out);
    for (const auto& [name, recipe] : kTemplates) {
        const Scene s = recipe().s;
        if (s.primitives.size() > kMaxPrimitives) { std::fprintf(stderr, "%s has %zu objects\n", name, s.primitives.size()); return 1; }
        auto tidy = [](double v) { return std::round(v * 1000) / 1000; };
        nlohmann::json objects = nlohmann::json::array();
        for (const auto& p : s.primitives)
            objects.push_back({{"type", p.type}, {"op", p.boolOp}, {"material", p.materialId}, {"radius", tidy(p.positionRadius[3])}, {"roughness", tidy(p.colorRough[3])},
                               {"position", {tidy(p.positionRadius[0]), tidy(p.positionRadius[1]), tidy(p.positionRadius[2])}},
                               {"color", {tidy(p.colorRough[0]), tidy(p.colorRough[1]), tidy(p.colorRough[2])}},
                               {"detail", {tidy(p.detail[0]), tidy(p.detail[1]), tidy(p.detail[2]), tidy(p.detail[3])}}});
        const auto& t = s.terrain; const auto& e = s.env; const auto& c = s.camera;
        const nlohmann::json j = {{"format", "chalbi-scene"}, {"schemaVersion", kSceneVersion}, {"objects", objects},
            {"terrain", {{"preset", t.preset}, {"seed", t.seed}, {"height", tidy(t.height)}, {"roughness", tidy(t.roughness)}, {"erosion", tidy(t.erosion)}}},
            {"environment", {{"sunAzimuth", tidy(e.sunAzimuth)}, {"sunElevation", tidy(e.sunElevation)}, {"haze", tidy(e.haze)}, {"clouds", tidy(e.clouds)}, {"exposure", tidy(e.exposure)}, {"water", e.water}, {"dust", tidy(e.dust)}}},
            {"camera", {{"target", {tidy(c.target[0]), tidy(c.target[1]), tidy(c.target[2])}}, {"yaw", tidy(c.yaw)}, {"pitch", tidy(c.pitch)}, {"distance", tidy(c.distance)}, {"fov", tidy(c.fov)}}}};
        std::ofstream(out / (std::string(name) + ".json")) << j.dump() << '\n';
        std::printf("%-20s %2zu objects\n", name, s.primitives.size());
    }
}
