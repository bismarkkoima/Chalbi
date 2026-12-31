package com.chalbi3d.ui

import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.view.SurfaceHolder
import android.view.SurfaceView
import androidx.activity.compose.LocalActivity
import androidx.compose.foundation.*
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.calculatePan
import androidx.compose.foundation.gestures.calculateZoom
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.*
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.input.pointer.positionChanged
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import com.chalbi3d.MainActivity
import com.chalbi3d.engine.*
import com.chalbi3d.engine.Shape
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.withContext
import kotlin.math.cos
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin

private enum class Drawer(val label: String, val icon: DrawScope.(Color) -> Unit) {
    LandTab("Land", Glyph.land), Shapes("Shapes", Glyph.solids), Sky("Sky", Glyph.sky), Scenes("Scenes", Glyph.files)
}

@Composable fun ViewportScreen(model: StudioModel) = MaterialTheme(ChalbiColors) {
    val engine = model.engine
    val problem = model.problem
    when {
        engine != null -> Studio(model, engine)
        problem != null -> Unsupported(problem)
        else -> Column(Modifier.fillMaxSize().background(Ink.deep), Arrangement.Center, Alignment.CenterHorizontally) {
            CircularProgressIndicator()
            Text("Getting ready", Modifier.padding(top = 16.dp), color = Ink.text, fontSize = 16.sp)
        }
    }
}

@Composable private fun Unsupported(reason: String) {
    Column(Modifier.fillMaxSize().background(Ink.deep).systemBarsPadding().padding(24.dp).verticalScroll(rememberScrollState()), Arrangement.Center) {
        Text("Chalbi 3D can't run on this phone", color = Ink.text, fontSize = 24.sp)
        Spacer(Modifier.height(12.dp))
        Text(reason, color = Ink.quiet, fontSize = 16.sp)
        Text("A system update sometimes brings a newer graphics driver.", Modifier.padding(top = 12.dp), color = Ink.quiet, fontSize = 16.sp)
    }
}

@Composable private fun Studio(model: StudioModel, engine: ChalbiNativeBridge) {
    var drawer by remember { mutableStateOf<Drawer?>(null) }
    var cropping by remember { mutableStateOf(false) }
    var nano by remember { mutableStateOf(false) }
    var status by remember { mutableStateOf<RenderStatus?>(null) }
    val snack = remember { SnackbarHostState() }

    LaunchedEffect(Unit) { while (true) { status = engine.status(); delay(250) } }
    LaunchedEffect(model.message) { model.message?.let { snack.showSnackbar(it); model.message = null } }
    val rendering = status?.let { it.sample < it.samples && !it.failed } == true && !model.paused
    val activity = LocalActivity.current as? MainActivity
    LaunchedEffect(rendering) { activity?.keepScreenOn(rendering) }

    Box(Modifier.fillMaxSize().background(Ink.deep)) {
        AndroidView({ context ->
            SurfaceView(context).apply {
                holder.addCallback(object : SurfaceHolder.Callback {
                    override fun surfaceCreated(h: SurfaceHolder) {}
                    override fun surfaceChanged(h: SurfaceHolder, format: Int, w: Int, height: Int) {
                        try { engine.setSurface(h.surface) } catch (e: IllegalStateException) { model.message = e.message }
                    }
                    // Must block: the surface is gone once this returns.
                    override fun surfaceDestroyed(h: SurfaceHolder) = engine.setSurface(null)
                })
            }
        }, Modifier.fillMaxSize())

        Viewport(model, engine, cropping) { cropping = false }

        Column(Modifier.fillMaxSize().safeDrawingPadding().padding(8.dp)) {
            Row(Modifier.fillMaxWidth().background(Ink.panel, RoundedCornerShape(14.dp)).padding(4.dp), Arrangement.spacedBy(4.dp)) {
                for (d in Drawer.entries) TabKey(d.label, d.icon, drawer == d, { drawer = if (drawer == d) null else d }, Modifier.weight(1f))
            }
            drawer?.let {
                Spacer(Modifier.height(6.dp))
                Column(Modifier.widthIn(max = 480.dp).fillMaxWidth().heightIn(max = if (it == Drawer.Scenes) 420.dp else 300.dp).background(Ink.panel, RoundedCornerShape(14.dp))
                    .verticalScroll(rememberScrollState()).padding(12.dp), Arrangement.spacedBy(8.dp)) {
                    when (it) {
                        Drawer.LandTab -> LandPanel(model)
                        Drawer.Shapes -> ShapesPanel(model)
                        Drawer.Sky -> SkyPanel(model)
                        Drawer.Scenes -> ScenesPanel(model, engine)
                    }
                }
            }
            if (nano && drawer == null) NanoPreview(engine, Modifier.padding(top = 8.dp))
            Spacer(Modifier.weight(1f))
            if (status?.failed == true) Text("The renderer stopped: ${engine.error()}\nYour scene is safe. Close and reopen the app to continue.",
                Modifier.background(Ink.panel, RoundedCornerShape(10.dp)).padding(12.dp), color = Ink.text)
            SnackbarHost(snack)
            if (!cropping) Row(Modifier.padding(bottom = 8.dp), Arrangement.spacedBy(4.dp), Alignment.Bottom) {
                OrbitBall(model::drag, { x, y -> model.move(CameraMove.Orbit, x, y) })
                ThumbWheel("Height", model::drag, { model.move(CameraMove.Raise, dy = -it * 3) })
                ThumbWheel("Zoom", model::drag, { model.move(CameraMove.Zoom, 1 + it.coerceIn(-.5f, .5f)) })
            } else Text("Drag a box around the part to render", Modifier.padding(bottom = 8.dp).background(Ink.panel, RoundedCornerShape(10.dp)).padding(12.dp), color = Ink.text)
            Transport(model, status, nano, { nano = !nano }, cropping) {
                if (model.crop != null) model.chooseCrop(null) else cropping = !cropping
            }
        }
    }
}

