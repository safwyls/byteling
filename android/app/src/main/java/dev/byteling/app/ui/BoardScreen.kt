package dev.byteling.app.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.FilterQuality
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.IntSize
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.byteling.app.AppViewModel
import dev.byteling.app.ble.BoardLink
import dev.byteling.app.nativecore.Core
import kotlinx.coroutines.delay
import org.json.JSONObject
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

@Composable
fun BoardScreen(vm: AppViewModel, requestBle: (() -> Unit) -> Unit) {
    val status by vm.board.status.collectAsState()
    val state by vm.board.state.collectAsState()
    val found by vm.board.found.collectAsState()
    val busy by vm.busy.collectAsState()
    val msg by vm.board.message.collectAsState()
    var page by rememberSaveable { mutableStateOf<String?>(null) }
    if (page != null && status == BoardLink.Status.CONNECTED) {
        androidx.activity.compose.BackHandler { page = null }
        CardPage(vm, page!!) { page = null }
        return
    }

    Column(Modifier.verticalScroll(rememberScrollState()).padding(vertical = 8.dp)) {
        if (msg != null) Card { Text(msg!!, color = Pal.gold, fontFamily = Mono, fontSize = 13.sp) }

        when (status) {
            BoardLink.Status.CONNECTED -> {
                if (state != null) {
                    BoardPetCard(state!!)
                    CareCard(vm, state!!)
                    SyncCard(vm, busy)
                    val eink = state!!.optString("board") == "wio-eink"
                    if (eink) BoardSpritesCard(vm) else BoardWifiCard(vm, state!!)
                    BoardSettingsCard(vm, eink)
                    if (!eink) SdCardCard(vm) { page = it }
                    BoardLogCard(vm)
                } else Card { Text("Connected, waiting for the board…", color = Pal.dim) }
                Card {
                    Row {
                        OutlinedButton(onClick = { vm.board.disconnect() }) { Text("Disconnect") }
                        if (state?.optBoolean("led") == true) {
                            Spacer(Modifier.width(8.dp))
                            OutlinedButton(onClick = { vm.boardLed() }) { Text("Flash LED") }
                        }
                    }
                }
            }
            else -> ConnectCard(vm, status, found, requestBle)
        }
        Spacer(Modifier.height(24.dp))
    }
}

@Composable
private fun ConnectCard(vm: AppViewModel, status: BoardLink.Status, found: List<BoardLink.Found>,
                        requestBle: (() -> Unit) -> Unit) {
    Card("Connect a board") {
        Text(
            "Link a Byteling board to see its pet, care for it remotely, set it up, move pets between it and " +
                "your phone, and battle it. Your phone's own pet works without a board.",
            color = Pal.dim, fontSize = 13.sp,
        )
        Spacer(Modifier.height(10.dp))
        when (status) {
            BoardLink.Status.SCANNING -> Row(verticalAlignment = Alignment.CenterVertically) {
                CircularProgressIndicator(Modifier.size(18.dp), strokeWidth = 2.dp)
                Spacer(Modifier.width(10.dp)); Text("Looking for boards…", color = Pal.text)
            }
            BoardLink.Status.CONNECTING -> Text("Connecting…", color = Pal.text)
            BoardLink.Status.ASLEEP -> Text("The board is asleep. Press its button and it reconnects.", color = Pal.text)
            else -> Row {
                Button(onClick = { requestBle { vm.board.scan() } }) { Text("Scan") }
                val last = vm.board.lastAddress
                if (last != null) {
                    Spacer(Modifier.width(8.dp))
                    OutlinedButton(onClick = { requestBle { vm.board.connect(last) } }) { Text("Reconnect last") }
                }
            }
        }
        for (f in found) {
            Row(
                Modifier.fillMaxWidth().clickable { requestBle { vm.board.connect(f.address) } }.padding(vertical = 10.dp),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text(f.name, color = Pal.text, fontFamily = Mono, modifier = Modifier.weight(1f))
                Text("${f.rssi} dBm", color = Pal.dim, fontSize = 12.sp)
            }
        }
    }
}

