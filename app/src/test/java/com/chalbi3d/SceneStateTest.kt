package com.chalbi3d

import com.chalbi3d.engine.*
import org.junit.Assert.assertEquals
import org.junit.Test

class SceneStateTest {
    @Test fun packingRoundTrips() {
        val s = SceneState(Land.Dunes, SceneState.MAX_SEED, 2f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, false, listOf(
            SolidObject(Shape.Ring, Op.Keep, Finish.Rock, 1f, 2f, 3f, 4f, listOf(0.1f, 0.2f, 0.3f), 0.9f),
            SolidObject(Shape.Box, Op.Cut),
        ))
        assertEquals(s, SceneState.unpack(s.pack()))
        assertEquals(SceneState(), SceneState.unpack(SceneState().pack()))
    }
}
