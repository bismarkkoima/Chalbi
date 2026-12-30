package com.chalbi3d.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.*
import androidx.compose.ui.graphics.*
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.clipPath
import androidx.compose.ui.input.pointer.PointerInputChange
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.input.pointer.positionChange
import androidx.compose.ui.semantics.*
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlin.math.*

object Ink {
    val deep = Color(0xFF131415)
    val panel = Color(0xF01E2022)
    val raised = Color(0xFF34383B)
    val edge = Color(0xFF4A5054)
    val text = Color(0xFFF1EEE6)
    val quiet = Color(0xFFB3B2AB)
    val sun = Color(0xFFE9C84A)
    val metal = Brush.verticalGradient(listOf(Color(0xFF3D4246), Color(0xFF25282B)))
}

val ChalbiColors = darkColorScheme(
    primary = Ink.sun, onPrimary = Ink.deep, surface = Ink.panel, onSurface = Ink.text, onSurfaceVariant = Ink.quiet,
    secondaryContainer = Ink.sun, onSecondaryContainer = Ink.deep, outline = Ink.edge, inverseSurface = Ink.text, inverseOnSurface = Ink.deep,
)

/** Reports drag movement and always reports the end, even when the gesture is cancelled. */
suspend fun androidx.compose.ui.input.pointer.PointerInputScope.dragPad(onDrag: (Boolean) -> Unit, onMove: (PointerInputChange) -> Unit) =
    awaitEachGesture {
        awaitFirstDown().consume()
        onDrag(true)
        try {
            while (true) {
                val c = awaitPointerEvent().changes.first()
                if (!c.pressed) break
                if (c.positionChange() != Offset.Zero) { onMove(c); c.consume() }
            }
        } finally { onDrag(false) }
    }

/** A key with its label under the icon, for rows too narrow to hold both side by side. */
@Composable fun TabKey(text: String, icon: DrawScope.(Color) -> Unit, on: Boolean, onClick: () -> Unit, modifier: Modifier = Modifier) {
    val shape = RoundedCornerShape(10.dp)
    val ink = if (on) Ink.deep else Ink.text
    Column(
        modifier.heightIn(min = 52.dp).clip(shape).then(if (on) Modifier.background(Ink.sun) else Modifier.background(Ink.metal))
            .border(1.dp, if (on) Ink.sun else Ink.edge, shape).selectable(on, role = Role.Tab, onClick = onClick).padding(vertical = 6.dp),
        Arrangement.spacedBy(2.dp, Alignment.CenterVertically), Alignment.CenterHorizontally,
    ) {
        Canvas(Modifier.size(20.dp)) { icon(this, ink) }
        Text(text, color = ink, fontSize = 13.sp, fontWeight = FontWeight.Medium, maxLines = 1)
    }
}

/** A ball whose grid turns with the drag, so the hand can feel which way the camera goes. */
@Composable fun OrbitBall(onDrag: (Boolean) -> Unit, onMove: (Float, Float) -> Unit, modifier: Modifier = Modifier) {
    var yaw by remember { mutableFloatStateOf(0.4f) }
    var pitch by remember { mutableFloatStateOf(0.35f) }
    Canvas(modifier.size(92.dp).semantics { contentDescription = "Orbit the camera" }.pointerInput(Unit) {
        dragPad(onDrag) { val d = it.positionChange(); val k = 2.2f / size.width
            yaw += d.x * k; pitch = (pitch + d.y * k).coerceIn(-1.4f, 1.4f); onMove(d.x * k, d.y * k) }
    }) {
        val r = size.minDimension / 2 - 3.dp.toPx()
        drawCircle(Ink.deep, r + 3.dp.toPx())
        drawCircle(Brush.radialGradient(listOf(Color(0xFF6E777C), Color(0xFF33383B), Color(0xFF17191A)), center - Offset(r * .35f, r * .45f), r * 1.7f), r)
        // Meridians and parallels on the front half only.
        fun point(lat: Float, lon: Float): Offset? {
            val x = cos(lat) * sin(lon + yaw); val y0 = sin(lat); val z0 = cos(lat) * cos(lon + yaw)
            val y = y0 * cos(pitch) - z0 * sin(pitch); val z = y0 * sin(pitch) + z0 * cos(pitch)
            return if (z > 0.04f) center + Offset(x, -y) * (r * .97f) else null
        }
        fun arc(color: Color, width: Float, at: (Float) -> Offset?) {
            var last: Offset? = null
            for (i in 0..48) { val p = at(i / 48f); val q = last; if (p != null && q != null) drawLine(color, q, p, width); last = p }
        }
        for (m in 0 until 6) arc(Ink.text.copy(alpha = .28f), 1.dp.toPx()) { t -> point((t - .5f) * PI.toFloat(), m * PI.toFloat() / 3) }
        for (l in listOf(-.7f, .7f)) arc(Ink.text.copy(alpha = .28f), 1.dp.toPx()) { t -> point(l, t * 2 * PI.toFloat()) }
        arc(Ink.sun, 2.dp.toPx()) { t -> point(0f, t * 2 * PI.toFloat()) }
    }
}