/** A creature sprite, scaled up with crisp pixels; idles between its two frames. */
@Composable
fun SpriteView(sheet: String, sizeDp: Int, frameOverride: Int? = null) {
    val frame = remember { mutableIntStateOf(0) }
    LaunchedEffect(sheet) { while (true) { delay(600); frame.intValue = frame.intValue xor 1 } }
    val bmp = remember(sheet, frame.intValue, frameOverride) { Core.sheetBitmap(sheet, frameOverride ?: frame.intValue)?.asImageBitmap() }
    Canvas(Modifier.size(sizeDp.dp)) {
        val b = bmp ?: return@Canvas
        val fit = minOf(size.width / b.width, size.height / b.height)
        val k = if (fit >= 1f) fit.toInt().toFloat() else fit   // whole-pixel scale, or shrink to fit (scenes)
        val w = (b.width * k).toInt()
        val h = (b.height * k).toInt()
        drawImage(b, srcOffset = IntOffset.Zero, srcSize = IntSize(b.width, b.height),
            dstOffset = IntOffset(((size.width - w) / 2).toInt(), ((size.height - h) / 2).toInt()),
            dstSize = IntSize(w, h), filterQuality = FilterQuality.None)
    }
}

@Composable
private fun Hearts(n: Int) = Text("♥".repeat(n.coerceIn(0, 4)) + "♡".repeat(4 - n.coerceIn(0, 4)), color = Pal.warn, fontSize = 16.sp)

