package dev.byteling.app.nativecore

import android.graphics.Bitmap

/**
 * The Byteling game core: the board's firmware code (pet rules, screens, sprites, command API)
 * compiled for the phone. Thread-safe: every call takes the same native lock.
 */
object Core {
    init { System.loadLibrary("byteling") }

    const val W = 320
    /** The frame's height: 263, the AMOLED-1.8's layout, which has room for a bigger scene. */
    val H: Int = height()

    // frame() result bits
    const val CALLING = 1
    const val BUSY = 2
    const val ALIVE = 4

    external fun init(dir: String, now: Long, tz: Int)
    external fun frame(bitmap: Bitmap?, press: Boolean, dbl: Boolean, clear: Boolean, hold: Float,
                       tiltL: Boolean, tiltR: Boolean, jolt: Float, ms: Long, now: Long, tz: Int): Int
    external fun height(): Int
    /** The finger on the game screen, in frame pixels; the next frame turns it into taps and swipes. */
    external fun touch(down: Boolean, x: Int, y: Int)
    /** [volume 0-3, music wanted (0 none, 1 home, 2 game, 3 battle), sound ids since the last call...]. */
    external fun audio(): IntArray
    external fun save()
    /** Whether the phone has a step counter the app may read (shows walking in the game). */
    external fun setStepsAvailable(on: Boolean)
    /** Steps walked since the last call; returns the energy points walking gave the pet. */
    external fun addSteps(steps: Long, now: Long): Int
    external fun setWeather(code: Int, tempC: Float, isDay: Boolean, place: String)
    /** LINK screen peers, one per line: "uid species strength effort power stage name" (uid 1 = the board). */
    external fun setPeers(text: String, boardConnected: Boolean)
    /** A challenge from uid (1 = the board); the answer comes back as an "answer" event. */
    external fun linkChallenged(uid: Long, species: Int, strength: Int, effort: Int, power: Int, stage: Int,
                                name: String, seed: Long)
    external fun giftReceived(from: String, item: Int)
    /** The phone's pet sends a gift (item 0 treat, 1 pill, 2 energy) outside LINK; false within
     *  20 minutes of the last one. It goes out through pollEvents as a "gift" line. */
    external fun giftOut(uid: Long, item: Int): Boolean
    /** "species strength effort power stage name", or "" without a live pet: what nearby phones see. */
    external fun linkCard(): String
    external fun linkBattle(species: Int, strength: Int, effort: Int, power: Int, name: String, seed: Long, iAmA: Boolean)
    external fun linkDeclined()
    /** The same text commands the board takes over BLE (see api.h); replies are JSON. */
    external fun command(line: String): String
    /** Requests from the game, newline-separated: "scan 1", "challenge <uid> <seed>",
     *  "answer <1|0> <uid> <seed>", "gift <uid> treat|pill NAME", "sync". */
    external fun pollEvents(): String?
    /** "species strength effort power name", or "" if the pet can't battle right now. */
    external fun fighter(): String
    external fun cantBattleReason(): String
    external fun duelSeed(): Long
    /** [w, h, argb...] for one frame of a sheet (custom art included), or null. */
    external fun sheetFrame(name: String, frame: Int): IntArray?
    external fun speciesSheet(species: Int): String
    /** "" if this .spr can replace `name`, else the reason it can't. */
    external fun checkSprite(name: String, data: ByteArray): String
    external fun forgetSheet(name: String)
    /** [w, h, frames] of the built-in sheet, or null. */
    external fun builtinInfo(name: String): IntArray?
    external fun backgroundTick(dir: String, now: Long, tz: Int): Int
    external fun petName(): String
    /** The pet as a .bkp file, the same format boards write to their SD card. */
    external fun backup(): ByteArray?
    /** Replaces the phone's pet from a .bkp file (the phone's or a board's); "" or what was wrong. */
    external fun restore(data: ByteArray): String
    /** The current screen as ARGB pixels, W x H. */
    external fun framePixels(): IntArray

    fun screenshot(scale: Int = 4): Bitmap {
        val b = Bitmap.createBitmap(framePixels(), W, H, Bitmap.Config.ARGB_8888)
        return Bitmap.createScaledBitmap(b, W * scale, H * scale, false)
    }

    fun nowSec(): Long = System.currentTimeMillis() / 1000
    fun tzOffset(): Int = java.util.TimeZone.getDefault().getOffset(System.currentTimeMillis()) / 1000

    fun sheetBitmap(name: String, frame: Int): Bitmap? {
        val a = sheetFrame(name, frame) ?: return null
        val w = a[0]
        val h = a[1]
        return Bitmap.createBitmap(a, 2, w, w, h, Bitmap.Config.ARGB_8888)
    }
}