/** A ridged wheel seen edge-on. Ridges bunch up toward its ends as on a real cylinder. */
@Composable fun ThumbWheel(label: String, onDrag: (Boolean) -> Unit, onTurn: (Float) -> Unit, modifier: Modifier = Modifier) {
    var turn by remember { mutableFloatStateOf(0f) }
    Column(modifier, horizontalAlignment = Alignment.CenterHorizontally) {
        Canvas(Modifier.size(48.dp, 92.dp).semantics { contentDescription = "$label wheel" }.pointerInput(Unit) {
            dragPad(onDrag) { val d = it.positionChange().y / size.height; turn += d * 2; onTurn(d) }
        }) {
            val w = 30.dp.toPx(); val left = (size.width - w) / 2
            val body = Path().apply { addRoundRect(RoundRect(left, 0f, left + w, size.height, CornerRadius(8.dp.toPx()))) }
            drawPath(body, Brush.verticalGradient(listOf(Color(0xFF111213), Color(0xFF626A6E), Color(0xFF111213))))
            clipPath(body) {
                val ridges = 18
                for (i in 0 until ridges) {
                    val a = (((i + turn * ridges / PI.toFloat() / 2) / ridges) % 1f + 1f) % 1f * PI.toFloat()
                    val y = size.height / 2 * (1 - cos(a))
                    drawLine(Color.Black.copy(alpha = .55f), Offset(left, y), Offset(left + w, y), 1.6.dp.toPx() * sin(a) + .5f)
                    drawLine(Color.White.copy(alpha = (.16f * sin(a)).coerceIn(0f, 1f)), Offset(left, y + 2.dp.toPx()), Offset(left + w, y + 2.dp.toPx()), 1.dp.toPx())
                }
            }
            drawPath(body, Ink.deep, style = Stroke(1.5.dp.toPx()))
        }
        Text(label, color = Ink.text, fontSize = 12.sp, modifier = Modifier.background(Ink.panel, RoundedCornerShape(4.dp)).padding(horizontal = 6.dp, vertical = 1.dp))
    }
}