@Composable
private fun Stat(label: String, value: @Composable () -> Unit) {
    Row(Modifier.fillMaxWidth().padding(vertical = 2.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(label, color = Pal.dim, fontSize = 13.sp, modifier = Modifier.weight(1f))
        value()
    }
}

@Composable
private fun StatText(label: String, v: String) = Stat(label) { Text(v, color = Pal.text, fontFamily = Mono, fontSize = 13.sp) }

@Composable
fun BoardPetCard(s: JSONObject) {
    Card(s.optString("name") + if (s.optString("name") != s.optString("speciesName")) "  (${s.optString("speciesName")})" else "") {
        Row(verticalAlignment = Alignment.Top) {
            val alive = s.optInt("alive") != 0
            SpriteView(s.optString("species", "egg"), 96, if (!alive) 3 else if (s.optInt("asleep") != 0) 6 else null)
            Spacer(Modifier.width(12.dp))
            Column(Modifier.weight(1f)) {
                val tags = buildList {
                    add(s.optString("stage"))
                    if (!alive) add("gone")
                    if (s.optInt("asleep") != 0) add("asleep")
                    if (s.optInt("sick") != 0) add("sick")
                    if (s.optInt("injured") != 0) add("hurt")
                    if (s.optInt("poop") > 0) add("${s.optInt("poop")} mess")
                    if (s.optInt("calling") != 0) add("CALLING")
                    if (s.optInt("lights") == 0) add("lights off")
                }
                Text(tags.joinToString(" · "), color = if (s.optInt("calling") != 0) Pal.warn else Pal.acc, fontSize = 12.sp, fontFamily = Mono)
                Stat("Hunger") { Hearts(s.optInt("hunger")) }
                Stat("Strength") { Hearts(s.optInt("strength")) }
                Stat("Effort") { Hearts(s.optInt("effort")) }
            }
        }
        StatText("Energy", s.optInt("energy").toString())
        s.optJSONObject("steps")?.takeIf { it.optInt("on") != 0 && it.optInt("cap") > 0 }?.let { w ->
            StatText("Walked today", "${w.optInt("earned")}/${w.optInt("cap")} energy · ${w.optInt("count")}/${w.optInt("per")} steps")
        }
        StatText("Age · weight · gen", "${s.optLong("ageMin") / 1440}d · ${s.optInt("weight")}g · ${s.optInt("generation")}")
        StatText("Battles (this form)", "${s.optInt("wins")}/${s.optInt("battles")} won")
        StatText("Lifetime", "${s.optInt("totalWins")}/${s.optInt("totalBattles")} won")
        StatText("Care mistakes", s.optInt("mistakes").toString())
        val ev = s.optLong("evolveInMin", -1)
        StatText("Next form", when { ev < 0 -> "final form"; ev == 0L -> "when it's ready"; ev >= 1440 -> "${ev / 1440}d ${ev % 1440 / 60}h"; ev >= 60 -> "${ev / 60}h ${ev % 60}m"; else -> "$ev min" })
        StatText("Treats · pills · energy", "${s.optInt("treats")} · ${s.optInt("pills")} · ${s.optInt("energyTreats")}")
        val w = s.optJSONObject("weather")
        if (w != null && w.optInt("code", -1) >= 0) StatText("Weather", tempText(w.optDouble("temp"), w.optInt("tempf") != 0) + (w.optString("place").takeIf { it.isNotEmpty() }?.let { " in $it" } ?: ""))
        val batt = s.optInt("batt", -1)
        StatText("Board", "fw ${s.optString("fw")}" + (if (batt >= 0) " · battery $batt%" else "") +
            " · " + wifiText(s))
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun CareCard(vm: AppViewModel?, s: JSONObject) {
    Card("Care for it") {
        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            FilledTonalButton(onClick = { vm?.boardAct("meat") }) { Text("Meat") }
            FilledTonalButton(onClick = { vm?.boardAct("protein") }) { Text("Protein") }
            FilledTonalButton(onClick = { vm?.boardAct("treat") }) { Text("Treat") }
            FilledTonalButton(onClick = { vm?.boardAct("pill") }) { Text("Pill") }
            FilledTonalButton(onClick = { vm?.boardAct("energy") }) { Text("Energy treat") }
            FilledTonalButton(onClick = { vm?.boardAct("clean") }) { Text("Clean") }
            FilledTonalButton(onClick = { vm?.boardAct("medic") }) { Text("Medicine") }
            FilledTonalButton(onClick = { vm?.boardAct(if (s.optInt("lights") != 0) "lights_off" else "lights_on") }) {
                Text(if (s.optInt("lights") != 0) "Lights off" else "Lights on")
            }
        }
    }
}

@Composable
private fun SyncCard(vm: AppViewModel, busy: String?) {
    var confirm by remember { mutableStateOf<String?>(null) }
    Card("Phone ⇄ board") {
        Row(verticalAlignment = Alignment.CenterVertically) {
            SpriteView(Core.speciesSheet(runCatching { JSONObject(Core.command("state")).optInt("speciesId") }.getOrDefault(0)), 56)
            Spacer(Modifier.width(8.dp))
            Text("Your phone's pet: ${Core.petName()}", color = Pal.text, fontFamily = Mono, fontSize = 13.sp)
        }
        Spacer(Modifier.height(8.dp))
        if (busy != null) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                CircularProgressIndicator(Modifier.size(18.dp), strokeWidth = 2.dp)
                Spacer(Modifier.width(10.dp)); Text(busy, color = Pal.text, fontSize = 13.sp)
            }
        } else {
            Button(onClick = { vm.duelFromHub() }, modifier = Modifier.fillMaxWidth()) { Text("Battle the board") }
            Row {
                FilledTonalButton(onClick = { vm.giftToBoard("treat") }, modifier = Modifier.weight(1f)) { Text("Gift a treat") }
                Spacer(Modifier.width(8.dp))
                FilledTonalButton(onClick = { vm.giftToBoard("pill") }, modifier = Modifier.weight(1f)) { Text("Gift a pill") }
            }
            FilledTonalButton(onClick = { vm.giftEnergyToBoard() }, modifier = Modifier.fillMaxWidth()) { Text("Gift an energy treat") }
            OutlinedButton(onClick = { confirm = "toBoard" }, modifier = Modifier.fillMaxWidth()) { Text("Copy my phone's pet to the board") }
            OutlinedButton(onClick = { confirm = "toPhone" }, modifier = Modifier.fillMaxWidth()) { Text("Copy the board's pet to my phone") }
        }
        Text("Copying replaces the pet on the other side. Battles play on the Pet tab and count on both sides.",
            color = Pal.dim, fontSize = 12.sp)
    }
    if (confirm != null) {
        val toBoard = confirm == "toBoard"
        AlertDialog(
            onDismissRequest = { confirm = null },
            title = { Text(if (toBoard) "Replace the board's pet?" else "Replace your phone's pet?") },
            text = { Text(if (toBoard) "The board's current Byteling is replaced by a copy of your phone's." else "Your phone's current Byteling is replaced by a copy of the board's.") },
            confirmButton = { TextButton(onClick = { confirm = null; if (toBoard) vm.copyPhoneToBoard() else vm.copyBoardToPhone() }) { Text("Replace") } },
            dismissButton = { TextButton(onClick = { confirm = null }) { Text("Cancel") } },
        )
    }
}

/** The board's WiFi state in a few words (net.h: 0 off, 1 joining, 2 online, 3 setup hotspot, 4 failed). */
private fun wifiText(s: JSONObject): String = when (s.optInt("wifi")) {
    1 -> "WiFi joining…"
    2 -> s.optString("ip")
    3 -> "WiFi setup hotspot on"
    4 -> "WiFi couldn't join"
    else -> "WiFi not set up"
}

