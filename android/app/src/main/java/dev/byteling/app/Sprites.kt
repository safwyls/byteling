package dev.byteling.app

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.net.Uri
import dev.byteling.app.nativecore.Core
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * Custom sprites for the phone's pet: the same PNG sheets and .spr format as the board's web
 * page (frames side by side, square, frame size = image height; transparent pixels stay clear).
 */
object Sprites {
    data class SheetInfo(val name: String, val label: String)

    // Creatures by stage, each line in the same order (aurora, stardust, moth, meteor, gravity),
    // then the shared forms; Glytch and Bitrot also come in each line's colours.
    val SHEETS = listOf(
        SheetInfo("egg", "Egg"),
        SheetInfo("mote", "Mote"), SheetInfo("wickit", "Wickit"), SheetInfo("grit", "Grit"),
        SheetInfo("lumiveil", "Lumiveil"), SheetInfo("nebbit", "Nebbit"), SheetInfo("spinnet", "Spinnet"),
        SheetInfo("kindlet", "Kindlet"), SheetInfo("gravlet", "Gravlet"), SheetInfo("smoglet", "Smoglet"),
        SheetInfo("halomir", "Halomir"), SheetInfo("prismite", "Prismite"), SheetInfo("chrysalix", "Chrysalix"),
        SheetInfo("comette", "Comette"), SheetInfo("ringlet", "Ringlet"), SheetInfo("glytch", "Glytch"),
        SheetInfo("glytch_aurora", "Glytch (aurora)"), SheetInfo("glytch_stardust", "Glytch (stardust)"),
        SheetInfo("glytch_moth", "Glytch (moth)"), SheetInfo("glytch_meteor", "Glytch (meteor)"),
        SheetInfo("glytch_gravity", "Glytch (gravity)"),
        SheetInfo("borealyx", "Borealyx"), SheetInfo("nebulisk", "Nebulisk"), SheetInfo("hexmoth", "Hexmoth"),
        SheetInfo("bolidax", "Bolidax"), SheetInfo("pulsyx", "Pulsyx"), SheetInfo("oculord", "Oculord"),
        SheetInfo("bitrot", "Bitrot"),
        SheetInfo("bitrot_aurora", "Bitrot (aurora)"), SheetInfo("bitrot_stardust", "Bitrot (stardust)"),
        SheetInfo("bitrot_moth", "Bitrot (moth)"), SheetInfo("bitrot_meteor", "Bitrot (meteor)"),
        SheetInfo("bitrot_gravity", "Bitrot (gravity)"),
        SheetInfo("seraphex", "Seraphex"), SheetInfo("voidmantis", "Voidmantis"), SheetInfo("novarex", "Novarex"),
        SheetInfo("binaryx", "Binaryx"), SheetInfo("abyssmaw", "Abyssmaw"),
        SheetInfo("empyrean", "Empyrean"), SheetInfo("noctarch", "Noctarch"), SheetInfo("singulon", "Singulon"),
        SheetInfo("eclipsar", "Eclipsar"),
        SheetInfo("icons", "Icons"), SheetInfo("items", "Items"),
        SheetInfo("bg_dawn", "Scene: dawn"), SheetInfo("bg_day", "Scene: day"),
        SheetInfo("bg_dusk", "Scene: dusk"), SheetInfo("bg_night", "Scene: night"),
    )

    /** A creature's stage and how it's reached, from the game core (species.cpp). */
    data class Form(val stage: String, val how: String)

    /** Sheet name -> form, for the creature sheets only. */
    val FORMS: Map<String, Form> by lazy {
        runCatching {
            // the roster comes a page at a time ("next" while there's more)
            val forms = mutableMapOf<String, Form>()
            var from = 0
            while (true) {
                val page = org.json.JSONObject(Core.command("species $from"))
                val a = page.getJSONArray("species")
                for (i in 0 until a.length()) {
                    val o = a.getJSONObject(i)
                    forms[o.getString("sheet")] = Form(stageLabel(o.getString("stage")), o.getString("how"))
                }
                if (!page.has("next")) break
                from = page.getInt("next")
            }
            forms.toMap()
        }.getOrDefault(emptyMap())
    }

    /** "BABY II" -> "Baby II" */
    fun stageLabel(s: String) = s.split(' ').joinToString(" ") { w ->
        if (w.all { it == 'I' }) w else w.lowercase().replaceFirstChar { it.uppercase() }
    }

    private const val KEY = 0xF81F

    fun dir(ctx: Context) = File(ctx.filesDir, "sprites").apply { mkdirs() }
    fun isCustom(ctx: Context, name: String) = File(dir(ctx), "$name.spr").exists()

