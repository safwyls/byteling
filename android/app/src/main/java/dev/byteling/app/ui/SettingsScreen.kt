package dev.byteling.app.ui

import android.content.ComponentName
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.Bitmap
import android.provider.Settings
import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.compose.LifecycleResumeEffect
import dev.byteling.app.AppViewModel
import dev.byteling.app.overlay.StatusBarPet
import dev.byteling.app.Sprites
import dev.byteling.app.nativecore.Core

@Composable
fun SettingsScreen(vm: AppViewModel, onSay: (String) -> Unit) {
    val ctx = LocalContext.current
    val tilt by vm.tilt.collectAsState()
    val shake by vm.shake.collectAsState()
    val haptics by vm.haptics.collectAsState()
    val notify by vm.notify.collectAsState()
    val pet by vm.petSettings.collectAsState()
    LaunchedEffect(Unit) { vm.loadPetSettings() }
    var newEgg by remember { mutableStateOf(false) }
    var restoreUri by remember { mutableStateOf<Uri?>(null) }
    val backupFile = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/octet-stream")) { uri: Uri? ->
        if (uri != null) vm.backupTo(uri)
    }
    val restoreFile = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri: Uri? ->
        if (uri != null) restoreUri = uri
    }

    Column(Modifier.verticalScroll(rememberScrollState()).padding(vertical = 8.dp)) {
        Card("Controls") {
            ToggleRow("Tilt the phone to move the cursor", tilt) { vm.setPref("tilt", it) }
            ToggleRow("Shake the phone to clean and train", shake) { vm.setPref("shake", it) }
            ToggleRow("Vibrate on button presses", haptics) { vm.setPref("haptics", it) }
            ToggleRow("Notify me when it calls", notify) { vm.setPref("notify", it) }
            Text("While the app is closed, the pet is checked every 15 minutes (Android's shortest interval).",
                color = Pal.dim, fontSize = 12.sp)
        }
        StatusBarCard()
        HandheldCard()
        Card("Your phone's Byteling") {
            val s = pet
            if (s != null) SettingsEditor(s, onSet = { k, v -> vm.petSet(k, v) }, boardOnly = false)
            Spacer(Modifier.height(8.dp))
            Row {
                FilledTonalButton(onClick = { backupFile.launch(vm.backupFileName()) }, modifier = Modifier.weight(1f)) { Text("Back up to a file") }
                Spacer(Modifier.width(8.dp))
                OutlinedButton(onClick = { restoreFile.launch(arrayOf("*/*")) }, modifier = Modifier.weight(1f)) { Text("Restore from a file") }
            }
            Text("A .bkp file, the same kind boards keep on their SD card: a board's backup restores here too.",
                color = Pal.dim, fontSize = 12.sp)
            Spacer(Modifier.height(8.dp))
            OutlinedButton(onClick = { newEgg = true }) { Text("New egg", color = Pal.warn) }
        }
        SpritesCard(onSay)
        Card("About") {
            val ver = remember { runCatching { ctx.packageManager.getPackageInfo(ctx.packageName, 0).versionName }.getOrNull() ?: "" }
            Text("Byteling $ver. The pet on your phone runs the board's own game code, so pets move between them unchanged.",
                color = Pal.dim, fontSize = 13.sp)
        }
        Spacer(Modifier.height(24.dp))
    }
    restoreUri?.let { uri ->
        AlertDialog(
            onDismissRequest = { restoreUri = null },
            title = { Text("Replace your phone's pet?") },
            text = { Text("${Core.petName()} is replaced by the pet in the file. Back it up first if you want to keep it.") },
            confirmButton = { TextButton(onClick = { restoreUri = null; vm.restoreFrom(uri) }) { Text("Replace") } },
            dismissButton = { TextButton(onClick = { restoreUri = null }) { Text("Cancel") } },
        )
    }
    if (newEgg) AlertDialog(
        onDismissRequest = { newEgg = false },
        title = { Text("Start over?") },
        text = { Text("Your phone's current Byteling is gone for good.") },
        confirmButton = { TextButton(onClick = { newEgg = false; vm.petNewEgg() }) { Text("New egg") } },
        dismissButton = { TextButton(onClick = { newEgg = false }) { Text("Cancel") } },
    )
}

/** The pet walking along the top of the screen, under the clock and icons. */
@Composable
private fun StatusBarCard() {
    val ctx = LocalContext.current
    var on by remember { mutableStateOf(StatusBarPet.wanted(ctx)) }
    var allowed by remember { mutableStateOf(StatusBarPet.allowed(ctx)) }
    // Back from the permission page, or "Bring it in" pressed on the notification.
    LifecycleResumeEffect(Unit) {
        on = StatusBarPet.wanted(ctx)
        allowed = StatusBarPet.allowed(ctx)
        onPauseOrDispose {}
    }
    Card("Status bar") {
        ToggleRow("Let your Byteling walk along the status bar", on) {
            on = it
            StatusBarPet.setWanted(ctx, it)
            if (it && !allowed) ctx.startActivity(StatusBarPet.permissionIntent(ctx))
            else StatusBarPet.sync(ctx)
        }
        Text("It walks behind the clock and icons, sleeps when your pet sleeps, and hides when an app goes " +
            "full screen. Android shows a notification while it's out, and draws it slightly see-through.",
            color = Pal.dim, fontSize = 12.sp)
        if (on && !allowed) {
            Text("Needs \"Display over other apps\" for Byteling.", color = Pal.warn, fontSize = 12.sp)
            OutlinedButton(onClick = { ctx.startActivity(StatusBarPet.permissionIntent(ctx)) }) { Text("Allow it") }
        }
    }
}

