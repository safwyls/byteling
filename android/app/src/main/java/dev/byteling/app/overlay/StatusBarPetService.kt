package dev.byteling.app.overlay

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.ServiceInfo
import android.graphics.Bitmap
import android.graphics.PixelFormat
import android.graphics.Rect
import android.hardware.input.InputManager
import android.os.Build
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.PowerManager
import android.view.Gravity
import android.view.WindowInsets
import android.view.WindowManager
import androidx.core.app.NotificationCompat
import androidx.core.content.ContextCompat
import dev.byteling.app.MainActivity
import dev.byteling.app.R
import dev.byteling.app.Sprites
import dev.byteling.app.nativecore.Core
import org.json.JSONObject
import java.util.concurrent.Executors

/**
 * Holds the status-bar walker's window. It's a foreground service because Android stops plain
 * background services within a minute, which would take the window with it.
 *
 * The pet's state comes from the game core: read every [POLL_MS], and while the app is closed the
 * service also brings the pet up to date every [TICK_SEC] so it falls asleep and wakes on time
 * (the 15-minute PetWorker still does the saving and the "calling" notification as before).
 */
class StatusBarPetService : Service() {
    private val main = Handler(Looper.getMainLooper())
    private val worker = Executors.newSingleThreadExecutor()
    private var wm: WindowManager? = null
    private var strip: PetStripView? = null
    private var screenOn = true

    // worker thread only
    private var lastTick = 0L
    private var sheet = ""
    private var frames: List<Bitmap> = emptyList()
    private var content = Rect(0, 0, 1, 1)
    private var tallest = 1f
    private var loadedAt = 0L

    private val poll = object : Runnable {
        override fun run() {
            refresh()
            main.postDelayed(this, POLL_MS)
        }
    }

    private val screen = object : BroadcastReceiver() {
        override fun onReceive(ctx: Context, intent: Intent) {
            screenOn = intent.action == Intent.ACTION_SCREEN_ON
            strip?.running = screenOn
            if (screenOn) refresh()
        }
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        // "Bring it in" on the notification comes through plain startService.
        if (intent?.action == ACTION_STOP) {
            StatusBarPet.setWanted(this, false)
            stopSelf()
            return START_NOT_STICKY
        }
        // Everything else is startForegroundService, so it has to go foreground even when about to stop.
        if (!goForeground()) { stopSelf(); return START_NOT_STICKY }
        if (!StatusBarPet.wanted(this) || !StatusBarPet.allowed(this)) { stopSelf(); return START_NOT_STICKY }
        if (strip == null && !addStrip()) { stopSelf(); return START_NOT_STICKY }
        return START_STICKY
    }

    override fun onDestroy() {
        main.removeCallbacks(poll)
        runCatching { unregisterReceiver(screen) }
        strip?.let { v -> runCatching { wm?.removeView(v) } }
        strip = null
        worker.shutdown()
        super.onDestroy()
    }

