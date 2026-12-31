package com.chalbi3d.ui

import android.app.Application
import android.content.ContentValues
import android.graphics.Bitmap
import android.os.Environment
import android.os.PowerManager
import android.provider.MediaStore
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.geometry.Rect
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.chalbi3d.BuildConfig
import com.chalbi3d.engine.*
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File
import java.time.LocalDateTime
import java.time.format.DateTimeFormatter
import java.util.concurrent.Executors
import kotlin.math.cos
import kotlin.math.sin
import kotlin.random.Random

const val WIRE_GRID = 49

/** Height of the land, or of the sea over it, from a WIRE_GRID square of samples covering -10 to 10. */
fun groundHeight(heights: FloatArray?, x: Float, z: Float, water: Boolean): Float {
    if (heights == null || heights.size != WIRE_GRID * WIRE_GRID) return 0f
    fun cell(w: Float) = ((w + 10) / 20 * (WIRE_GRID - 1)).coerceIn(0f, WIRE_GRID - 1.001f)
    val u = cell(x); val v = cell(z); val i = u.toInt(); val j = v.toInt()
    fun row(r: Int) = heights[r * WIRE_GRID + i] * (1 - (u - i)) + heights[r * WIRE_GRID + i + 1] * (u - i)
    val land = row(j) * (1 - (v - j)) + row(j + 1) * (v - j)
    return if (water) maxOf(land, 0f) else land
}

enum class ViewMode(val label: String) { Picture("Picture"), Both("Picture + lines"), Lines("Lines") }

class StudioModel(app: Application) : AndroidViewModel(app) {
    var scene by mutableStateOf(SceneState()); private set
    var selected by mutableIntStateOf(-1); private set
    var quality by mutableStateOf(Quality.Balanced); private set
    var paused by mutableStateOf(false); private set
    var viewMode by mutableStateOf(ViewMode.Picture)
    var crop by mutableStateOf<Rect?>(null); private set
    var heights by mutableStateOf<FloatArray?>(null); private set
    /** Goes up whenever the camera moves, so the line overlay redraws. */
    var cameraTick by mutableIntStateOf(0); private set
    var message by mutableStateOf<String?>(null)
    var saved by mutableStateOf<List<String>>(emptyList()); private set
    var busy by mutableStateOf(false); private set
    /** True while another scene replaces this one; growing its land can take a few seconds. */
    var opening by mutableStateOf(false); private set
    var ready by mutableStateOf(false); private set
    var problem by mutableStateOf<String?>(null); private set

    private var foreground = false
    private var tooHot = false
    private val dir = File(app.filesDir, "scenes").apply { mkdirs() }
    private val beforeTemplate = File(app.filesDir, "before-template.json")
    /** The template as it was opened, to tell whether the user has changed it. */
    private var untouched: SceneState? = null
    var canGoBack by mutableStateOf(beforeTemplate.exists()); private set
    private val autosave = File(app.filesDir, "autosave.json")
    // One thread keeps engine commands in the order the user made them.
    private val commands = Executors.newSingleThreadExecutor()
    private val edits = Channel<SceneState>(Channel.CONFLATED)

    /** Null until the GPU is set up, which can take a few seconds on a first run. */
    var engine by mutableStateOf<ChalbiNativeBridge?>(null); private set

    init {
        viewModelScope.launch {
            // Not cancellable, so closing the app mid-setup can't leak the engine.
            val engine = withContext(NonCancellable + Dispatchers.Default) {
                try {
                    ChalbiNativeBridge.create(BuildConfig.DEBUG).also { if (autosave.exists()) runCatching { it.load(autosave.path) } }
                } catch (e: IllegalStateException) { problem = e.message; null }
            } ?: return@launch
            if (!isActive) { engine.close(); return@launch }
            this@StudioModel.engine = engine
            applyPause()
            adopt()
            ready = true
            for (s in edits) withContext(Dispatchers.Default) {
                val reshaped = !sameLand(s, engine.scene())
                engine.setScene(s)
                if (reshaped) heights = engine.heights(WIRE_GRID)
            }
        }
        refreshSaved()
    }

    private fun sameLand(a: SceneState, b: SceneState) =
        a.land == b.land && a.seed == b.seed && a.height == b.height && a.roughness == b.roughness && a.erosion == b.erosion

    private suspend fun adopt() {
        val e = engine ?: return
        scene = e.scene(); selected = -1
        heights = withContext(Dispatchers.Default) { e.heights(WIRE_GRID) }
        cameraTick++
    }

    private fun command(block: ChalbiNativeBridge.() -> Unit) {
        val e = engine ?: return
        commands.execute { runCatching { e.block() } }
    }