@Composable private fun Transport(model: StudioModel, status: RenderStatus?, nano: Boolean, onNano: () -> Unit, cropping: Boolean, onCrop: () -> Unit) {
    Column(Modifier.fillMaxWidth().background(Ink.panel, RoundedCornerShape(14.dp)).padding(8.dp), Arrangement.spacedBy(6.dp)) {
        val s = status
        LinearProgressIndicator({ if (s == null || s.samples == 0) 0f else s.sample.toFloat() / s.samples }, Modifier.fillMaxWidth(), trackColor = Ink.raised)
        Text(when {
            s == null || !model.ready -> "Getting ready"
            model.opening -> "Opening scene"
            model.paused -> "Paused at pass ${s.sample} of ${s.samples}"
            s.sample >= s.samples -> "Finished, ${s.samples} passes"
            else -> "Pass ${s.sample} of ${s.samples}"
        } + if (model.crop != null) ", selected area only" else "", color = Ink.quiet, fontSize = 13.sp)
        Row(Modifier.fillMaxWidth(), Arrangement.spacedBy(4.dp)) {
            for (q in Quality.entries) Key(q.name, { model.chooseQuality(q) }, Modifier.weight(1f), on = model.quality == q)
        }
        Row(Modifier.fillMaxWidth(), Arrangement.spacedBy(4.dp)) {
            @Composable fun tool(name: String, on: Boolean, icon: DrawScope.(Color) -> Unit, state: String? = null, onClick: () -> Unit) =
                Key("", onClick, Modifier.weight(1f).semantics { contentDescription = name; if (state != null) stateDescription = state }, on = on, enabled = !model.busy, icon = icon)
            tool(if (model.paused) "Resume rendering" else "Pause rendering", model.paused, if (model.paused) Glyph.play else Glyph.pause) { model.togglePause() }
            tool("Guide lines", model.viewMode != ViewMode.Picture, Glyph.lines, model.viewMode.label) { model.viewMode = ViewMode.entries[(model.viewMode.ordinal + 1) % 3] }
            tool("Small preview", nano, Glyph.eye, onClick = onNano)
            tool(if (model.crop != null) "Render the whole picture" else "Render a selected area", model.crop != null || cropping, Glyph.crop, onClick = onCrop)
            tool("Save picture to gallery", false, Glyph.export) { model.exportPicture() }
        }
    }
}