@Composable fun Key(text: String, onClick: () -> Unit, modifier: Modifier = Modifier, on: Boolean = false, enabled: Boolean = true, icon: (DrawScope.(Color) -> Unit)? = null) {
    val shape = RoundedCornerShape(10.dp)
    val ink = if (on) Ink.deep else Ink.text
    Row(
        modifier.heightIn(min = 48.dp).clip(shape)
            .then(if (on) Modifier.background(Ink.sun) else Modifier.background(Ink.metal))
            .border(1.dp, if (on) Ink.sun else Ink.edge, shape)
            .selectable(on, enabled = enabled, role = Role.Button, onClick = onClick).padding(horizontal = 10.dp),
        Arrangement.Center, Alignment.CenterVertically,
    ) {
        if (icon != null) Canvas(Modifier.size(20.dp)) { icon(this, ink.copy(alpha = if (enabled) 1f else .4f)) }
        if (icon != null && text.isNotEmpty()) Spacer(Modifier.width(6.dp))
        if (text.isNotEmpty()) Text(text, color = ink.copy(alpha = if (enabled) 1f else .4f), fontSize = 14.sp, fontWeight = FontWeight.Medium, maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

@Composable fun Dial(label: String, value: Float, range: ClosedFloatingPointRange<Float>, onDrag: (Boolean) -> Unit, onChange: (Float) -> Unit) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        Text(label, Modifier.width(92.dp), color = Ink.quiet, fontSize = 14.sp)
        Slider(value.coerceIn(range), { onDrag(true); onChange(it) }, Modifier.weight(1f).height(44.dp).semantics { contentDescription = label },
            valueRange = range, onValueChangeFinished = { onDrag(false) })
    }
}

object Glyph {
    private fun DrawScope.line() = Stroke(1.8.dp.toPx(), cap = StrokeCap.Round, join = StrokeJoin.Round)
    private fun DrawScope.shape(c: Color, vararg p: Pair<Float, Float>, close: Boolean = false) = drawPath(Path().apply {
        p.forEachIndexed { i, (x, y) -> if (i == 0) moveTo(x * size.width, y * size.height) else lineTo(x * size.width, y * size.height) }
        if (close) close()
    }, c, style = line())

    val land: DrawScope.(Color) -> Unit = { shape(it, .05f to .82f, .36f to .25f, .55f to .58f, .68f to .4f, .95f to .82f, close = true) }
    val solids: DrawScope.(Color) -> Unit = {
        shape(it, .5f to .08f, .9f to .3f, .9f to .72f, .5f to .94f, .1f to .72f, .1f to .3f, close = true)
        shape(it, .1f to .3f, .5f to .52f, .9f to .3f); shape(it, .5f to .52f, .5f to .94f)
    }
    val sky: DrawScope.(Color) -> Unit = {
        drawCircle(it, size.width * .2f, style = line())
        for (i in 0 until 8) { val a = i * PI.toFloat() / 4; val d = Offset(cos(a), sin(a)) * size.width; drawLine(it, center + d * .33f, center + d * .46f, 1.8.dp.toPx(), StrokeCap.Round) }
    }
    val files: DrawScope.(Color) -> Unit = { shape(it, .08f to .2f, .4f to .2f, .5f to .32f, .92f to .32f, .92f to .82f, .08f to .82f, close = true) }
    val pause: DrawScope.(Color) -> Unit = { shape(it, .33f to .2f, .33f to .8f); shape(it, .67f to .2f, .67f to .8f) }
    val play: DrawScope.(Color) -> Unit = { shape(it, .28f to .16f, .82f to .5f, .28f to .84f, close = true) }
    val crop: DrawScope.(Color) -> Unit = { shape(it, .28f to .04f, .28f to .74f, .96f to .74f); shape(it, .04f to .28f, .74f to .28f, .74f to .96f) }
    val lines: DrawScope.(Color) -> Unit = {
        shape(it, .05f to .6f, .5f to .3f, .95f to .6f, .5f to .9f, close = true); shape(it, .27f to .45f, .72f to .75f); shape(it, .72f to .45f, .27f to .75f)
    }
    val export: DrawScope.(Color) -> Unit = { shape(it, .5f to .08f, .5f to .62f); shape(it, .28f to .42f, .5f to .64f, .72f to .42f); shape(it, .1f to .68f, .1f to .9f, .9f to .9f, .9f to .68f) }
    val eye: DrawScope.(Color) -> Unit = { shape(it, .08f to .15f, .92f to .15f, .92f to .85f, .08f to .85f, close = true); shape(it, .08f to .68f, .4f to .42f, .62f to .66f, .74f to .56f, .92f to .72f) }
}