    // ---- Scene ----
    fun edit(change: (SceneState) -> SceneState) {
        if (!ready) return
        scene = change(scene)
        edits.trySend(scene)
    }
    fun pickLand(land: Land) = edit { it.copy(land = land, water = land != Land.Dunes, dust = if (land == Land.Dunes) .35f else 0f) }
    fun newSeed() = edit { it.copy(seed = Random.nextInt(1, SceneState.MAX_SEED)) }

    fun add(shape: Shape) {
        if (scene.objects.size >= SceneState.MAX_OBJECTS) { message = "A scene can hold ${SceneState.MAX_OBJECTS} objects."; return }
        val new = when (shape) {
            Shape.Worm -> SolidObject(shape, finish = Finish.Rock, y = ground(0f, 0f), size = 1.5f, a = 1f, b = 1f, c = 1f, turn = .9f) // a little side-on, so the neck shows
            Shape.Walker -> walker()
            Shape.Rock -> SolidObject(shape, finish = Finish.Rock, x = .5f, y = ground(.5f, 5.5f), z = 5.5f, size = .8f)
            Shape.Block, Shape.Brick -> building(shape, 1f, .5f, .5f)
            Shape.Arch -> building(shape, .8f, 1f, .2f)
            Shape.Tower -> building(shape, .35f, 1f, .35f).copy(size = 2.5f, color = listOf(.80f, .79f, .76f))
            Shape.Column -> building(shape, .2f, 1f, .25f).copy(size = 1.5f, color = listOf(.80f, .79f, .76f))
            Shape.Hero -> building(shape, 1f, 0f, 0f).copy(size = 1.2f)
            Shape.Florida -> building(shape, 0f, 0f, 0f).copy(size = 2f, color = listOf(.05f, .45f, .10f))
            else -> { // Plain shapes land on the selected one, ready to be combined with it.
                val base = scene.objects.getOrNull(selected)
                SolidObject(shape, x = base?.x ?: 0f, y = base?.y ?: 3.5f, z = base?.z ?: 0f, size = base?.size ?: 1f)
            }
        }
        edit { it.copy(objects = it.objects + new) }
        selected = scene.objects.lastIndex
    }
    /** Walkers line up in front of the newest worm's mouth, or in the middle of the land without one. */
    private fun walker(): SolidObject {
        val worm = scene.objects.lastOrNull { it.shape == Shape.Worm }
        val side = scene.objects.count { it.shape == Shape.Walker }.let { n -> (n + 1) / 2 * if (n % 2 == 0) -.55f else .55f }
        val ahead = if (worm == null) 0f else 3.1f * worm.size
        val turn = worm?.turn ?: .5f
        val x = ((worm?.x ?: 0f) + sin(turn) * ahead + cos(turn) * side).coerceIn(-10f, 10f)
        val z = ((worm?.z ?: 0f) + cos(turn) * ahead - sin(turn) * side).coerceIn(-10f, 10f)
        return SolidObject(Shape.Walker, x = x, y = ground(x, z), z = z, size = .3f, color = listOf(.10f, .11f, .12f), roughness = 1f, turn = turn)
    }
    /** Buildings stand in the middle of the land, or on top of the selected spot. */
    private fun building(shape: Shape, a: Float, b: Float, c: Float): SolidObject {
        val x = scene.objects.getOrNull(selected)?.x ?: 0f; val z = scene.objects.getOrNull(selected)?.z ?: 0f
        return SolidObject(shape, x = x, y = ground(x, z), z = z, size = 1.5f, a = a, b = b, c = c, turn = .5f)
    }
    private fun ground(x: Float, z: Float) = groundHeight(heights, x, z, scene.water)
    fun select(i: Int) { selected = if (selected == i) -1 else i }
    fun editSelected(change: (SolidObject) -> SolidObject) {
        val i = selected
        if (i in scene.objects.indices) edit { s -> s.copy(objects = s.objects.mapIndexed { k, o -> if (k == i) change(o) else o }) }
    }
    fun deleteSelected() {
        val i = selected
        if (i in scene.objects.indices) edit { s -> s.copy(objects = s.objects.filterIndexed { k, _ -> k != i }) }
        selected = -1
    }

