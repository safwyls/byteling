package dev.byteling.app.ui

import android.content.Context
import android.media.AudioAttributes
import android.media.MediaPlayer
import android.media.SoundPool
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import android.util.Log

/**
 * The game's sounds and music on the phone, from the same clips the AMOLED-1.8 plays
 * (sounds/src, packed uncompressed into the APK's assets). The core says what to play each frame
 * through Core.audio(): [volume 0-3, music wanted, sound ids...]. Like the board, music stops
 * soon after the game stops asking for it, which also covers the app going to the background
 * (no frames are drawn then).
 */
object SoundPlayer {
    // In SoundId order (host.h); the names match audio.cpp and the files in sounds/src.
    private val EFFECTS = listOf(
        "move", "select", "back", "eat", "eat2", "refuse", "happy", "sad", "pet", "poop",
        "clean", "heal", "lightsoff", "lightson", "call", "gift", "shot", "trainhit",
        "miss", "shake", "win", "lose", "link", "hatch", "evolve", "death",
        "vs", "charge", "bshot", "bhit", "hurt", "bmiss", "ko",
    )
    private val MUSIC = listOf("", "mus_home", "mus_game", "mus_battle")   // MusicId order
    // Settings' sound level: 0 off, 1 quiet, 2 medium, 3 loud.
    private val GAIN = floatArrayOf(0f, 0.16f, 0.45f, 1f)
    private const val MUSIC_GAIN = 0.6f    // under the effects
    private const val DUCK = 0.45f          // while an effect plays
    private const val DUCK_MS = 450L
    private const val HOLD_MS = 600L        // music stops this long after the game last asked for it

    private val attrs = AudioAttributes.Builder()
        .setUsage(AudioAttributes.USAGE_GAME)
        .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
        .build()
    private var ctx: Context? = null
    private var pool: SoundPool? = null
    private val ids = IntArray(EFFECTS.size)
    private var player: MediaPlayer? = null
    private var track = 0
    private var level = 0
    private var lastAsked = 0L
    private var duckUntil = 0L
    private val main = Handler(Looper.getMainLooper())
    private val watchdog = object : Runnable {
        override fun run() {
            val now = SystemClock.uptimeMillis()
            if (track != 0 && now - lastAsked > HOLD_MS) stopMusic()
            else applyMusicVolume(now)
            main.postDelayed(this, 200)
        }
    }

    fun init(context: Context) {
        if (pool != null) return
        val app = context.applicationContext
        ctx = app
        val p = SoundPool.Builder().setMaxStreams(4).setAudioAttributes(attrs).build()
        EFFECTS.forEachIndexed { i, name ->
            ids[i] = try {
                app.assets.openFd("$name.wav").use { p.load(it, 1) }
            } catch (e: Exception) {
                Log.w("byteling", "sound $name: ${e.message}")
                0
            }
        }
        pool = p
        main.post(watchdog)
    }

    /** One frame's Core.audio(). */
    fun update(a: IntArray) {
        if (a.size < 2) return
        val now = SystemClock.uptimeMillis()
        level = a[0].coerceIn(0, 3)
        val g = GAIN[level]
        val p = pool
        if (p != null && g > 0f) {
            for (i in 2 until a.size) {
                val id = ids.getOrNull(a[i]) ?: 0
                if (id != 0) { p.play(id, g, g, 1, 0, 1f); duckUntil = now + DUCK_MS }
            }
        }
        val want = if (g > 0f) a[1].coerceIn(0, MUSIC.size - 1) else 0
        if (want != 0) {
            lastAsked = now
            if (want != track) startMusic(want)
        }
        applyMusicVolume(now)
    }

    private fun startMusic(t: Int) {
        stopMusic()
        val c = ctx ?: return
        try {
            val m = MediaPlayer()
            c.assets.openFd("${MUSIC[t]}.wav").use { m.setDataSource(it.fileDescriptor, it.startOffset, it.length) }
            m.setAudioAttributes(attrs)
            m.isLooping = true
            m.prepare()
            player = m
            track = t
            applyMusicVolume(SystemClock.uptimeMillis())
            m.start()
        } catch (e: Exception) {
            Log.w("byteling", "music ${MUSIC[t]}: ${e.message}")
        }
    }

    private fun applyMusicVolume(now: Long) {
        val m = player ?: return
        var v = GAIN[level] * MUSIC_GAIN
        if (now < duckUntil) v *= DUCK
        try { m.setVolume(v, v) } catch (_: IllegalStateException) {}
    }

    fun stopMusic() {
        player?.let { m ->
            try { m.stop() } catch (_: IllegalStateException) {}
            m.release()
        }
        player = null
        track = 0
    }
}
