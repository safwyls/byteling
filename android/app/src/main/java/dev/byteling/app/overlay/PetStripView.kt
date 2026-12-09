package dev.byteling.app.overlay

import android.content.Context
import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Paint
import android.graphics.RectF
import android.os.Build
import android.view.View
import android.view.WindowInsets
import androidx.core.graphics.withSave
import kotlin.math.abs
import kotlin.math.floor
import kotlin.math.min
import kotlin.math.roundToInt
import kotlin.random.Random

/**
 * The strip under the status bar and the pet walking in it. Sprites face left (the game's
 * convention), so walking right draws them mirrored. Everything here runs on the main thread.
 */
internal class PetStripView(ctx: Context) : View(ctx) {
    class Look(
        val frames: List<Bitmap>,
        val alive: Boolean,
        val egg: Boolean,
        val asleep: Boolean,
        val calling: Boolean,
        val sick: Boolean,
    )

    /** Called with the status bar's height when it changes (rotation, a different cutout). */
    var onBarHeight: ((Int) -> Unit)? = null

    /** Off while the screen is off: no ticking. */
    var running = true
        set(v) {
            field = v
            removeCallbacks(stepper)
            if (v && isAttachedToWindow) post(stepper)
        }

    private var look: Look? = null
    private val paint = Paint().apply { isFilterBitmap = false; isAntiAlias = false }
    private val dst = RectF()

    private var barShown = true
    private var barH = 0
    /** Columns (px) covered by a camera cutout. The pet walks behind it but doesn't stop there. */
    private var cutouts: List<IntRange> = emptyList()

    private var x = -1f                // the sprite's left edge, px; -1 until placed
    private var targetX = 0f
    private var walking = false
    private var facingRight = false
    private var tick = 0
    private var waitTicks = 30
    private var happyTicks = 0
    private var pose = IDLE_A

    private val stepper = object : Runnable {
        override fun run() {
            step()
            if (running) postDelayed(this, TICK_MS)
        }
    }

    fun show(l: Look) {
        look = l
        invalidate()
    }

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        if (running) post(stepper)
    }

    override fun onDetachedFromWindow() {
        removeCallbacks(stepper)
        super.onDetachedFromWindow()
    }

    override fun onApplyWindowInsets(insets: WindowInsets): WindowInsets {
        if (Build.VERSION.SDK_INT >= 30) {
            val sb = WindowInsets.Type.statusBars()
            // An app gone full screen hides the bar; the pet hides with it.
            barShown = insets.isVisible(sb)
            val h = insets.getInsetsIgnoringVisibility(sb).top
            if (h > 0 && h != barH) { barH = h; onBarHeight?.invoke(h) }
        }
        if (Build.VERSION.SDK_INT >= 28) {
            val top = maxOf(barH, height, 1)
            cutouts = insets.displayCutout?.boundingRects.orEmpty()
                .filter { it.top < top && it.width() > 0 }
                .map { it.left..it.right }
        }
        invalidate()
        return insets
    }

    /** Whole-pixel scale that fits 80% of the bar, or a shrink for art taller than that. */
    private fun scaleFor(frameH: Int): Float {
        val room = height * 0.8f
        return if (frameH <= room) floor(room / frameH) else room / frameH
    }

    private fun clearOfCutouts(left: Float, w: Float) =
        cutouts.none { left < it.last && left + w > it.first }

    /** Somewhere to go: random, clear of the cutout, and not right where it already is. */
    private fun pickSpot(w: Float, maxX: Float): Float {
        if (maxX <= 0f) return 0f
        repeat(12) {
            val c = Random.nextFloat() * maxX
            if (clearOfCutouts(c, w) && (x < 0 || abs(c - x) > w)) return c
        }
        return Random.nextFloat() * maxX
    }

    private fun step() {
        val l = look ?: return
        val first = l.frames.firstOrNull() ?: return
        if (width == 0 || height == 0) return
        tick++
        val s = scaleFor(first.height)
        val w = first.width * s
        val maxX = (width - w).coerceAtLeast(0f)
        val oldX = x
        val oldPose = pose
        val oldFacing = facingRight
        if (x < 0) { x = pickSpot(w, maxX); targetX = x }
        x = x.coerceIn(0f, maxX)

        // Staying put (asleep, calling, an egg) behind the camera would hide it: move out first.
        val still = l.egg || l.asleep || l.calling
        if (still && !walking && !clearOfCutouts(x, w)) { targetX = pickSpot(w, maxX); walking = true }

        when {
            !l.alive -> {}
            walking -> {
                facingRight = targetX > x
                // One sprite pixel per step; half speed when sick or hurt.
                if (!l.sick || tick % 2 == 0) {
                    val d = min(s, abs(targetX - x))
                    x += if (facingRight) d else -d
                }
                pose = if ((tick / 3) % 2 == 0) IDLE_A else IDLE_B
                if (abs(targetX - x) < 0.5f) {
                    walking = false
                    waitTicks = Random.nextInt(20, 150)
                    if (!still && Random.nextInt(4) == 0) happyTicks = 12
                }
            }
            l.egg -> pose = (tick / 8) % l.frames.size                     // rocks in place
            l.asleep -> pose = SLEEP
            l.calling -> pose = if ((tick / 5) % 2 == 0) IDLE_A else REFUSE
            else -> {
                if (happyTicks > 0) { happyTicks--; pose = HAPPY }
                else pose = if ((tick / 6) % 2 == 0) IDLE_A else IDLE_B
                if (--waitTicks <= 0) { targetX = pickSpot(w, maxX); walking = true }
            }
        }
        if (pose >= l.frames.size) pose = 0
        if (x != oldX || pose != oldPose || facingRight != oldFacing) invalidate()
    }

    override fun onDraw(c: Canvas) {
        val l = look ?: return
        if (!l.alive || !barShown || x < 0) return
        val bmp = l.frames.getOrNull(pose) ?: l.frames.firstOrNull() ?: return
        val s = scaleFor(bmp.height)
        val w = bmp.width * s
        val h = bmp.height * s
        val left = x.roundToInt().toFloat()
        val top = (height - h).roundToInt().toFloat()     // stands on the bar's bottom edge
        dst.set(left, top, left + w, top + h)
        c.withSave {
            if (facingRight) scale(-1f, 1f, dst.centerX(), dst.centerY())
            drawBitmap(bmp, null, dst, paint)
        }
    }

    private companion object {
        const val TICK_MS = 100L
        // Creature sheet frames: idle A, idle B, happy, refuse, eat A, eat B, sleep, attack.
        const val IDLE_A = 0
        const val IDLE_B = 1
        const val HAPPY = 2
        const val REFUSE = 3
        const val SLEEP = 6
    }
}
