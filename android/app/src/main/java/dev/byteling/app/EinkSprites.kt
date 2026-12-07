package dev.byteling.app

import android.graphics.Bitmap

/**
 * PNG art -> the e-ink board's ".gspr" format: 4 greys (2 bits) plus a transparency mask, the same
 * conversion tools/eink_assets.py uses for the built-in art.
 */
object EinkSprites {
    private data class Shape(val w: Int, val h: Int, val n: Int, val creature: Boolean)

    private fun shapeFor(name: String): Shape = when {
        name == "icons" -> Shape(16, 16, 17, false)
        name == "items" -> Shape(24, 24, 22, false)
        name.startsWith("bg_") -> Shape(250, 90, 1, false)
        else -> Shape(64, 64, 8, true)
    }

    private fun lum(c: Int): Float =
        0.299f * (c shr 16 and 0xFF) + 0.587f * (c shr 8 and 0xFF) + 0.114f * (c and 0xFF)

    /** Returns the .gspr bytes, or an error message. */
    fun convert(name: String, bmp: Bitmap): Pair<ByteArray?, String?> {
        val sh = shapeFor(name)
        val w = bmp.width
        val h = bmp.height
        val px = IntArray(w * h)
        bmp.getPixels(px, 0, w, 0, 0, w, h)
        // frames: n frames of fw x fh in the target, read from the picture
        val n: Int
        val fs: Int   // source frame size (square sheets)
        if (sh.n == 1) {
            if (!(w == sh.w && h == sh.h) && !(w == sh.w * 2 && h == sh.h * 2))
                return null to "Scenes are ${sh.w}x${sh.h} (or ${sh.w * 2}x${sh.h * 2}) px; this is ${w}x$h"
            n = 1
            fs = 0
        } else {
            if (h == 0 || w % h != 0) return null to "Width must be a whole number of square frames (this is ${w}x$h)"
            fs = h
            n = w / h
            if (sh.creature) {
                if (n !in 1..8) return null to "Creatures have 1-8 frames; this has $n"
                if (fs > sh.w * 2 || (fs > sh.w && fs != sh.w * 2)) return null to "Creature frames are at most ${sh.w} px (or exactly ${sh.w * 2}, halved); these are $fs"
            } else {
                // item sheets from before the energy treat's jar (19 frames) are still fine
                val need = if (name == "items") 19 else sh.n
                if (n < need) return null to "$name needs $need frames; this has $n"
                if (fs != sh.w && fs != sh.w * 2) return null to "$name frames are ${sh.w} (or ${sh.w * 2}) px; these are $fs"
            }
        }
        val frames = if (sh.creature) n else minOf(n, sh.n)
        val total = sh.w * sh.h * frames
        val lv = ByteArray(total)
        val mask = BooleanArray(total)
        val step = when {
            sh.n == 1 -> if (w == sh.w) 1 else 2
            fs > sh.w -> 2
            else -> 1
        }
        val srcFrame = if (sh.n == 1) 0 else fs / step   // frame size after halving
        val ox = if (sh.creature) (sh.w - srcFrame) / 2 else 0
        val oy = if (sh.creature) sh.h - srcFrame else 0
        val lums = ArrayList<Float>()
        val tmp = IntArray(total)
        for (f in 0 until frames) for (y in 0 until sh.h) for (x in 0 until sh.w) {
            val i = (f * sh.h + y) * sh.w + x
            val sx: Int
            val sy: Int
            if (sh.n == 1) { sx = x * step; sy = y * step } else {
                val fx = x - ox
                val fy = y - oy
                if (fx < 0 || fy < 0 || fx >= srcFrame || fy >= srcFrame) continue
                sx = f * fs + fx * step
                sy = fy * step
            }
            val c = px[sy * w + sx]
            val a = c ushr 24
            if (sh.n != 1 && a < 128) continue
            mask[i] = true
            tmp[i] = c
            lums.add(lum(c))
        }
        if (lums.isEmpty()) return null to "The picture is empty"
        // cut points from the art's own spread of tones (like the built-in conversion)
        lums.sort()
        val cuts = if (sh.creature) {
            val lo = lums[(lums.size * 0.08).toInt()]
            val hi = lums[(lums.size * 0.90).toInt().coerceAtMost(lums.size - 1)]
            val span = maxOf(hi - lo, 40f)
            floatArrayOf(lo + span * 0.22f, lo + span * 0.5f, lo + span * 0.8f)
        } else floatArrayOf(70f, 130f, 200f)
        for (i in 0 until total) {
            if (!mask[i]) continue
            val l = lum(tmp[i])
            lv[i] = (if (l < cuts[0]) 0 else if (l < cuts[1]) 1 else if (l < cuts[2]) 2 else 3).toByte()
        }
        val out = ByteArray(8 + (total + 3) / 4 + (total + 7) / 8)
        "GSPR".toByteArray().copyInto(out, 0)
        out[4] = 1
        out[5] = sh.w.toByte()
        out[6] = sh.h.toByte()
        out[7] = frames.toByte()
        val gOff = 8
        val kOff = 8 + (total + 3) / 4
        for (i in 0 until total) {
            out[gOff + (i shr 2)] = (out[gOff + (i shr 2)].toInt() or (lv[i].toInt() shl (6 - 2 * (i and 3)))).toByte()
            if (mask[i]) out[kOff + (i shr 3)] = (out[kOff + (i shr 3)].toInt() or (0x80 ushr (i and 7))).toByte()
        }
        return out to null
    }
}
