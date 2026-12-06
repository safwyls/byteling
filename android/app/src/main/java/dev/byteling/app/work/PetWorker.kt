package dev.byteling.app.work

import android.Manifest
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.os.Build
import androidx.core.app.NotificationCompat
import androidx.core.app.NotificationManagerCompat
import androidx.core.content.ContextCompat
import androidx.work.CoroutineWorker
import androidx.work.ExistingPeriodicWorkPolicy
import androidx.work.PeriodicWorkRequestBuilder
import androidx.work.WorkManager
import androidx.work.WorkerParameters
import dev.byteling.app.MainActivity
import dev.byteling.app.R
import dev.byteling.app.nativecore.Core
import java.util.concurrent.TimeUnit

/**
 * Keeps the phone's pet living while the app is closed: every 15 minutes (Android's shortest
 * period) it brings the pet up to date, saves it, and notifies if the pet is calling.
 */
class PetWorker(ctx: Context, params: WorkerParameters) : CoroutineWorker(ctx, params) {
    override suspend fun doWork(): Result {
        val flags = Core.backgroundTick(applicationContext.filesDir.absolutePath, Core.nowSec(), Core.tzOffset())
        val calling = flags and Core.CALLING != 0
        if (calling && !MainActivity.inForeground && notificationsOn(applicationContext)) notifyCalling(applicationContext)
        if (!calling) NotificationManagerCompat.from(applicationContext).cancel(NOTE_ID)
        return Result.success()
    }

    companion object {
        private const val WORK = "pet-tick"
        private const val CHANNEL = "calls"
        const val NOTE_ID = 1

        fun schedule(ctx: Context, on: Boolean) {
            val wm = WorkManager.getInstance(ctx)
            if (!on) { wm.cancelUniqueWork(WORK); return }
            val req = PeriodicWorkRequestBuilder<PetWorker>(15, TimeUnit.MINUTES).build()
            wm.enqueueUniquePeriodicWork(WORK, ExistingPeriodicWorkPolicy.KEEP, req)
        }

        fun notificationsOn(ctx: Context) =
            ctx.getSharedPreferences("app", Context.MODE_PRIVATE).getBoolean("notify", true)

        fun notifyCalling(ctx: Context) {
            if (Build.VERSION.SDK_INT >= 33 &&
                ContextCompat.checkSelfPermission(ctx, Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
            ) return
            val nm = ctx.getSystemService(NotificationManager::class.java)
            nm.createNotificationChannel(NotificationChannel(CHANNEL, "Your Byteling calling", NotificationManager.IMPORTANCE_DEFAULT))
            val open = PendingIntent.getActivity(ctx, 0, Intent(ctx, MainActivity::class.java)
                .addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP), PendingIntent.FLAG_IMMUTABLE)
            val n = NotificationCompat.Builder(ctx, CHANNEL)
                .setSmallIcon(R.drawable.ic_launcher_fg)
                .setContentTitle("${Core.petName()} is calling")
                .setContentText("It needs something. Food, cleaning, or the lights?")
                .setContentIntent(open)
                .setAutoCancel(true)
                .setOnlyAlertOnce(true)
                .build()
            runCatching { NotificationManagerCompat.from(ctx).notify(NOTE_ID, n) }
        }
    }
}
