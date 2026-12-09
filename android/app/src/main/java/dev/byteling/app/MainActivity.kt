package dev.byteling.app

import android.Manifest
import android.content.Intent
import android.content.pm.ActivityInfo
import android.content.pm.PackageManager
import android.os.Build
import android.os.Bundle
import android.view.KeyEvent
import androidx.activity.OnBackPressedCallback
import android.widget.Toast
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.viewModels
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.systemBarsPadding
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.NavigationBarItemDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.sp
import androidx.core.content.ContextCompat
import dev.byteling.app.nativecore.Core
import dev.byteling.app.ui.BoardScreen
import dev.byteling.app.ui.BytelingTheme
import dev.byteling.app.ui.Gamepad
import dev.byteling.app.ui.Pal
import dev.byteling.app.ui.PetScreen
import dev.byteling.app.ui.SettingsScreen
import dev.byteling.app.work.PetWorker

class MainActivity : ComponentActivity() {
    private val vm: AppViewModel by viewModels()
    private var afterPermission: (() -> Unit)? = null
    private val tabState = mutableIntStateOf(0)
    private val tabs = 3
    private var isHome = false

    private val blePerms = registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { res ->
        if (res.values.all { it }) { afterPermission?.invoke(); vm.nearbyReady() }
        else Toast.makeText(this, "Bluetooth permission is needed to talk to the board", Toast.LENGTH_LONG).show()
        afterPermission = null
    }
    private val notePerm = registerForActivityResult(ActivityResultContracts.RequestPermission()) { }
    private val steps by lazy { Steps(this) }
    private val stepsPerm = registerForActivityResult(ActivityResultContracts.RequestPermission()) { steps.start() }

    private fun withBle(then: () -> Unit) {
        val need = if (Build.VERSION.SDK_INT >= 31)
            arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT,
                Manifest.permission.BLUETOOTH_ADVERTISE)
        else arrayOf(Manifest.permission.ACCESS_FINE_LOCATION)
        val missing = need.filter { ContextCompat.checkSelfPermission(this, it) != PackageManager.PERMISSION_GRANTED }
        if (!vm.board.bluetoothOn) { Toast.makeText(this, "Turn Bluetooth on first", Toast.LENGTH_SHORT).show(); return }
        if (missing.isEmpty()) then() else { afterPermission = then; blePerms.launch(missing.toTypedArray()) }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        // A square screen (the RG Rotate's 720x720) keeps its natural orientation; asking for
        // portrait there could turn the picture relative to the buttons. Phones stay portrait.
        val b = windowManager.currentWindowMetrics.bounds
        val square = minOf(b.width(), b.height()).toFloat() / maxOf(b.width(), b.height()) > 0.8f
        requestedOrientation = if (square) ActivityInfo.SCREEN_ORIENTATION_NOSENSOR
            else ActivityInfo.SCREEN_ORIENTATION_PORTRAIT
        isHome = intent?.hasCategory(Intent.CATEGORY_HOME) == true
        // Back on another tab returns to the pet; as the home screen, back never leaves.
        onBackPressedDispatcher.addCallback(this, object : OnBackPressedCallback(true) {
            override fun handleOnBackPressed() {
                when {
                    tabState.intValue != 0 -> tabState.intValue = 0
                    isHome -> {}
                    else -> { isEnabled = false; onBackPressedDispatcher.onBackPressed(); isEnabled = true }
                }
            }
        })
        // One permission prompt per launch: notifications first, then (next time, if need be) the
        // step counter, since walking gives the pet energy (Android 10+ asks; we ask once).
        if (Build.VERSION.SDK_INT >= 33 && vm.notify.value &&
            ContextCompat.checkSelfPermission(this, Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
        ) {
            notePerm.launch(Manifest.permission.POST_NOTIFICATIONS)
        } else if (Build.VERSION.SDK_INT >= 29 && steps.shouldAsk()) {
            steps.asked()
            stepsPerm.launch(Manifest.permission.ACTIVITY_RECOGNITION)
        }

        setContent {
            BytelingTheme {
                var tab by tabState
                val toast by vm.toast.collectAsState()
                val showPet by vm.showPet.collectAsState()
                LaunchedEffect(toast) {
                    toast?.let { Toast.makeText(this@MainActivity, it, Toast.LENGTH_SHORT).show(); vm.toastShown() }
                }
                LaunchedEffect(showPet) { if (showPet > 0) tab = 0 }
                val permRequest by vm.permRequest.collectAsState()
                LaunchedEffect(permRequest) { if (permRequest > 0) withBle { vm.nearbyReady() } }
                Column(Modifier.fillMaxSize().background(Pal.bg).systemBarsPadding()) {
                    Box(Modifier.weight(1f)) {
                        when (tab) {
                            0 -> PetScreen(vm)
                            1 -> BoardScreen(vm) { withBle(it) }
                            else -> SettingsScreen(vm) { Toast.makeText(this@MainActivity, it, Toast.LENGTH_SHORT).show() }
                        }
                    }
                    NavigationBar(containerColor = Pal.bar) {
                        val colors = NavigationBarItemDefaults.colors(
                            selectedTextColor = Pal.acc, unselectedTextColor = Pal.dim,
                            selectedIconColor = Pal.bg, unselectedIconColor = Pal.dim, indicatorColor = Pal.acc,
                        )
                        listOf("◉" to "Pet", "⇄" to "Board", "⚙" to "Settings").forEachIndexed { i, (icon, label) ->
                            NavigationBarItem(
                                selected = tab == i, onClick = { tab = i },
                                icon = { Text(icon, fontSize = 20.sp) }, label = { Text(label) }, colors = colors,
                            )
                        }
                    }
                }
            }
        }
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean =
        Gamepad.handle(event, tabState.intValue, tabs) { tabState.intValue = it } || super.dispatchKeyEvent(event)

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        // Home pressed while we're the home screen: back to the pet.
        if (intent.hasCategory(Intent.CATEGORY_HOME)) { isHome = true; tabState.intValue = 0 }
    }

    override fun onResume() {
        super.onResume()
        inForeground = true
        vm.nearby.setForeground(true)
        steps.start()
        androidx.core.app.NotificationManagerCompat.from(this).cancel(PetWorker.NOTE_ID)
        // Also catches the return from "Display over other apps" after the user allowed it.
        dev.byteling.app.overlay.StatusBarPet.sync(this)
    }

    override fun onPause() {
        super.onPause()
        inForeground = false
        vm.nearby.setForeground(false)
        steps.stop()
        Core.save()
    }

    companion object {
        @Volatile var inForeground = false
    }
}
