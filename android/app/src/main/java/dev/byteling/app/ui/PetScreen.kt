package dev.byteling.app.ui

import android.content.Context
import android.graphics.Bitmap
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.os.SystemClock
import android.view.HapticFeedbackConstants
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.gestures.waitForUpOrCancellation
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.runtime.withFrameNanos
import dev.byteling.app.AppViewModel
import dev.byteling.app.nativecore.Core
import kotlinx.coroutines.isActive
import kotlin.math.abs
import kotlin.math.sqrt

@Composable
fun PetScreen(vm: AppViewModel) {
    val ctx = LocalContext.current
    val view = LocalView.current
    val tilt by vm.tilt.collectAsState()
    val shake by vm.shake.collectAsState()
    val haptics by vm.haptics.collectAsState()
    val c = PetInput
    val pad = remember { Gamepad.present() }
    val bitmap = remember { Bitmap.createBitmap(Core.W, Core.H, Bitmap.Config.RGB_565) }
    val image = remember { bitmap.asImageBitmap() }
    val tick = remember { mutableIntStateOf(0) }

    fun buzz() { if (haptics) view.performHapticFeedback(HapticFeedbackConstants.KEYBOARD_TAP) }

    // Phone tilt and shake, mapped like the board's IMU: roll the phone left/right to step.
    DisposableEffect(tilt, shake) {
        val sm = ctx.getSystemService(Context.SENSOR_SERVICE) as SensorManager
        val acc = sm.getDefaultSensor(Sensor.TYPE_ACCELEROMETER)
        val lp = FloatArray(3)
        var primed = false
        val l = object : SensorEventListener {
            override fun onSensorChanged(e: SensorEvent) {
                val g = 9.81f
                val a = floatArrayOf(e.values[0] / g, e.values[1] / g, e.values[2] / g)
                if (!primed) { a.copyInto(lp); primed = true }
                for (i in 0..2) lp[i] += 0.08f * (a[i] - lp[i])
                val dx = a[0] - lp[0]; val dy = a[1] - lp[1]; val dz = a[2] - lp[2]
                val lin = sqrt(dx * dx + dy * dy + dz * dz)
                if (shake && lin > c.jolt) c.jolt = lin
                if (!tilt) return
                // Right edge down reads negative x: make that "tilt right".
                c.gx += 0.25f * (-a[0] - c.gx)
                val now = SystemClock.uptimeMillis()
                if (abs(c.gx) > 0.38f) {
                    val d = if (c.gx > 0) 1 else -1
                    if (c.armed || (d == c.dir && now - c.lastStep > 420)) {
                        if (d > 0) c.tiltR = true else c.tiltL = true
                        c.armed = false; c.dir = d; c.lastStep = now
                    }
                } else if (abs(c.gx) < 0.22f) c.armed = true
            }
            override fun onAccuracyChanged(s: Sensor?, a: Int) {}
        }
        if (acc != null && (tilt || shake)) sm.registerListener(l, acc, SensorManager.SENSOR_DELAY_GAME)
        onDispose { sm.unregisterListener(l) }
    }

    DisposableEffect(Unit) {
        SoundPlayer.init(ctx)
        onDispose { SoundPlayer.stopMusic() }
    }

    // The frame loop: ~30 fps, like the board.
    LaunchedEffect(Unit) {
        var last = 0L
        while (isActive) {
            withFrameNanos { }
            val ms = SystemClock.uptimeMillis()
            if (ms - last < 32) continue
            last = ms
            val held = c.holdStart
            val hold = if (held > 0) ((ms - held) / 3000f).coerceIn(0f, 1f) else 0f
            Core.touch(c.touchDown || c.touchLatched, c.touchX, c.touchY)
            c.touchLatched = false
            Core.frame(bitmap, c.press, c.dbl, c.clear, hold, c.tiltL, c.tiltR, c.jolt, ms, Core.nowSec(), Core.tzOffset())
            c.press = false; c.dbl = false; c.clear = false; c.tiltL = false; c.tiltR = false; c.jolt = 0f
            Core.pollEvents()?.let { vm.handleEvents(it.trim()) }
            SoundPlayer.update(Core.audio())
            tick.intValue++
        }
    }

    PetContent(
        image = image, tick = tick.intValue, tilt = tilt, shake = shake, pad = pad,
        onLeft = { c.tiltL = true; buzz() },
        onRight = { c.tiltR = true; buzz() },
        onSelect = { c.press = true; buzz() },
        onHoldStart = { c.holdStart = SystemClock.uptimeMillis() },
        onHoldEnd = { long -> c.holdStart = 0L; if (long) { c.clear = true; buzz() } },
        onBack = { c.dbl = true; buzz() },
    )
}