/** Touch area plus everything drawn over the ray-traced picture. */
@Composable private fun Viewport(model: StudioModel, engine: ChalbiNativeBridge, cropping: Boolean, onCropped: () -> Unit) {
    var draft by remember { mutableStateOf<Rect?>(null) }
    val gestures = if (cropping) Modifier.pointerInput("crop") {
        var start = Offset.Zero
        dragPad({ on ->
            if (!on) {
                draft?.let { r ->
                    val n = Rect((r.left / size.width).coerceIn(0f, 1f), (r.top / size.height).coerceIn(0f, 1f), (r.right / size.width).coerceIn(0f, 1f), (r.bottom / size.height).coerceIn(0f, 1f))
                    if (n.width > .05f && n.height > .05f) { model.chooseCrop(n); onCropped() }
                }
                draft = null
            }
        }) { c ->
            if (draft == null) start = c.previousPosition
            draft = Rect(min(start.x, c.position.x), min(start.y, c.position.y), max(start.x, c.position.x), max(start.y, c.position.y))
        }
    } else Modifier.pointerInput("camera") {
        awaitEachGesture {
            awaitFirstDown()
            model.drag(true)
            try {
                do {
                    val e = awaitPointerEvent()
                    val pan = e.calculatePan() / size.width.toFloat()
                    if (e.changes.count { it.pressed } > 1) {
                        val z = e.calculateZoom()
                        if (z != 1f) model.move(CameraMove.Zoom, 1 / z)
                        if (pan != Offset.Zero) model.move(CameraMove.Pan, pan.x * .8f, pan.y * .8f)
                    } else if (pan != Offset.Zero) model.move(CameraMove.Orbit, pan.x * 3, pan.y * 2)
                    e.changes.forEach { if (it.positionChanged()) it.consume() }
                } while (e.changes.any { it.pressed })
            } finally { model.drag(false) }
        }
    }
    Canvas(Modifier.fillMaxSize().then(gestures).semantics { contentDescription = "Scene. Drag to look around, pinch to zoom." }) {
        if (model.viewMode == ViewMode.Lines) drawRect(Ink.deep.copy(alpha = .94f))
        if (model.viewMode != ViewMode.Picture) {
            model.cameraTick // read so camera moves redraw this
            engine.camera(size.width / size.height)?.let { drawLines(it, model.heights, model.scene, model.selected) }
        }
        val c = draft ?: model.crop?.let { Rect(it.left * size.width, it.top * size.height, it.right * size.width, it.bottom * size.height) }
        if (c != null) {
            drawRect(Ink.deep, c.topLeft, c.size, style = Stroke(4.dp.toPx()))
            drawRect(Ink.sun, c.topLeft, c.size, style = Stroke(1.5.dp.toPx(), pathEffect = PathEffect.dashPathEffect(floatArrayOf(16f, 10f))))
        }
    }
}

/** Projects with the renderer's own camera vectors, so lines and picture always agree. */
private class Projector(private val c: FloatArray, private val size: Size) {
    private val f = FloatArray(3) { c[3 + it] + (c[6 + it] + c[9 + it]) / 2 }
    private val ff = f[0] * f[0] + f[1] * f[1] + f[2] * f[2]
    private val hh = c[6] * c[6] + c[7] * c[7] + c[8] * c[8]
    private val vv = c[9] * c[9] + c[10] * c[10] + c[11] * c[11]
    fun at(x: Float, y: Float, z: Float): Offset {
        val dx = x - c[0]; val dy = y - c[1]; val dz = z - c[2]
        val k = (dx * f[0] + dy * f[1] + dz * f[2]) / ff
        if (k < .1f) return Offset.Unspecified
        return Offset(((dx * c[6] + dy * c[7] + dz * c[8]) / (k * hh) + .5f) * size.width, (.5f - (dx * c[9] + dy * c[10] + dz * c[11]) / (k * vv)) * size.height)
    }
}

