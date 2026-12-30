package com.chalbi3d.engine

import android.graphics.Bitmap
import android.view.Surface
import java.util.concurrent.locks.ReentrantReadWriteLock
import kotlin.concurrent.read
import kotlin.concurrent.write

enum class CameraMove { Orbit, Pan, Zoom, Raise, Reset }
enum class Quality { Draft, Balanced, Ultra }

class RenderStatus(val sample: Int, val samples: Int, val tiles: Int, val gpuMs: Float, val failed: Boolean)

/**
 * The only way into the native engine. Calls may come from any thread; close() waits for
 * calls in flight, and calls after it do nothing.
 */
class ChalbiNativeBridge private constructor() : AutoCloseable {
    private val lock = ReentrantReadWriteLock()
    private var handle = 0L

    private inline fun <T> with(fallback: T, block: (Long) -> T): T =
        lock.read { if (handle == 0L) fallback else block(handle) }

    fun setSurface(surface: Surface?) = with(Unit) { nativeSetSurface(it, surface) }
    fun move(kind: CameraMove, dx: Float = 0f, dy: Float = 0f) = with(Unit) { nativeOnTouchDelta(it, kind.ordinal, dx, dy) }
    fun setInteractive(on: Boolean) = with(Unit) { nativeSetInteractive(it, on) }
    fun setQuality(q: Quality) = with(Unit) { nativeSetRenderMode(it, q.ordinal) }
    fun setPaused(on: Boolean) = with(Unit) { nativeSetPaused(it, on) }
    fun setCrop(left: Float, top: Float, right: Float, bottom: Float) = with(Unit) { nativeSetCrop(it, left, top, right, bottom) }

    /** Slow when the terrain's shape changes. Keep it off the main thread. */
    fun setScene(scene: SceneState) = with(Unit) { nativeSetScene(it, scene.pack()) }
    fun scene(): SceneState = with(SceneState()) { SceneState.unpack(nativeGetScene(it)) }
    fun camera(aspect: Float): FloatArray? = with(null) { nativeGetCamera(it, aspect) }
    fun heights(n: Int): FloatArray? = with(null) { nativeGetHeights(it, n) }
    fun status(): RenderStatus? = with(null) {
        nativeGetStatus(it).let { s -> RenderStatus(s[0].toInt(), s[1].toInt(), s[2].toInt(), s[3], s[4] > 0f) }
    }
    fun error(): String = with("") { nativeGetError(it) }
    fun diagnostics(): String = with("") { nativeGetDiagnostics(it) }
    fun capture(maxSide: Int = 0): Bitmap? = with(null) {
        nativeCapture(it, maxSide)?.let { p -> Bitmap.createBitmap(p, 2, p[0], p[0], p[1], Bitmap.Config.ARGB_8888) }
    }
    fun save(path: String) = with(Unit) { nativeSave(it, path) }
    fun load(path: String) = with(Unit) { nativeLoad(it, path) }

    override fun close() = lock.write {
        if (handle != 0L) nativeDestroy(handle)
        handle = 0L
    }

    private external fun nativeCreate(validation: Boolean): Long
    private external fun nativeCreateError(): String
    private external fun nativeDestroy(h: Long)
    private external fun nativeSetSurface(h: Long, surface: Surface?)
    private external fun nativeOnTouchDelta(h: Long, mode: Int, dx: Float, dy: Float)
    private external fun nativeSetInteractive(h: Long, on: Boolean)
    private external fun nativeSetRenderMode(h: Long, quality: Int)
    private external fun nativeSetPaused(h: Long, on: Boolean)
    private external fun nativeSetCrop(h: Long, l: Float, t: Float, r: Float, b: Float)
    private external fun nativeSetScene(h: Long, packed: FloatArray)
    private external fun nativeGetScene(h: Long): FloatArray
    private external fun nativeGetCamera(h: Long, aspect: Float): FloatArray
    private external fun nativeGetHeights(h: Long, n: Int): FloatArray
    private external fun nativeGetStatus(h: Long): FloatArray
    private external fun nativeGetError(h: Long): String
    private external fun nativeGetDiagnostics(h: Long): String
    private external fun nativeCapture(h: Long, maxSide: Int): IntArray?
    private external fun nativeSave(h: Long, path: String)
    private external fun nativeLoad(h: Long, path: String)

    companion object {
        /** Throws IllegalStateException with a readable reason when this phone can't run the renderer. */
        fun create(validation: Boolean): ChalbiNativeBridge {
            try { System.loadLibrary("chalbi3d") } catch (e: UnsatisfiedLinkError) {
                throw IllegalStateException("Vulkan isn't available on this phone.", e)
            }
            return ChalbiNativeBridge().apply {
                handle = nativeCreate(validation)
                check(handle != 0L) { nativeCreateError() }
            }
        }
    }
}