    // ---- Camera and renderer ----
    fun move(kind: CameraMove, dx: Float = 0f, dy: Float = 0f) { engine?.move(kind, dx, dy); cameraTick++ }
    private var dragging = false
    fun drag(on: Boolean) { if (dragging != on) { dragging = on; command { setInteractive(on) } } }
    fun chooseQuality(q: Quality) { quality = q; command { setQuality(q) } }
    fun togglePause() { paused = !paused; applyPause() }
    private fun applyPause() { val stop = paused || !foreground || tooHot || opening; command { setPaused(stop) } }
    fun chooseCrop(r: Rect?) { crop = r; command { if (r == null) setCrop(0f, 0f, 1f, 1f) else setCrop(r.left, r.top, r.right, r.bottom) } }

    fun onForeground(on: Boolean) {
        foreground = on
        applyPause()
        if (!on && ready) command { save(autosave.path) }
    }
    fun onHeat(status: Int) {
        val hot = status >= PowerManager.THERMAL_STATUS_CRITICAL
        if (status == PowerManager.THERMAL_STATUS_SEVERE && quality != Quality.Draft) {
            chooseQuality(Quality.Draft)
            message = "Your phone is hot, so rendering switched to Draft."
        }
        if (hot && !tooHot) message = "Rendering paused to let your phone cool down."
        tooHot = hot
        applyPause()
    }

    // ---- Files ----
    private fun refreshSaved() {
        saved = dir.listFiles { f -> f.extension == "json" }.orEmpty().sortedByDescending { it.lastModified() }.map { it.nameWithoutExtension }
    }
    private fun work(block: suspend (ChalbiNativeBridge) -> String?) {
        val e = engine ?: return
        if (busy) return
        busy = true
        viewModelScope.launch {
            message = try { block(e) } catch (x: Exception) { x.message ?: "Something went wrong." }
            busy = false
        }
    }
    fun saveScene() = work { e ->
        val name = LocalDateTime.now().format(DateTimeFormatter.ofPattern("yyyy-MM-dd HH.mm.ss"))
        // The newest edit may still be on its way to the engine.
        withContext(Dispatchers.IO) { e.setScene(scene); e.save(File(dir, "$name.json").path) }
        refreshSaved()
        "Scene saved"
    }
    fun openScene(name: String) = work { e ->
        replaceScene(e, File(dir, "$name.json"))
        null
    }
    private suspend fun replaceScene(e: ChalbiNativeBridge, file: File) {
        opening = true; applyPause() // no point drawing the scene being left
        try {
            while (edits.tryReceive().isSuccess) Unit // an edit still waiting belongs to the scene being left
            withContext(Dispatchers.IO) { e.load(file.path) }
            adopt()
        } finally { opening = false; applyPause() }
    }
    /** Opens a ready-made scene, keeping the user's own one so [goBack] can return to it. */
    fun openTemplate(t: Template) = work { e ->
        val keep = scene != untouched
        val file = withContext(Dispatchers.IO) {
            if (keep) { e.setScene(scene); e.save(beforeTemplate.path) }
            File(getApplication<Application>().cacheDir, "template.json").also { f ->
                getApplication<Application>().assets.open("templates/${t.file}.json").use { from -> f.outputStream().use(from::copyTo) }
            }
        }
        if (keep) canGoBack = true
        replaceScene(e, file)
        untouched = scene
        null
    }
    fun goBack() = work { e -> replaceScene(e, beforeTemplate); null }
    fun deleteScene(name: String) {
        File(dir, "$name.json").delete(); File(dir, "$name.json.height").delete()
        refreshSaved()
    }

    fun exportPicture() = work { e ->
        withContext(Dispatchers.IO) {
            val picture = checkNotNull(e.capture()) { "There's no picture to save yet." }
            val resolver = getApplication<Application>().contentResolver
            val entry = ContentValues().apply {
                put(MediaStore.Images.Media.DISPLAY_NAME, "Chalbi-${System.currentTimeMillis()}.png")
                put(MediaStore.Images.Media.MIME_TYPE, "image/png")
                put(MediaStore.Images.Media.RELATIVE_PATH, Environment.DIRECTORY_PICTURES + "/Chalbi 3D")
                put(MediaStore.Images.Media.IS_PENDING, 1)
            }
            val uri = checkNotNull(resolver.insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, entry)) { "The gallery refused the picture." }
            try {
                resolver.openOutputStream(uri).use { out -> check(out != null && picture.compress(Bitmap.CompressFormat.PNG, 100, out)) { "Couldn't write the picture." } }
                resolver.update(uri, ContentValues().apply { put(MediaStore.Images.Media.IS_PENDING, 0) }, null, null)
            } catch (x: Exception) { resolver.delete(uri, null, null); throw x }
        }
        "Picture saved to your gallery, in Pictures/Chalbi 3D"
    }

    override fun onCleared() {
        commands.shutdown()
        engine?.close()
    }
}