private fun DrawScope.drawLines(camera: FloatArray, heights: FloatArray?, scene: SceneState, selected: Int) {
    val p = Projector(camera, size)
    val path = Path()
    fun segment(a: Offset, b: Offset) {
        if (a == Offset.Unspecified || b == Offset.Unspecified) return
        path.moveTo(a.x, a.y); path.lineTo(b.x, b.y)
    }
    if (heights != null && heights.size == WIRE_GRID * WIRE_GRID) {
        val n = WIRE_GRID
        val pts = Array(n * n) { i -> p.at((i % n) * 20f / (n - 1) - 10, if (scene.water) max(heights[i], 0f) else heights[i], (i / n) * 20f / (n - 1) - 10) }
        for (z in 0 until n) for (x in 0 until n) {
            if (x + 1 < n) segment(pts[z * n + x], pts[z * n + x + 1])
            if (z + 1 < n) segment(pts[z * n + x], pts[(z + 1) * n + x])
        }
        drawPath(path, Ink.text.copy(alpha = .5f), style = Stroke(1.dp.toPx()))
    }
    // Horizon: a far point straight ahead at eye level.
    val fx = camera[3] + (camera[6] + camera[9]) / 2; val fz = camera[5] + (camera[8] + camera[11]) / 2
    val horizon = p.at(camera[0] + fx * 1e4f, camera[1], camera[2] + fz * 1e4f)
    if (horizon != Offset.Unspecified) drawLine(Ink.sun.copy(alpha = .8f), Offset(0f, horizon.y), Offset(size.width, horizon.y), 1.dp.toPx())
    scene.objects.forEachIndexed { i, o ->
        path.reset()
        val hx = o.size * when (o.shape) { Shape.Box -> .8f; Shape.Ring -> 1.35f; Shape.Worm -> 1.6f; Shape.Walker -> .5f; Shape.Hero -> .65f; Shape.Column -> max(o.a, o.c); else -> if (o.shape.sized) o.a else 1f }
        val hz = o.size * when { o.shape.sized -> o.c; o.shape == Shape.Hero -> .4f; o.shape == Shape.Florida -> .18f; else -> hx / o.size }
        val hy = o.size * when (o.shape) { Shape.Box -> .8f; Shape.Ring -> .35f; Shape.Worm -> 1.2f; Shape.Column -> o.b; else -> if (o.shape.sized) o.b else 1f }
        val middle = if (o.shape >= Shape.Worm && o.shape != Shape.Rock) o.y + hy else o.y // these stand on their origin
        val turn = if (o.shape >= Shape.Block) o.turn else 0f
        val corner = Array(8) { k ->
            val u = if (k and 1 == 0) -hx else hx; val w = if (k and 4 == 0) -hz else hz
            p.at(o.x + cos(turn) * u + sin(turn) * w, middle + if (k and 2 == 0) -hy else hy, o.z - sin(turn) * u + cos(turn) * w)
        }
        for (k in 0 until 8) for (bit in listOf(1, 2, 4)) if (k and bit == 0) segment(corner[k], corner[k or bit])
        drawPath(path, if (i == selected) Ink.sun else Ink.text, style = Stroke((if (i == selected) 2 else 1).dp.toPx()))
    }
}

@Composable private fun NanoPreview(engine: ChalbiNativeBridge, modifier: Modifier) {
    var picture by remember { mutableStateOf<Bitmap?>(null) }
    LaunchedEffect(Unit) { while (true) { picture = withContext(Dispatchers.Default) { runCatching { engine.capture(256) }.getOrNull() } ?: picture; delay(700) } }
    picture?.let {
        Image(it.asImageBitmap(), "Small preview of the finished picture", modifier.heightIn(max = 150.dp).widthIn(max = 150.dp)
            .clip(RoundedCornerShape(12.dp)).border(2.dp, Ink.edge, RoundedCornerShape(12.dp)))
    }
}

