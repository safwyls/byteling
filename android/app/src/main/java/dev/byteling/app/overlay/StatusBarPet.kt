package dev.byteling.app.overlay

import android.app.NotificationManager
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.provider.Settings
import androidx.core.content.edit
import androidx.core.net.toUri

/**
 * The pet in the status bar: a small copy of the phone's Byteling that walks along the top of the
 * screen. Android gives apps no way to draw inside the status bar, so this is an overlay window
 * ("Display over other apps") the height of the bar, placed under it: the pet shows through the
 * bar's clear background and the clock and icons draw over it.
 */
object StatusBarPet {
    private const val PREF = "statusbar_pet"

    private fun prefs(ctx: Context) = ctx.getSharedPreferences("app", Context.MODE_PRIVATE)
    fun wanted(ctx: Context) = prefs(ctx).getBoolean(PREF, false)
    fun setWanted(ctx: Context, on: Boolean) = prefs(ctx).edit { putBoolean(PREF, on) }

    /** Whether the user has allowed "Display over other apps". */
    fun allowed(ctx: Context) = Settings.canDrawOverlays(ctx)

    /** The system page where the user allows it. */
    fun permissionIntent(ctx: Context): Intent =
        Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION, "package:${ctx.packageName}".toUri())

    private var window: StatusBarWindow? = null

    /** Puts the pet out or brings it in to match the setting and the permission. Main thread. */
    fun sync(ctx: Context) {
        val app = ctx.applicationContext
        // 1.5.0 held it with a foreground service and its notification; that channel is gone now.
        app.getSystemService(NotificationManager::class.java)?.deleteNotificationChannel("statusbar")
        val want = wanted(app) && allowed(app)
        if (want && window == null) window = StatusBarWindow(app).takeIf { it.open() }
        else if (!want) { window?.close(); window = null }
    }
}

/** Puts the pet back after a reboot or an app update, if it was out. */
class StatusBarPetBoot : BroadcastReceiver() {
    override fun onReceive(ctx: Context, intent: Intent) {
        if (intent.action == Intent.ACTION_BOOT_COMPLETED || intent.action == Intent.ACTION_MY_PACKAGE_REPLACED)
            StatusBarPet.sync(ctx)
    }
}