@Composable
private fun BoardWifiCard(vm: AppViewModel, s: JSONObject) {
    var ssid by rememberSaveable { mutableStateOf("") }
    var pass by rememberSaveable { mutableStateOf("") }
    var showPass by rememberSaveable { mutableStateOf(false) }
    Card("Board WiFi") {
        val state = s.optInt("wifi")
        Text(when (state) {
            2 -> "Online at ${s.optString("ip")} · web page at byteling.local"
            1 -> "Joining the network…"
            4 -> "Couldn't join the network."
            3 -> "Its setup hotspot is on."
            else -> "Not online. Enter your network and the board joins it."
        }, color = Pal.dim, fontSize = 13.sp)
        val err = s.optString("wifiErr")
        if (state != 2 && err.isNotEmpty()) Text("Board says: $err", color = Pal.warn, fontSize = 13.sp, fontFamily = Mono)
        OutlinedTextField(ssid, { ssid = it }, label = { Text("Network") }, singleLine = true, modifier = Modifier.fillMaxWidth())
        OutlinedTextField(pass, { pass = it }, label = { Text("Password") }, singleLine = true,
            visualTransformation = if (showPass) VisualTransformation.None else PasswordVisualTransformation(),
            trailingIcon = { TextButton(onClick = { showPass = !showPass }) { Text(if (showPass) "Hide" else "Show") } },
            modifier = Modifier.fillMaxWidth())
        if (pass.isNotEmpty() && pass != pass.trim())
            Text("The password starts or ends with a space.", color = Pal.warn, fontSize = 12.sp)
        Text("The board only sees 2.4 GHz networks.", color = Pal.dim, fontSize = 12.sp)
        Spacer(Modifier.height(6.dp))
        Row {
            Button(onClick = { vm.boardWifi(ssid.trim(), pass) }) { Text("Send to board") }
            Spacer(Modifier.width(8.dp))
            OutlinedButton(onClick = { vm.boardSync() }) { Text("Sync clock & weather") }
        }
    }
}

@Composable
private fun BoardSpritesCard(vm: AppViewModel) {
    var target by remember { mutableStateOf<String?>(null) }
    val pick = androidx.activity.compose.rememberLauncherForActivityResult(
        androidx.activity.result.contract.ActivityResultContracts.GetContent()
    ) { uri: android.net.Uri? ->
        val name = target ?: return@rememberLauncherForActivityResult
        if (uri != null) vm.uploadBoardSprite(name, uri)
    }
    Card("Board art (e-ink)") {
        Text("Pick a PNG for any sheet. It's turned into the board's four greys here and sent over Bluetooth. " +
            "Creatures: up to 8 square frames of at most 64 px (64 is best). Icons 16 px, items 24 px, " +
            "scenes one 250x90 picture. The board has room for about two custom sheets.",
            color = Pal.dim, fontSize = 12.sp)
        val spoil = rememberSpoilers()
        SpoilerToggle(spoil)
        for (sh in dev.byteling.app.Sprites.SHEETS) {
            Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.fillMaxWidth()) {
                Column(Modifier.weight(1f)) {
                    Text(sh.label, color = Pal.text, fontSize = 14.sp)
                    FormText(sh.name, spoil.value)
                }
                TextButton(onClick = { target = sh.name; pick.launch("image/png") }) { Text("Upload") }
                TextButton(onClick = { vm.revertBoardSprite(sh.name) }) { Text("Revert") }
            }
        }
    }
}

@Composable
private fun BoardSettingsCard(vm: AppViewModel, eink: Boolean) {
    val set by vm.boardSettings.collectAsState()
    LaunchedEffect(Unit) { vm.loadBoardSettings() }
    var newEgg by remember { mutableStateOf(false) }
    Card("Board settings") {
        val s = set ?: run { Text("Loading…", color = Pal.dim); return@Card }
        SettingsEditor(s, onSet = { k, v -> vm.boardSet(k, v) }, boardOnly = true, eink = eink)
        Spacer(Modifier.height(8.dp))
        OutlinedButton(onClick = { newEgg = true }) { Text("New egg on the board", color = Pal.warn) }
    }
    if (newEgg) AlertDialog(
        onDismissRequest = { newEgg = false },
        title = { Text("Start over on the board?") },
        text = { Text("The board's current Byteling is gone for good.") },
        confirmButton = { TextButton(onClick = { newEgg = false; vm.boardNewEgg() }) { Text("New egg") } },
        dismissButton = { TextButton(onClick = { newEgg = false }) { Text("Cancel") } },
    )
}