@Composable private fun Choices(content: @Composable FlowRowScope.() -> Unit) =
    FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp), verticalArrangement = Arrangement.spacedBy(6.dp), content = content)

@Composable private fun LandPanel(m: StudioModel) {
    val s = m.scene
    Choices {
        for (l in Land.entries) Key(l.name, { m.pickLand(l) }, on = s.land == l)
        Key("New shape", m::newSeed)
    }
    Dial("Height", s.height, .4f..6f, m::drag) { v -> m.edit { it.copy(height = v) } }
    Dial("Roughness", s.roughness, 0f..1f, m::drag) { v -> m.edit { it.copy(roughness = v) } }
    Dial("Erosion", s.erosion, 0f..1f, m::drag) { v -> m.edit { it.copy(erosion = v) } }
    Key(if (s.water) "Drain the sea" else "Fill the sea", { m.edit { it.copy(water = !it.water) } })
}

@Composable private fun SkyPanel(m: StudioModel) {
    val s = m.scene
    Dial("Sun height", s.sunElevation, -.03f..1.5f, m::drag) { v -> m.edit { it.copy(sunElevation = v) } }
    Dial("Sun position", s.sunAzimuth, -3.14f..3.14f, m::drag) { v -> m.edit { it.copy(sunAzimuth = v) } }
    Dial("Clouds", s.clouds, 0f..1f, m::drag) { v -> m.edit { it.copy(clouds = v) } }
    Dial("Haze", s.haze, 0f..1f, m::drag) { v -> m.edit { it.copy(haze = v) } }
    Dial("Dust", s.dust, 0f..1f, m::drag) { v -> m.edit { it.copy(dust = v) } }
    Dial("Brightness", s.exposure, .3f..3f, m::drag) { v -> m.edit { it.copy(exposure = v) } }
}

private val swatches = listOf(
    "Rust" to listOf(.75f, .30f, .12f), "Salt" to listOf(.86f, .83f, .77f), "Basalt" to listOf(.10f, .11f, .12f),
    "Lake" to listOf(.10f, .45f, .42f), "Ochre" to listOf(.80f, .58f, .16f), "Copper" to listOf(.95f, .60f, .42f),
)