    private fun goForeground(): Boolean = runCatching {
        val nm = getSystemService(NotificationManager::class.java)
        nm.createNotificationChannel(NotificationChannel(CHANNEL, "Byteling in the status bar", NotificationManager.IMPORTANCE_MIN))
        val open = PendingIntent.getActivity(this, 0, Intent(this, MainActivity::class.java)
            .addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP), PendingIntent.FLAG_IMMUTABLE)
        val stop = PendingIntent.getService(this, 1, Intent(this, StatusBarPetService::class.java)
            .setAction(ACTION_STOP), PendingIntent.FLAG_IMMUTABLE)
        val n: Notification = NotificationCompat.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_launcher_fg)
            .setContentTitle("Your Byteling is in the status bar")   // the core may not be loaded yet
            .setContentIntent(open)
            .addAction(0, "Bring it in", stop)
            .setOngoing(true)
            .setSilent(true)
            .setPriority(NotificationCompat.PRIORITY_MIN)
            .build()
        if (Build.VERSION.SDK_INT >= 34) startForeground(NOTE_ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE)
        else startForeground(NOTE_ID, n)
    }.isSuccess

    private fun addStrip(): Boolean {
        val wm = getSystemService(WindowManager::class.java)
        val v = PetStripView(this)
        val lp = WindowManager.LayoutParams(
            WindowManager.LayoutParams.MATCH_PARENT, barHeight(wm),
            WindowManager.LayoutParams.TYPE_APPLICATION_OVERLAY,
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE or
                WindowManager.LayoutParams.FLAG_LAYOUT_IN_SCREEN or WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS,
            PixelFormat.TRANSLUCENT,
        ).apply {
            gravity = Gravity.TOP or Gravity.START
            title = "Byteling status bar"
            // Lay out over the status bar and the camera cutout instead of being pushed below them.
            if (Build.VERSION.SDK_INT >= 30) {
                fitInsetsTypes = 0
                layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
            } else if (Build.VERSION.SDK_INT >= 28) {
                layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
            }
            // Android 12+ only lets touches pass through another app's window up to this opacity
            // (0.8), and caps windows like this one to it anyway. Touches only reach this strip when
            // an app has hidden the status bar; the pet isn't drawn then, but the window is still there.
            if (Build.VERSION.SDK_INT >= 31)
                alpha = getSystemService(InputManager::class.java).maximumObscuringOpacityForTouch
        }
        v.onBarHeight = { h ->
            if (lp.height != h) { lp.height = h; runCatching { wm.updateViewLayout(v, lp) } }
        }
        if (runCatching { wm.addView(v, lp) }.isFailure) return false
        this.wm = wm
        strip = v
        screenOn = getSystemService(PowerManager::class.java).isInteractive
        v.running = screenOn
        ContextCompat.registerReceiver(this, screen, IntentFilter().apply {
            addAction(Intent.ACTION_SCREEN_ON)
            addAction(Intent.ACTION_SCREEN_OFF)
        }, ContextCompat.RECEIVER_NOT_EXPORTED)
        main.post(poll)
        return true
    }

    private fun barHeight(wm: WindowManager): Int {
        if (Build.VERSION.SDK_INT >= 30) {
            val h = wm.currentWindowMetrics.windowInsets.getInsetsIgnoringVisibility(WindowInsets.Type.statusBars()).top
            if (h > 0) return h
        }
        @Suppress("DiscouragedApi", "InternalInsetResource")
        val id = resources.getIdentifier("status_bar_height", "dimen", "android")
        return if (id != 0) resources.getDimensionPixelSize(id) else (24 * resources.displayMetrics.density).toInt()
    }

    private fun refresh() {
        if (!screenOn || worker.isShutdown) return
        runCatching {
            worker.execute {
                val look = runCatching { readPet() }.getOrNull() ?: return@execute
                main.post { strip?.show(look) }
            }
        }
    }

    /** Worker thread: the pet's state from the core, and its sprite frames when the sheet changes. */
    private fun readPet(): PetStripView.Look {
        val now = Core.nowSec()
        var st = JSONObject(Core.command("state"))
        // Not loaded yet (the service started without the app), or the app is closed and the pet
        // hasn't been brought up to date for a while: tick it, the same way PetWorker does.
        if (!st.has("species") || (!MainActivity.inForeground && now - lastTick >= TICK_SEC)) {
            Core.backgroundTick(filesDir.absolutePath, now, Core.tzOffset())
            lastTick = now
            st = JSONObject(Core.command("state"))
        }
        val name = st.optString("species", "egg")
        // Reload now and then too, so art imported in Settings turns up.
        if (name != sheet || frames.isEmpty() || now - loadedAt >= RELOAD_SEC) {
            val n = frameCount(name)
            frames = (0 until n).mapNotNull { Core.sheetBitmap(name, it) }
            content = drawnBox(name, n) ?: Rect(0, 0, frames.firstOrNull()?.width ?: 1, frames.firstOrNull()?.height ?: 1)
            tallest = tallestShare(name, content)
            sheet = name
            loadedAt = now
        }
        return PetStripView.Look(
            frames = frames,
            content = content,
            tallest = tallest,
            alive = st.optInt("alive") != 0,
            egg = st.optString("stage") == "EGG",
            asleep = st.optInt("asleep") != 0,
            calling = st.optInt("calling") != 0,
            sick = st.optInt("sick") != 0 || st.optInt("injured") != 0,
        )
    }

    private fun frameCount(name: String) = (Core.builtinInfo(name)?.get(2) ?: 1).coerceIn(1, 8)

    /** The drawn (non-transparent) pixels of all of a sheet's frames together, or null if none. */
    private fun drawnBox(name: String, n: Int): Rect? {
        var box: Rect? = null
        for (f in 0 until n) {
            val a = Core.sheetFrame(name, f) ?: continue
            val w = a[0]
            val h = a[1]
            for (y in 0 until h) for (x in 0 until w) {
                if (a[2 + y * w + x] ushr 24 == 0) continue
                val b = box
                if (b == null) box = Rect(x, y, x + 1, y + 1) else b.union(x, y, x + 1, y + 1)
            }
        }
        return box
    }

    /** The tallest drawn height, as a share of the frame, across the egg and every creature in the
     *  roster (custom art included). The game shows each creature's frame at the same size, so this
     *  is what decides how big each one looks next to the others. */
    private fun tallestShare(current: String, currentBox: Rect): Float {
        var best = currentBox.height().toFloat() / (frames.firstOrNull()?.height ?: currentBox.height())
        val sheets = Sprites.FORMS.keys + "egg"
        for (name in sheets) {
            if (name == current) continue
            val h = Core.builtinInfo(name)?.let { Core.sheetFrame(name, 0)?.get(1) } ?: continue
            val box = drawnBox(name, frameCount(name)) ?: continue
            best = maxOf(best, box.height().toFloat() / h)
        }
        return best.coerceIn(0.05f, 1f)
    }

    companion object {
        private const val CHANNEL = "statusbar"
        private const val NOTE_ID = 2          // PetWorker's calling notification is 1
        const val ACTION_STOP = "dev.byteling.app.STATUSBAR_STOP"
        private const val POLL_MS = 15_000L
        private const val TICK_SEC = 180L
        private const val RELOAD_SEC = 600L
    }
}
