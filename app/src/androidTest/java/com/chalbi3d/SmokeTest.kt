package com.chalbi3d

import android.provider.MediaStore
import androidx.compose.ui.test.*
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test

private const val LIMIT_MS = 400_000L

/** Needs a device or emulator with Vulkan compute. The long limits are for emulators without hardware acceleration. */
class SmokeTest {
    @get:Rule val rule = createAndroidComposeRule<MainActivity>()

    private fun waitForPicture() = rule.waitUntil(LIMIT_MS) {
        rule.onAllNodes(hasText("Pass 0", substring = true) or hasText("Getting ready") or hasText("Opening scene", substring = true)).fetchSemanticsNodes().isEmpty()
    }

    @Test fun launchesAndRenders() = waitForPicture()

    @Test fun orbitThenRefines() {
        waitForPicture()
        rule.onNodeWithContentDescription("Orbit the camera").performTouchInput { swipeRight() }
        waitForPicture()
    }

    @Test fun switchesLandAndQuality() {
        rule.waitUntil(LIMIT_MS) { rule.onAllNodesWithText("Getting ready").fetchSemanticsNodes().isEmpty() }
        rule.onNodeWithText("Draft").performClick()
        rule.onNodeWithText("Land").performClick()
        for (land in listOf("Dunes", "Coast", "Ridges", "Island")) rule.onNodeWithText(land).performClick()
        waitForPicture()
    }

    @Test fun addsDesertShapesAndDust() {
        waitForPicture()
        rule.onNodeWithText("Shapes").performClick()
        rule.onNodeWithText("Add worm").performClick()
        for (dial in listOf("Mouth", "Teeth", "Rough skin", "Turn")) rule.onAllNodesWithContentDescription(dial).assertCountEquals(1)
        rule.onNodeWithContentDescription("Mouth").performScrollTo().performTouchInput { swipeLeft() }
        rule.onNodeWithText("Add walker").performScrollTo().performClick()
        rule.onNodeWithText("2. Walker").assertExists()
        rule.onAllNodesWithContentDescription("Mouth").assertCountEquals(0)
        rule.waitForIdle()
        waitForPicture()
        rule.onNodeWithText("Add rock").performScrollTo().performClick()
        rule.onNodeWithText("3. Rock").assertExists()
        rule.onNodeWithText("Delete shape").performScrollTo().performClick()
        rule.onNodeWithText("3. Rock").assertDoesNotExist()
        rule.onNodeWithText("Sky").performClick()
        rule.onNodeWithContentDescription("Dust").performScrollTo().performTouchInput { swipeRight() }
        rule.waitForIdle()
        waitForPicture()
    }

    @Test fun opensATemplateAndGoesBack() {
        waitForPicture()
        rule.onNodeWithText("Scenes").performClick()
        rule.onNodeWithText("Brick Florida").performScrollTo().performClick()
        rule.waitUntil(LIMIT_MS) { rule.onAllNodesWithText("Back to my scene").fetchSemanticsNodes().isNotEmpty() }
        rule.onNodeWithText("Shapes").performClick()
        rule.waitUntil(LIMIT_MS) { rule.onAllNodesWithText(". Florida", substring = true).fetchSemanticsNodes().isNotEmpty() }
        waitForPicture()
        rule.onNodeWithText("Scenes").performClick()
        rule.onNodeWithText("Back to my scene").performClick()
        rule.onNodeWithText("Shapes").performClick()
        rule.waitUntil(LIMIT_MS) { rule.onAllNodesWithText("Add a shape to place it over the land.").fetchSemanticsNodes().isNotEmpty() }
    }

    @Test fun exportsToGallery() {
        waitForPicture()
        val start = System.currentTimeMillis()
        rule.onNodeWithContentDescription("Save picture to gallery").performClick()
        rule.waitUntil(LIMIT_MS) { rule.onAllNodesWithText("Picture saved", substring = true).fetchSemanticsNodes().isNotEmpty() }
        rule.activity.contentResolver.query(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, arrayOf(MediaStore.Images.Media.SIZE),
            "${MediaStore.Images.Media.DISPLAY_NAME} LIKE 'Chalbi-%' AND ${MediaStore.Images.Media.DATE_ADDED} >= ?", arrayOf("${start / 1000 - 1}"), null).use {
            assertTrue(it != null && it.moveToFirst() && it.getLong(0) > 10_000)
        }
    }

    /** Repeated background trips recreate the surface; native memory must not climb with them. */
    @Test fun survivesBackgroundingWithoutLeaking() {
        waitForPicture()
        fun cycle(n: Int) = repeat(n) {
            rule.activityRule.scenario.moveToState(androidx.lifecycle.Lifecycle.State.CREATED)
            rule.activityRule.scenario.moveToState(androidx.lifecycle.Lifecycle.State.RESUMED)
        }
        cycle(3)
        val before = android.os.Debug.getNativeHeapAllocatedSize()
        cycle(10)
        waitForPicture()
        val growth = android.os.Debug.getNativeHeapAllocatedSize() - before
        assertTrue("native heap grew by $growth bytes", growth < 12_000_000)
    }
}