    /** A scene picture (one frame, any shape, no transparency) -> .spr bytes. 2x pictures are halved. */
    private fun sceneToSpr(name: String, bmp: Bitmap): Pair<ByteArray?, String?> {
        val info = Core.builtinInfo(name) ?: return null to "Unknown sheet"
        val sw = info[0]
        val sh = info[1]
        val step = when {
            bmp.width == sw && bmp.height == sh -> 1
            bmp.width == sw * 2 && bmp.height == sh * 2 -> 2
            else -> return null to "Scenes are ${sw}x$sh or ${sw * 2}x${sh * 2} px"
        }
        val buf = ByteBuffer.allocate(8 + sw * sh * 2).order(ByteOrder.LITTLE_ENDIAN)
        buf.put("BSPR".toByteArray()).put(1).put(sw.toByte()).put(sh.toByte()).put(1)
        val px = IntArray(bmp.width * bmp.height)
        bmp.getPixels(px, 0, bmp.width, 0, 0, bmp.width, bmp.height)
        for (y in 0 until sh) for (x in 0 until sw) {
            val c = px[y * step * bmp.width + x * step]
            var v = ((c shr 16 and 0xFF) shr 3 shl 11) or ((c shr 8 and 0xFF) shr 2 shl 5) or ((c and 0xFF) shr 3)
            if (v == KEY) v = 0xF81E
            buf.putShort(v.toShort())
        }
        return buf.array() to null
    }

    /** PNG sheet -> .spr bytes, or an error message. */
    fun pngToSpr(bmp: Bitmap, creature: Boolean = false): Pair<ByteArray?, String?> {
        val h = bmp.height
        val w = bmp.width
        if (h == 0 || w % h != 0)
            return null to "Width must be a whole number of square frames (this is ${w}x$h, so ${w.toFloat() / h} frames)"
        if (h > 255) return null to "Frames can be at most 255 px"
        val n = w / h
        if (n > 255) return null to "Too many frames"
        if (creature && n > 8) return null to "Creatures have at most 8 frames; this has $n (${h} px each)"
        if (creature && h > 96) return null to "Creature frames are at most 96 px; these are $h px. Scale it down by a whole factor"
        // Creature frames of an in-between size (40, 64, 80 px...) go onto the next size the game
        // scales cleanly (16/24/32/48/96), bottom-centred, so the art keeps its pixels.
        val f = if (creature) listOf(16, 24, 32, 48, 96).first { it >= h } else h
        val ox = (f - h) / 2
        val oy = f - h
        val buf = ByteBuffer.allocate(8 + f * f * n * 2).order(ByteOrder.LITTLE_ENDIAN)
        buf.put("BSPR".toByteArray()).put(1).put(f.toByte()).put(f.toByte()).put(n.toByte())
        val px = IntArray(w * h)
        bmp.getPixels(px, 0, w, 0, 0, w, h)
        for (fr in 0 until n) for (y in 0 until f) for (x in 0 until f) {
            val sx = x - ox
            val sy = y - oy
            if (sx < 0 || sx >= h || sy < 0 || sy >= h) { buf.putShort(KEY.toShort()); continue }
            val c = px[sy * w + fr * h + sx]
            val a = c ushr 24
            var v = KEY
            if (a >= 128) {
                val r = c shr 16 and 0xFF
                val g = c shr 8 and 0xFF
                val b = c and 0xFF
                v = (r shr 3 shl 11) or (g shr 2 shl 5) or (b shr 3)
                if (v == KEY) v = 0xF81E
            }
            buf.putShort(v.toShort())
        }
        return buf.array() to null
    }

    /** A picture -> .spr bytes for `name` (scenes, icons and creatures each have their rules), checked
     *  against what draws that sheet. */
    fun toSpr(name: String, bmp: Bitmap): Pair<ByteArray?, String?> {
        val (spr, err) = if (name.startsWith("bg_")) sceneToSpr(name, bmp) else pngToSpr(bmp, name != "icons" && name != "items")
        if (spr == null) return null to err
        val why = Core.checkSprite(name, spr)
        return if (why.isNotEmpty()) null to why.replaceFirstChar { it.uppercase() } else spr to null
    }

    /** Imports a PNG as the custom art for `name`. Returns null on success, else why not. */
    fun import(ctx: Context, name: String, uri: Uri): String? {
        val bmp = ctx.contentResolver.openInputStream(uri)?.use {
            BitmapFactory.decodeStream(it, null, BitmapFactory.Options().apply { inScaled = false })
        } ?: return "Couldn't read that image"
        val (spr, err) = if (name.startsWith("bg_")) sceneToSpr(name, bmp) else pngToSpr(bmp, name != "icons" && name != "items")
        if (spr == null) return err
        val why = Core.checkSprite(name, spr)
        if (why.isNotEmpty()) return why.replaceFirstChar { it.uppercase() }
        File(dir(ctx), "$name.spr").writeBytes(spr)
        Core.forgetSheet(name)
        return null
    }

    fun revert(ctx: Context, name: String) {
        File(dir(ctx), "$name.spr").delete()
        Core.forgetSheet(name)
    }

    /** The sheet in use, all frames side by side, as a PNG template to draw over. */
    fun exportPng(name: String): Bitmap? {
        val first = Core.sheetFrame(name, 0) ?: return null
        val w = first[0]
        val h = first[1]
        val n = Core.builtinInfo(name)?.get(2) ?: 1
        var frames = 0
        val list = ArrayList<IntArray>()
        for (f in 0 until maxOf(n, 1)) {
            val a = Core.sheetFrame(name, f) ?: break
            if (a[0] != w || a[1] != h) break
            list += a
            frames++
        }
        val out = Bitmap.createBitmap(w * frames, h, Bitmap.Config.ARGB_8888)
        list.forEachIndexed { i, a -> out.setPixels(a, 2, w, i * w, 0, w, h) }
        return out
    }
}
