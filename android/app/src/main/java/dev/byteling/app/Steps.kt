package dev.byteling.app

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.os.Build
import android.os.SystemClock
import androidx.core.content.ContextCompat
import dev.byteling.app.nativecore.Core
import kotlin.math.abs

/**
 * Walking for the phone's pet: the phone's own step counter (TYPE_STEP_COUNTER), which keeps
 * counting while the app is closed. It reports a running total since the phone booted, so the
 * steps since the app last looked are the difference, and nothing needs to run in the background.
 */
class Steps(private val ctx: Context) : SensorEventListener {
    private val sm = ctx.getSystemService(Context.SENSOR_SERVICE) as SensorManager
    private val sensor: Sensor? = sm.getDefaultSensor(Sensor.TYPE_STEP_COUNTER)
    private val prefs = ctx.getSharedPreferences("steps", Context.MODE_PRIVATE)
    private var listening = false

    val present: Boolean get() = sensor != null

    /** Android 10+ asks the user before an app may read steps. */
    fun permitted(): Boolean = Build.VERSION.SDK_INT < 29 ||
        ContextCompat.checkSelfPermission(ctx, Manifest.permission.ACTIVITY_RECOGNITION) == PackageManager.PERMISSION_GRANTED

    /** Whether to ask for the permission: there's a step counter, and we haven't asked before. */
    fun shouldAsk(): Boolean = present && !permitted() && !prefs.getBoolean("asked", false)
    fun asked() = prefs.edit().putBoolean("asked", true).apply()

    fun start() {
        val ok = present && permitted()
        Core.setStepsAvailable(ok)
        val s = sensor ?: return
        if (ok && !listening) listening = sm.registerListener(this, s, SensorManager.SENSOR_DELAY_NORMAL)
    }

    fun stop() {
        if (listening) sm.unregisterListener(this)
        listening = false
    }

    override fun onSensorChanged(e: SensorEvent) {
        val total = e.values[0].toLong()
        val boot = System.currentTimeMillis() - SystemClock.elapsedRealtime()   // when the phone last started
        val lastTotal = prefs.getLong("total", -1)
        val sameBoot = abs(boot - prefs.getLong("boot", 0)) < 60_000
        val walked = when {
            lastTotal < 0 -> 0L                                    // first look: start counting from now
            sameBoot && total >= lastTotal -> total - lastTotal
            else -> total                                          // the phone restarted: its count did too
        }
        prefs.edit().putLong("total", total).putLong("boot", boot).apply()
        if (walked > 0) Core.addSteps(walked, Core.nowSec())
    }

    override fun onAccuracyChanged(s: Sensor?, accuracy: Int) {}
}