/** For a handheld with buttons (RG Rotate and the like): start in the pet instead of a launcher. */
@Composable
private fun HandheldCard() {
    val ctx = LocalContext.current
    val pm = ctx.packageManager
    val alias = remember { ComponentName(ctx, "dev.byteling.app.HomeAlias") }
    var home by remember {
        mutableStateOf(pm.getComponentEnabledSetting(alias) == PackageManager.COMPONENT_ENABLED_STATE_ENABLED)
    }
    Card("Handheld") {
        Text("Gamepad: ✚ moves, A selects (hold 1 s on the grave for a new egg), B goes back, X shakes, " +
            "L1/R1 switch tabs.", color = Pal.dim, fontSize = 12.sp)
        ToggleRow("Offer Byteling as the home screen", home) {
            pm.setComponentEnabledSetting(alias,
                if (it) PackageManager.COMPONENT_ENABLED_STATE_ENABLED else PackageManager.COMPONENT_ENABLED_STATE_DISABLED,
                PackageManager.DONT_KILL_APP)
            home = it
        }
        Text(if (home) "Press Home and choose Byteling, Always. To go back, turn this off and pick your old launcher."
            else "For a device that's mainly a pet: it starts in Byteling and Home returns to it.",
            color = Pal.dim, fontSize = 12.sp)
        if (home) OutlinedButton(onClick = {
            ctx.startActivity(Intent(Settings.ACTION_SETTINGS).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
        }) { Text("Android settings") }
    }
}

@Composable
private fun SpritesCard(onSay: (String) -> Unit) {
    val ctx = LocalContext.current
    var target by remember { mutableStateOf<String?>(null) }
    val refresh = remember { mutableIntStateOf(0) }
    val pick = rememberLauncherForActivityResult(ActivityResultContracts.GetContent()) { uri: Uri? ->
        val name = target ?: return@rememberLauncherForActivityResult
        if (uri != null) {
            val err = Sprites.import(ctx, name, uri)
            onSay(err ?: "Using your art for $name")
            refresh.intValue++
        }
    }
    var exporting by remember { mutableStateOf<String?>(null) }
    val save = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("image/png")) { uri: Uri? ->
        val name = exporting ?: return@rememberLauncherForActivityResult
        if (uri != null) {
            val bmp = Sprites.exportPng(name)
            val ok = bmp != null && runCatching {
                ctx.contentResolver.openOutputStream(uri)?.use { bmp.compress(Bitmap.CompressFormat.PNG, 100, it) } == true
            }.getOrDefault(false)
            onSay(if (ok) "Saved $name.png" else "Couldn't save")
        }
    }
    Card("Your own sprites") {
        Text(
            "Replace any art on the phone with a PNG sheet: frames side by side, all square (frame size = image " +
                "height). Creatures: up to 8 frames facing left (idle A, idle B, happy, refuse, eat A, eat B, sleep, " +
                "attack), 16-96 px. Icons and items keep their frame order, at full or half size. Scenes are one " +
                "160×58 picture (or 320×116). Save a sheet as a template to draw over. The same PNGs work on the " +
                "board's web page.",
            color = Pal.dim, fontSize = 12.sp,
        )
        val spoil = rememberSpoilers()
        SpoilerToggle(spoil)
        refresh.intValue
        for (s in Sprites.SHEETS) {
            val custom = Sprites.isCustom(ctx, s.name)
            Row(Modifier.fillMaxWidth().padding(vertical = 4.dp), verticalAlignment = Alignment.CenterVertically) {
                key(s.name, refresh.intValue) { SpriteView(s.name, 44, frameOverride = 0) }
                Spacer(Modifier.width(8.dp))
                Column(Modifier.weight(1f)) {
                    Text(s.label, color = Pal.text, fontSize = 14.sp)
                    Text(if (custom) "custom" else "built in", color = if (custom) Pal.good else Pal.dim, fontSize = 11.sp)
                    FormText(s.name, spoil.value)
                }
                TextButton(onClick = { target = s.name; pick.launch("image/png") }) { Text("Import") }
                TextButton(onClick = { exporting = s.name; save.launch("${s.name}.png") }) { Text("Save") }
                if (custom) TextButton(onClick = { Sprites.revert(ctx, s.name); refresh.intValue++; onSay("Back to the built-in ${s.label}") }) {
                    Text("Revert", color = Pal.warn)
                }
            }
        }
    }
}