/** A temperature in the unit the pet's settings ask for (the firmware always reports Celsius). */
fun tempText(c: Double, f: Boolean): String =
    if (f) "${Math.round(c * 1.8 + 32)}°F" else "${Math.round(c * 10) / 10.0}°C"

/** Shared by the board and phone settings: the keys the firmware's `set` command takes. */
@Composable
fun SettingsEditor(s: JSONObject, onSet: (String, String) -> Unit, boardOnly: Boolean, eink: Boolean = false) {
    var nick by remember(s) { mutableStateOf(s.optString("nick")) }
    Row(verticalAlignment = Alignment.CenterVertically) {
        OutlinedTextField(nick, { nick = it.take(11) }, label = { Text("Nickname (blank = species)") }, singleLine = true,
            modifier = Modifier.weight(1f))
        Spacer(Modifier.width(8.dp))
        TextButton(onClick = { onSet("nick", nick) }) { Text("Set") }
    }
    Text("Game speed", color = Pal.dim, fontSize = 13.sp)
    Row {
        for (sp in listOf(1, 10, 60)) {
            val on = s.optInt("speed") == sp
            if (on) Button(onClick = {}) { Text("x$sp") } else OutlinedButton(onClick = { onSet("speed", "$sp") }) { Text("x$sp") }
            Spacer(Modifier.width(6.dp))
        }
    }
    Text("Difficulty", color = Pal.dim, fontSize = 13.sp)
    Row {
        val cur = s.optString("difficulty", "NORMAL").lowercase()
        for ((v, label) in listOf("easy" to "Easy", "normal" to "Normal", "hard" to "Hard")) {
            if (cur == v) Button(onClick = {}) { Text(label) } else OutlinedButton(onClick = { onSet("difficulty", v) }) { Text(label) }
            Spacer(Modifier.width(6.dp))
        }
    }
    Text(
        when (s.optString("difficulty", "NORMAL").lowercase()) {
            "easy" -> "Hearts drain slower, a call waits 45 minutes before it's a care mistake, and it takes days of neglect to die."
            "hard" -> "Hungrier, 10-minute calls, sicker more often and quicker to die."
            else -> "The classic rules: 15-minute calls, 12 hours of neglect is fatal."
        } + " Evolution rules are the same on every level.",
        color = Pal.dim, fontSize = 12.sp,
    )
    ToggleRow("Pets can die (neglect, illness, old age)", s.optInt("mortal") != 0) { onSet("mortal", if (it) "1" else "0") }
    ToggleRow("Real weather affects care", s.optInt("weatherfx") != 0) { onSet("weatherfx", if (it) "1" else "0") }
    ToggleRow("Temperatures in Fahrenheit", s.optInt("tempf") != 0) { onSet("tempf", if (it) "1" else "0") }
    if (boardOnly && eink) {
        ToggleRow("Screen upside down", s.optInt("flip") != 0) { onSet("flip", if (it) "1" else "0") }
        ToggleRow("Buzzer when it calls", s.optInt("sound") != 0) { onSet("sound", if (it) "1" else "0") }
        Text("LoRa band (both Bytelings must match)", color = Pal.dim, fontSize = 13.sp)
        Row {
            for ((v, label) in listOf(0 to "US 915 MHz", 1 to "EU 869 MHz")) {
                val on = s.optInt("lora") == v
                if (on) Button(onClick = {}) { Text(label) } else OutlinedButton(onClick = { onSet("lora", "$v") }) { Text(label) }
                Spacer(Modifier.width(6.dp))
            }
        }
    } else if (boardOnly) {
        ToggleRow("Screen upside down", s.optInt("flip") != 0) { onSet("flip", if (it) "1" else "0") }
        if (s.optBoolean("speaker")) {
            Text("Sound", color = Pal.dim, fontSize = 13.sp)
            Row {
                for ((v, label) in listOf(0 to "Off", 1 to "Quiet", 2 to "Medium", 3 to "Loud")) {
                    val on = s.optInt("sound") == v
                    if (on) Button(onClick = {}) { Text(label) } else OutlinedButton(onClick = { onSet("sound", "$v") }) { Text(label) }
                    Spacer(Modifier.width(6.dp))
                }
            }
            Text("Music", color = Pal.dim, fontSize = 13.sp)
            Row {
                for ((v, label) in listOf(0 to "Off", 2 to "Battles", 1 to "On")) {
                    val on = s.optInt("music") == v
                    if (on) Button(onClick = {}) { Text(label) } else OutlinedButton(onClick = { onSet("music", "$v") }) { Text(label) }
                    Spacer(Modifier.width(6.dp))
                }
            }
        }
        var sleep by remember(s) { mutableStateOf(s.optInt("sleep").toString()) }
        var bright by remember(s) { mutableStateOf(s.optInt("bright").toString()) }
        var hook by remember(s) { mutableStateOf(s.optString("webhook")) }
        NumRow("Deep sleep after idle (min, 0 = never)", sleep, { sleep = it }) { onSet("sleep", sleep) }
        NumRow("Brightness (20-255)", bright, { bright = it }) { onSet("bright", bright) }
        Row(verticalAlignment = Alignment.CenterVertically) {
            OutlinedTextField(hook, { hook = it }, label = { Text("Webhook URL") }, singleLine = true, modifier = Modifier.weight(1f))
            TextButton(onClick = { onSet("webhook", hook.trim()) }) { Text("Set") }
        }
    }
}

