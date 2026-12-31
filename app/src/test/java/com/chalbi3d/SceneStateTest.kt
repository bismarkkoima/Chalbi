package com.chalbi3d

import com.chalbi3d.engine.*
import com.chalbi3d.ui.WIRE_GRID
import com.chalbi3d.ui.groundHeight
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File

class SceneStateTest {
    @Test fun packingRoundTrips() {
        val s = SceneState(Land.Dunes, SceneState.MAX_SEED, 2f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, false, 0.8f, listOf(
            SolidObject(Shape.Ring, Op.Keep, Finish.Rock, 1f, 2f, 3f, 4f, listOf(0.1f, 0.2f, 0.3f), 0.9f),
            SolidObject(Shape.Box, Op.Cut),
            SolidObject(Shape.Worm, finish = Finish.Rock, a = .25f, b = .5f, c = .75f, turn = -1f),
        ))
        assertEquals(s, SceneState.unpack(s.pack()))
        assertEquals(SceneState(), SceneState.unpack(SceneState().pack()))
    }

    @Test fun everyTemplateHasASceneAndAPicture() {
        val files = templateGroups.flatMap { it.second }.map { it.file }
        assertEquals(20, files.toSet().size)
        val shipped = File("src/main/assets/templates").list()!!.toSet()
        assertEquals(files.flatMap { listOf("$it.json", "$it.webp") }.toSet(), shipped)
        assertTrue(shipped.all { File("src/main/assets/templates", it).length() > 500 })
    }

    @Test fun creaturesStandOnTheGround() {
        val slope = FloatArray(WIRE_GRID * WIRE_GRID) { (it % WIRE_GRID) * 20f / (WIRE_GRID - 1) - 10 } // height equals x
        assertEquals(3.3f, groundHeight(slope, 3.3f, -4f, true), .001f)
        assertEquals(-5f, groundHeight(slope, -5f, 2f, false), .001f)
        assertEquals(0f, groundHeight(slope, -5f, 2f, true), 0f) // on the sea, not under it
        assertEquals(10f, groundHeight(slope, 10f, 10f, false), .01f)
        assertEquals(0f, groundHeight(null, 1f, 1f, true), 0f)
    }
}
