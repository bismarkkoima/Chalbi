package com.chalbi3d.engine

/** A ready-made scene. [file] names its scene and picture in assets/templates, written by native-tests/make_templates.cpp. */
data class Template(val file: String, val title: String)

val templateGroups = listOf(
    "Desert" to listOf(
        Template("worm_rising", "Worm Rising"), Template("twin_worms", "Twin Worms"), Template("desert_citadel", "Desert Citadel"),
        Template("buried_giant", "Buried Giant"), Template("red_planet_base", "Red Planet Base"),
    ),
    "Toy bricks" to listOf(
        Template("brick_florida", "Brick Florida"), Template("brick_castle", "Brick Castle"), Template("brick_city", "Brick City"),
        Template("brick_rainbow", "Brick Rainbow"),
    ),
    "Heroes" to listOf(
        Template("hall_of_heroes", "Hall of Heroes"), Template("circle_of_champions", "Circle of Champions"), Template("sky_fortress", "Sky Fortress"),
    ),
    "Imaginary worlds" to listOf(
        Template("neon_city", "Neon City"), Template("the_portal", "The Portal"), Template("floating_isles", "Floating Isles"),
        Template("crystal_island", "Crystal Island"), Template("ice_palace", "Ice Palace"), Template("stone_circle", "Stone Circle"),
        Template("lost_temple", "Lost Temple"), Template("lighthouse_point", "Lighthouse Point"),
    ),
)