/** The "show evolution requirements" switch, shared by the phone's and the board's sprite lists. */
@Composable
fun rememberSpoilers(): androidx.compose.runtime.MutableState<Boolean> {
    val ctx = androidx.compose.ui.platform.LocalContext.current
    val prefs = remember { ctx.getSharedPreferences("app", android.content.Context.MODE_PRIVATE) }
    val state = remember { mutableStateOf(prefs.getBoolean("spoilers", false)) }
    LaunchedEffect(state.value) { prefs.edit().putBoolean("spoilers", state.value).apply() }
    return state
}

@Composable
fun SpoilerToggle(spoil: androidx.compose.runtime.MutableState<Boolean>) =
    ToggleRow("Show how to evolve into each form (spoilers)", spoil.value) { spoil.value = it }

/** Stage and, with spoilers on, the way to reach a creature. Nothing for non-creature sheets. */
@Composable
fun FormText(sheet: String, spoil: Boolean) {
    val f = dev.byteling.app.Sprites.FORMS[sheet] ?: return
    Text(f.stage, color = Pal.dim, fontSize = 11.sp)
    if (spoil) Text(f.how, color = Pal.dim, fontSize = 11.sp, lineHeight = 14.sp)
}

@Composable
fun ToggleRow(label: String, on: Boolean, onChange: (Boolean) -> Unit) {
    Row(Modifier.fillMaxWidth().padding(vertical = 2.dp), verticalAlignment = Alignment.CenterVertically) {
        Text(label, color = Pal.text, fontSize = 14.sp, modifier = Modifier.weight(1f))
        Switch(on, onChange)
    }
}

@Composable
private fun NumRow(label: String, v: String, onV: (String) -> Unit, onSet: () -> Unit) {
    Row(verticalAlignment = Alignment.CenterVertically) {
        OutlinedTextField(v, { onV(it.filter(Char::isDigit).take(3)) }, label = { Text(label) }, singleLine = true,
            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number), modifier = Modifier.weight(1f))
        TextButton(onClick = onSet) { Text("Set") }
    }
}

private val EV = mapOf(
    "new_egg" to "A new egg appeared", "hatch" to "Hatched", "evolve" to "Evolved", "win" to "Won a battle",
    "loss" to "Lost a battle", "mistake" to "Care mistake", "sick" to "Got sick", "injured" to "Got hurt",
    "healed" to "Healed", "death" to "Returned to the stars", "gift_in" to "Received a gift", "gift_out" to "Sent a gift",
    "train_ok" to "Training went well", "train_fail" to "Training failed",
)

@Composable
private fun BoardLogCard(vm: AppViewModel) {
    val log by vm.boardLog.collectAsState()
    Card("Board history") {
        TextButton(onClick = { vm.loadBoardLog() }) { Text(if (log == null) "Load" else "Refresh") }
        val l = log ?: return@Card
        if (l.length() == 0) Text("Nothing yet.", color = Pal.dim)
        val fmt = SimpleDateFormat("MMM d HH:mm", Locale.getDefault())
        for (i in 0 until l.length()) {
            val e = l.optJSONObject(i) ?: continue
            Row(Modifier.padding(vertical = 2.dp)) {
                Text(fmt.format(Date(e.optLong("t") * 1000)), color = Pal.dim, fontSize = 12.sp, fontFamily = Mono,
                    modifier = Modifier.width(110.dp))
                Text(EV[e.optString("type")] ?: e.optString("type"), color = Pal.text, fontSize = 13.sp)
            }
        }
    }
}
