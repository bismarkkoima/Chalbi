package com.chalbi3d.engine

enum class Shape {
    Sphere, Box, Cone, Ring, Worm, Walker, Rock, Block, Brick, Column, Arch, Tower, Hero, Florida;

    /** Whether half width, height and depth are set one by one, as shares of the size. */
    val sized get() = this == Block || this == Brick || this == Arch || this == Tower
}
enum class Op(val label: String) { Add("Add"), Cut("Cut away"), Keep("Keep overlap") }
enum class Finish { Matte, Chrome, Glass, Rock, Glow }
enum class Land { Island, Coast, Ridges, Dunes }

data class SolidObject(
    val shape: Shape = Shape.Sphere, val op: Op = Op.Add, val finish: Finish = Finish.Matte,
    val x: Float = 0f, val y: Float = 2f, val z: Float = 0f, val size: Float = 1f,
    val color: List<Float> = listOf(0.75f, 0.30f, 0.12f), val roughness: Float = 0.02f,
    /**
     * 0 to 1, with a meaning for each shape. Worm: mouth, teeth, rough skin. Block, brick, arch and tower: width, height, depth.
     * Column: top, height, bottom. Hero: raised arm, then unused.
     */
    val a: Float = 0f, val b: Float = 0f, val c: Float = 0f,
    /** Worm and every later shape, in radians. */
    val turn: Float = 0f,
)

data class SceneState(
    val land: Land = Land.Island, val seed: Int = 7, val height: Float = 3.2f, val roughness: Float = 0.5f, val erosion: Float = 0.35f,
    val sunAzimuth: Float = 0.9f, val sunElevation: Float = 0.5f, val haze: Float = 0.12f, val clouds: Float = 0.45f,
    val exposure: Float = 1f, val water: Boolean = true, val dust: Float = 0f,
    val objects: List<SolidObject> = emptyList(),
) {
    /** Flat layout shared with jni_bridge.cpp: 12 scene values, then 15 per object. */
    fun pack(): FloatArray = buildList {
        addAll(listOf(land.ordinal.toFloat(), seed.toFloat(), height, roughness, erosion, sunAzimuth, sunElevation, haze, clouds, exposure, if (water) 1f else 0f, dust))
        for (o in objects) {
            addAll(listOf(o.shape.ordinal.toFloat(), o.op.ordinal.toFloat(), o.finish.ordinal.toFloat(), o.x, o.y, o.z, o.size))
            addAll(o.color); addAll(listOf(o.roughness, o.a, o.b, o.c, o.turn))
        }
    }.toFloatArray()

    companion object {
        const val MAX_OBJECTS = 32
        const val MAX_SEED = 999_999 // exact as a Float
        private const val HEADER = 12
        private const val STRIDE = 15

        fun unpack(v: FloatArray) = SceneState(
            Land.entries[v[0].toInt()], v[1].toInt(), v[2], v[3], v[4], v[5], v[6], v[7], v[8], v[9], v[10] > 0.5f, v[11],
            (HEADER until v.size step STRIDE).map { i ->
                SolidObject(Shape.entries[v[i].toInt()], Op.entries[v[i + 1].toInt()], Finish.entries[v[i + 2].toInt()],
                    v[i + 3], v[i + 4], v[i + 5], v[i + 6], listOf(v[i + 7], v[i + 8], v[i + 9]), v[i + 10],
                    v[i + 11], v[i + 12], v[i + 13], v[i + 14])
            },
        )
    }
}