/** The Pet tab's layout: the emulated screen in its bezel and the BOOT-style controls. */
@Composable
fun PetContent(
    image: ImageBitmap, tick: Int, tilt: Boolean, shake: Boolean, pad: Boolean = false,
    onLeft: () -> Unit, onRight: () -> Unit, onSelect: () -> Unit,
    onHoldStart: () -> Unit, onHoldEnd: (Boolean) -> Unit, onBack: () -> Unit,
) {
    Column(
        Modifier.fillMaxSize().padding(horizontal = 12.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Spacer(Modifier.height(16.dp))
        // the "device": the emulated screen (320x263, the AMOLED-1.8's layout) in a bezel. It takes
        // the width, or on a short or square screen (a handheld) as much height as the rest leaves.
        Box(
            Modifier.weight(1f, fill = false)
                .background(Pal.bar, RoundedCornerShape(22.dp))
                .border(2.dp, Pal.edge, RoundedCornerShape(22.dp))
                .padding(14.dp)
        ) {
            // The screen takes touches like the AMOLED-1.8's: tap, swipe, rub. Positions go to the
            // game in frame pixels.
            Canvas(
                Modifier.aspectRatio(Core.W / Core.H.toFloat()).clip(RoundedCornerShape(6.dp))
                    .pointerInput(Unit) {
                        val c = PetInput
                        fun at(x: Float, y: Float) {
                            c.touchX = (x * Core.W / size.width).toInt()
                            c.touchY = (y * Core.H / size.height).toInt()
                        }
                        awaitEachGesture {
                            val down = awaitFirstDown()
                            at(down.position.x, down.position.y)
                            c.touchDown = true
                            c.touchLatched = true
                            try {
                                do {
                                    val e = awaitPointerEvent()
                                    val p = e.changes.firstOrNull { it.id == down.id } ?: break
                                    at(p.position.x, p.position.y)
                                    p.consume()
                                } while (p.pressed)
                            } finally {
                                c.touchDown = false   // lifted, or the gesture was cancelled
                            }
                        }
                    }
            ) {
                tick  // redraw every frame
                drawImage(image, srcOffset = IntOffset.Zero, srcSize = IntSize(Core.W, Core.H),
                    dstSize = IntSize(size.width.toInt(), size.height.toInt()), filterQuality = FilterQuality.None)
            }
        }
        if (pad) {
            // A handheld or a paired controller: its own buttons replace the touch ones.
            Spacer(Modifier.height(14.dp))
            Text(
                "✚ move · A select · B back · X shake\nHold A 1 s on the grave: new egg · L1/R1 tabs",
                color = Pal.dim, fontSize = 12.sp, fontFamily = Mono, lineHeight = 17.sp,
            )
            return@Column
        }
        Spacer(Modifier.height(28.dp))
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceEvenly, verticalAlignment = Alignment.CenterVertically) {
            PadButton("◀", 72, onTap = onLeft)
            SelectButton(onTap = onSelect, onHoldStart = onHoldStart, onHoldEnd = onHoldEnd)
            PadButton("▶", 72, onTap = onRight)
        }
        Spacer(Modifier.height(18.dp))
        PadButton("BACK", 56, wide = true, onTap = onBack)
        Spacer(Modifier.height(18.dp))
        Text(
            buildString {
                append("◀ ▶ move · ● select · BACK back\n")
                append("Tap, swipe or rub the screen too\n")
                append("Hold ● 1 s on the grave: new egg")
                if (shake) append("\nShake the phone to clean")
                if (tilt) append("\nTilt the phone to move")
            },
            color = Pal.dim, fontSize = 12.sp, fontFamily = Mono, lineHeight = 17.sp,
        )
    }
}

@Composable
private fun PadButton(label: String, sizeDp: Int, wide: Boolean = false, onTap: () -> Unit) {
    Box(
        Modifier
            .size(width = (if (wide) sizeDp * 2.4f else sizeDp.toFloat()).dp, height = sizeDp.dp)
            .clip(if (wide) RoundedCornerShape(sizeDp / 2) else CircleShape)
            .background(Pal.panel)
            .border(2.dp, Pal.edge, if (wide) RoundedCornerShape(sizeDp / 2) else CircleShape)
            .pointerInput(Unit) {
                awaitEachGesture {
                    awaitFirstDown()
                    onTap()
                    waitForUpOrCancellation()
                }
            },
        contentAlignment = Alignment.Center,
    ) { Text(label, color = Pal.text, fontSize = if (wide) 16.sp else 26.sp, fontWeight = FontWeight.Bold, fontFamily = Mono) }
}

/** Tap = press; hold 1 s and release = "clear" (new egg on the grave), like the board's BOOT. */
@Composable
private fun SelectButton(onTap: () -> Unit, onHoldStart: () -> Unit, onHoldEnd: (Boolean) -> Unit) {
    Box(
        Modifier
            .size(96.dp)
            .clip(CircleShape)
            .background(Pal.acc.copy(alpha = 0.18f))
            .border(3.dp, Pal.acc, CircleShape)
            .pointerInput(Unit) {
                awaitEachGesture {
                    awaitFirstDown()
                    val t0 = SystemClock.uptimeMillis()
                    onHoldStart()
                    waitForUpOrCancellation()
                    val held = SystemClock.uptimeMillis() - t0
                    if (held >= 1000) onHoldEnd(true) else { onHoldEnd(false); onTap() }
                }
            },
        contentAlignment = Alignment.Center,
    ) { Text("●", color = Pal.acc, fontSize = 34.sp) }
}