@Composable private fun ShapesPanel(m: StudioModel) {
    Choices { for (k in Shape.entries) Key("Add ${k.name.lowercase()}", { m.add(k) }) }
    if (m.scene.objects.isEmpty()) { Text("Add a shape to place it over the land.", color = Ink.quiet, fontSize = 14.sp); return }
    Row(Modifier.horizontalScroll(rememberScrollState()), Arrangement.spacedBy(6.dp)) {
        m.scene.objects.forEachIndexed { i, o -> Key("${i + 1}. ${o.shape.name}", { m.select(i) }, on = i == m.selected) }
    }
    val o = m.scene.objects.getOrNull(m.selected) ?: return
    if (m.selected > 0) {
        Choices { for (op in Op.entries) Key(op.label, { m.editSelected { it.copy(op = op) } }, on = o.op == op) }
        if (o.op != Op.Add) Text("Shapes the last added shape before it in the list.", color = Ink.quiet, fontSize = 13.sp)
    }
    Choices { for (f in Finish.entries) Key(f.name, { m.editSelected { it.copy(finish = f) } }, on = o.finish == f) }
    if (o.finish != Finish.Rock) Row(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
        for ((name, c) in swatches) Box(Modifier.size(48.dp).clip(CircleShape).clickable { m.editSelected { it.copy(color = c) } }.semantics { contentDescription = "$name color" }.padding(6.dp)
            .background(Color(c[0].pow(), c[1].pow(), c[2].pow()), CircleShape).border(if (o.color == c) 3.dp else 1.dp, if (o.color == c) Ink.sun else Ink.edge, CircleShape))
    }
    Dial("Size", o.size, .1f..8f, m::drag) { v -> m.editSelected { it.copy(size = v) } }
    val (first, second, third) = when {
        o.shape == Shape.Worm -> Triple("Mouth", "Teeth", "Rough skin")
        o.shape == Shape.Column -> Triple("Top", "Tallness", "Bottom")
        o.shape == Shape.Hero -> Triple("Raise arm", null, null)
        o.shape.sized -> Triple("Width", "Tallness", "Depth")
        else -> Triple(null, null, null)
    }
    if (first != null) Dial(first, o.a, 0f..1f, m::drag) { v -> m.editSelected { it.copy(a = v) } }
    if (second != null) Dial(second, o.b, 0f..1f, m::drag) { v -> m.editSelected { it.copy(b = v) } }
    if (third != null) Dial(third, o.c, 0f..1f, m::drag) { v -> m.editSelected { it.copy(c = v) } }
    if (o.shape >= Shape.Worm) Dial("Turn", o.turn, -3.14f..3.14f, m::drag) { v -> m.editSelected { it.copy(turn = v) } }
    Dial("Left, right", o.x, -10f..10f, m::drag) { v -> m.editSelected { it.copy(x = v) } }
    Dial("Up, down", o.y, -5f..12f, m::drag) { v -> m.editSelected { it.copy(y = v) } }
    Dial("Near, far", o.z, -10f..10f, m::drag) { v -> m.editSelected { it.copy(z = v) } }
    Key("Delete shape", m::deleteSelected)
}
@Composable private fun TemplateCard(t: Template, enabled: Boolean, onOpen: () -> Unit) {
    val assets = LocalContext.current.assets
    val picture by produceState<ImageBitmap?>(null, t) {
        value = withContext(Dispatchers.IO) { runCatching { assets.open("templates/${t.file}.webp").use(BitmapFactory::decodeStream).asImageBitmap() }.getOrNull() }
    }
    Column(Modifier.width(104.dp).clip(RoundedCornerShape(10.dp)).clickable(enabled, "Open", Role.Button, onClick = onOpen), Arrangement.spacedBy(4.dp)) {
        Box(Modifier.size(104.dp).clip(RoundedCornerShape(10.dp)).background(Ink.raised).border(1.dp, Ink.edge, RoundedCornerShape(10.dp))) {
            picture?.let { Image(it, null, Modifier.fillMaxSize()) }
        }
        Text(t.title, color = Ink.text, fontSize = 13.sp, minLines = 2, maxLines = 2)
    }
}
/** Scene colors are linear light; swatches are shown in sRGB. */
private fun Float.pow() = Math.pow(toDouble(), 1 / 2.2).toFloat()

@Composable private fun ScenesPanel(m: StudioModel, engine: ChalbiNativeBridge) {
    Choices {
        Key("Save scene", m::saveScene, enabled = !m.busy)
        Key("Reset camera", { m.move(CameraMove.Reset) })
        if (m.canGoBack) Key("Back to my scene", m::goBack, enabled = !m.busy)
    }
    for ((group, templates) in templateGroups) {
        Text(group, color = Ink.text, fontSize = 15.sp)
        Row(Modifier.horizontalScroll(rememberScrollState()), Arrangement.spacedBy(8.dp)) { for (t in templates) TemplateCard(t, !m.busy) { m.openTemplate(t) } }
    }
    Text("Your scenes", color = Ink.text, fontSize = 15.sp)
    if (m.saved.isEmpty()) Text("Saved scenes appear here.", color = Ink.quiet, fontSize = 14.sp)
    for (name in m.saved) Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        var sure by remember(name) { mutableStateOf(false) }
        Text(name, Modifier.weight(1f), color = Ink.text, fontSize = 14.sp)
        if (sure) { Key("Keep", { sure = false }); Key("Delete now", { m.deleteScene(name) }) }
        else { Key("Open", { m.openScene(name) }, enabled = !m.busy); Key("Delete", { sure = true }) }
    }
    HorizontalDivider(color = Ink.edge)
    Text(engine.diagnostics(), color = Ink.quiet, fontSize = 12.sp)
}
