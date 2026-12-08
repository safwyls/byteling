package dev.byteling.app

import android.app.Application
import android.content.Context
import android.util.Base64
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import dev.byteling.app.ble.BoardLink
import dev.byteling.app.nativecore.Core
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject

private const val ITEM_TREAT = 0
private const val ITEM_PILL = 1
private const val ITEM_ENERGY = 2

class AppViewModel(app: Application) : AndroidViewModel(app) {
    private val ctx: Context get() = getApplication()
    private val prefs = app.getSharedPreferences("app", Context.MODE_PRIVATE)

    val board = BoardLink(app, viewModelScope)
    val nearby = dev.byteling.app.ble.NearbyLink(app, viewModelScope)
    val card = dev.byteling.app.ble.BoardCard(board)

    /** Bumped when LINK needs Bluetooth permissions the app doesn't have yet; the activity asks. */
    private val _permRequest = MutableStateFlow(0)
    val permRequest: StateFlow<Int> = _permRequest.asStateFlow()
    private var linkOpen = false
    private var outChallenge: Pair<Long, Long>? = null   // a phone we challenged: uid, seed

    private val _toast = MutableStateFlow<String?>(null)
    val toast: StateFlow<String?> = _toast.asStateFlow()
    fun toastShown() { _toast.value = null }
    fun say(s: String) { _toast.value = s }

    /** Switch to the Pet tab (a duel started, etc.). */
    private val _showPet = MutableStateFlow(0)
    val showPet: StateFlow<Int> = _showPet.asStateFlow()

    private val _busy = MutableStateFlow<String?>(null)   // a long board operation is running
    val busy: StateFlow<String?> = _busy.asStateFlow()

    // ---- app preferences ----
    val tilt = MutableStateFlow(prefs.getBoolean("tilt", false))
    val shake = MutableStateFlow(prefs.getBoolean("shake", true))
    val haptics = MutableStateFlow(prefs.getBoolean("haptics", true))
    val notify = MutableStateFlow(prefs.getBoolean("notify", true))
    fun setPref(key: String, v: Boolean) {
        prefs.edit().putBoolean(key, v).apply()
        when (key) {
            "tilt" -> tilt.value = v
            "shake" -> shake.value = v
            "haptics" -> haptics.value = v
            "notify" -> { notify.value = v; dev.byteling.app.work.PetWorker.schedule(ctx, v) }
        }
    }

    init {
        Core.init(app.filesDir.absolutePath, Core.nowSec(), Core.tzOffset())
        dev.byteling.app.work.PetWorker.schedule(app, notify.value)
        // Weather for the sky, every 30 minutes while the app runs.
        viewModelScope.launch {
            while (true) {
                val ok = Weather.refresh()
                delay(if (ok) 30 * 60_000L else 5 * 60_000L)
            }
        }
        // The board gets the phone's clock and weather when it connects, and every 30 minutes after:
        // a board that hasn't been given WiFi can use them; one with its own internet ignores them.
        viewModelScope.launch {
            board.status.collect { st ->
                if (st == BoardLink.Status.CONNECTED) pushClockAndWeather()
            }
        }
        viewModelScope.launch {
            while (true) {
                delay(30 * 60_000L)
                if (board.status.value == BoardLink.Status.CONNECTED) pushClockAndWeather()
            }
        }
        // LINK: the connected board (uid 1) and phones nearby show up on the game's LINK screen.
        viewModelScope.launch { board.state.collect { pushPeers() } }
        viewModelScope.launch { nearby.peers.collect { pushPeers() } }
        viewModelScope.launch {
            while (true) {
                delay(2000)
                if (!linkOpen) continue
                val card = Core.linkCard()
                nearby.setLinkOpen(true, card)
                // The board lists us too while its LINK screen is open ("peer" refreshes it).
                if (card.isNotEmpty() && board.status.value == BoardLink.Status.CONNECTED)
                    board.send("peer ${nearby.uid} $card")
            }
        }
        viewModelScope.launch { nearby.events.collect { onNearby(it) } }
        viewModelScope.launch { board.linkEvents.collect { onBoardLink(it) } }
    }

    // ---- requests from the game (polled every frame) ----
    fun handleEvents(text: String) {
        for (line in text.lines()) {
            val cmd = line.substringBefore(' ')
            when (cmd) {
                "scan" -> setLinkOpen(line.endsWith("1"))
                "challenge" -> {
                    val f = line.split(' ')
                    val uid = f.getOrNull(1)?.toLongOrNull() ?: continue
                    val seed = f.getOrNull(2)?.toLongOrNull() ?: Core.duelSeed()
                    if (uid == 1L) viewModelScope.launch { duel(seed) }
                    else {
                        outChallenge = uid to seed
                        if (!nearby.challenge(uid, seed, Core.linkCard())) Core.linkDeclined()
                    }
                }
                "answer" -> {
                    val f = line.split(' ')
                    val accept = f.getOrNull(1) == "1"
                    val uid = f.getOrNull(2)?.toLongOrNull() ?: continue
                    val seed = f.getOrNull(3)?.toLongOrNull() ?: continue
                    val card = Core.linkCard()
                    if (uid == 1L) {
                        // "linkanswer <0|1> <seed> species strength effort power name" (no stage)
                        val c = card.split(' ', limit = 6)
                        if (c.size >= 5) board.send("linkanswer ${if (accept) 1 else 0} $seed ${c[0]} ${c[1]} ${c[2]} ${c[3]} ${c.getOrElse(5) { "" }}")
                        else board.send("linkanswer 0 $seed 0 0 0 0")
                    } else nearby.answer(uid, accept, seed, card)
                }
                "gift" -> {
                    // gift <uid> treat|pill|energy NAME
                    val f = line.split(' ', limit = 4)
                    val uid = f.getOrNull(1)?.toLongOrNull() ?: continue
                    val what = f.getOrNull(2) ?: continue
                    if (uid == 1L) {
                        if (board.status.value == BoardLink.Status.CONNECTED) board.send("gift $what ${f.getOrElse(3) { "" }}")
                        else say("No board connected")
                    } else nearby.gift(uid, when (what) { "pill" -> ITEM_PILL; "energy" -> ITEM_ENERGY; else -> ITEM_TREAT }, Core.linkCard())
                }
                "sync" -> viewModelScope.launch { say(if (Weather.refresh()) "Weather updated" else "Couldn't get the weather") }
            }
        }
    }

    // ---- LINK ----
    private fun setLinkOpen(on: Boolean) {
        linkOpen = on
        if (on && !nearby.hasPermissions()) _permRequest.value++
        else if (on && !nearby.canAdvertise && board.status.value != BoardLink.Status.CONNECTED)
            say("This phone can't broadcast over Bluetooth: others won't see it, but it can still find them")
        nearby.setLinkOpen(on, if (on) Core.linkCard() else "")
        if (!on) outChallenge = null
        pushPeers()
    }

    /** After the activity got the permissions. */
    fun nearbyReady() = nearby.retry()

    private fun pushPeers() {
        val lines = mutableListOf<String>()
        val connected = board.status.value == BoardLink.Status.CONNECTED
        val s = board.state.value
        if (connected && s != null && s.optInt("speciesId", -1) >= 0)
            lines += "1 ${s.optInt("speciesId")} ${s.optInt("strength")} ${s.optInt("effort")} ${s.optInt("power")} -1 ${s.optString("name")}"
        for (p in nearby.peers.value)
            lines += "${p.uid} ${p.species} ${p.strength} ${p.effort} ${p.power} ${p.stage} ${p.name}"
        Core.setPeers(lines.joinToString("\n"), s != null)
    }

    private fun onNearby(e: dev.byteling.app.ble.NearbyLink.Event) {
        when (e) {
            is dev.byteling.app.ble.NearbyLink.Event.Challenge -> {
                val p = e.from
                Core.linkChallenged(p.uid, p.species, p.strength, p.effort, p.power, p.stage, p.name, e.seed)
                _showPet.value++
            }
            is dev.byteling.app.ble.NearbyLink.Event.Answer -> {
                val oc = outChallenge
                if (oc == null || oc.first != e.from.uid || oc.second != e.seed) return
                outChallenge = null
                val p = e.from
                if (e.accept) {
                    Core.linkBattle(p.species, p.strength, p.effort, p.power, p.name, e.seed, true)
                    _showPet.value++
                } else Core.linkDeclined()
            }
            is dev.byteling.app.ble.NearbyLink.Event.Gift -> Core.giftReceived(e.from.name.ifEmpty { "A FRIEND" }, e.item)
        }
    }

    // The board pushes these to us once it lists us as a peer (it's on its LINK screen).
    private fun onBoardLink(j: JSONObject) {
        when (j.optString("type")) {
            "challenge" -> {
                Core.linkChallenged(1, j.optInt("species", -1), j.optInt("strength"), j.optInt("effort"), j.optInt("power"),
                    j.optInt("stage", -1), j.optString("name"), j.optLong("seed"))
                _showPet.value++
            }
            "gift" -> Core.giftReceived(j.optString("name").ifEmpty { "THE BOARD" }, j.optInt("item"))
        }
    }

    // ---- battle: the phone's pet against the board's (the phone is fighter A on both) ----
    suspend fun duel(seed: Long = (Math.random() * 4e9).toLong()) {
        val f = Core.fighter()
        if (f.isEmpty()) { Core.linkDeclined(); say("Your Byteling can't battle: ${Core.cantBattleReason()}"); return }
        val parts = f.split(' ', limit = 5)
        val line = "duel ${parts[0]} ${parts[1]} ${parts[2]} ${parts[3]} $seed ${parts.getOrElse(4) { "" }}"
        val r = board.requestObj(line)
        if (r == null || !r.optBoolean("ok")) {
            Core.linkDeclined()
            val why = when (r?.optString("err")) {
                null -> "the board didn't answer"
                "busy" -> "the board is busy (in a menu or game)"
                "asleep" -> "the board's pet is asleep"
                "sick" -> "the board's pet needs medicine"
                "too_young" -> "the board's pet is too young"
                "no_energy" -> "the board's pet has no energy"
                "dead" -> "the board's pet is gone"
                else -> r.optString("err")
            }
            say("No battle: $why")
            return
        }
        Core.linkBattle(r.optInt("species"), r.optInt("strength"), r.optInt("effort"), r.optInt("power"),
            r.optString("name"), seed, true)
        _showPet.value++
    }

    fun duelFromHub() = viewModelScope.launch { duel() }

    private fun pushClockAndWeather() {
        board.send("time ${System.currentTimeMillis() / 1000} ${java.util.TimeZone.getDefault().getOffset(System.currentTimeMillis()) / 1000}")
        if (Weather.lastCode >= 0)
            board.send("weather ${Weather.lastCode} ${"%.1f".format(java.util.Locale.US, Weather.lastTemp)} ${if (Weather.lastDay) 1 else 0} ${Weather.lastPlace}")
    }

    fun giftToBoard(item: String) {
        board.send("gift $item ${Core.petName()}")
        say("Sent a $item to the board")
    }

    /** Energy is what battles cost, so this one goes through the pet's LINK gift limit (one gift
     *  every 20 minutes); the gift reaches the board as a "gift 1 energy" event. */
    fun giftEnergyToBoard() {
        if (board.status.value != BoardLink.Status.CONNECTED) { say("No board connected"); return }
        if (Core.giftOut(1, ITEM_ENERGY)) say("Sent an energy treat to the board")
        else say("One gift every 20 minutes")
    }

    // ---- pet transfer (copies the whole pet record; the receiving side's pet is replaced) ----
    private fun b64(bytes: ByteArray) = Base64.encodeToString(bytes, Base64.NO_WRAP)

    fun copyPhoneToBoard() = viewModelScope.launch {
        _busy.value = "Sending your Byteling to the board…"
        try {
            val j = JSONObject(Core.command("petget"))
            val raw = Base64.decode(j.getString("b64"), Base64.DEFAULT)
            for (off in raw.indices step 90) {
                val chunk = raw.copyOfRange(off, minOf(raw.size, off + 90))
                val r = board.requestObj("petput $off ${b64(chunk)}")
                if (r?.optBoolean("ok") != true) { say("Transfer failed: ${r?.optString("err") ?: "no answer"}"); return@launch }
            }
            val r = board.requestObj("petcommit ${j.getLong("crc")}")
            if (r?.optBoolean("ok") != true) { say("Transfer failed: ${r?.optString("err") ?: "no answer"}"); return@launch }
            // the nickname lives in settings, not in the pet record
            val nick = JSONObject(Core.command("settings")).optString("nick")
            board.send("set nick $nick")
            say("The board now has your Byteling")
            board.send("state")
        } catch (e: Exception) {
            say("Transfer failed: ${e.message}")
        } finally {
            _busy.value = null
        }
    }

    // ---- backup files: the same .bkp format boards keep on their SD card ----
    fun backupFileName(): String {
        val name = Core.petName().lowercase().replace(Regex("[^a-z0-9]+"), "-").trim('-').ifEmpty { "pet" }
        val day = java.text.SimpleDateFormat("yyyy-MM-dd", java.util.Locale.US).format(java.util.Date())
        return "byteling-$name-$day.bkp"
    }

    fun backupTo(uri: android.net.Uri) = viewModelScope.launch {
        val ok = withContext(Dispatchers.IO) {
            runCatching {
                val data = Core.backup() ?: return@runCatching false
                ctx.contentResolver.openOutputStream(uri, "wt")?.use { it.write(data) } != null
            }.getOrDefault(false)
        }
        say(if (ok) "Backed up ${Core.petName()}" else "Couldn't write the backup")
    }

    fun restoreFrom(uri: android.net.Uri) = viewModelScope.launch {
        val data = withContext(Dispatchers.IO) {
            runCatching {
                ctx.contentResolver.openInputStream(uri)?.use { input ->   // a backup is a few KB; stop at 256 KB
                    val out = java.io.ByteArrayOutputStream()
                    val buf = ByteArray(8192)
                    while (true) {
                        val r = input.read(buf)
                        if (r < 0) break
                        out.write(buf, 0, r)
                        if (out.size() > 256 * 1024) return@use null
                    }
                    out.toByteArray()
                }
            }.getOrNull()
        }
        if (data == null) { say("Couldn't read that file"); return@launch }
        val err = withContext(Dispatchers.Default) { Core.restore(data) }
        say(if (err.isEmpty()) "Restored ${Core.petName()}" else "Couldn't restore: $err")
        if (err.isEmpty()) loadPetSettings()
    }

    fun copyBoardToPhone() = viewModelScope.launch {
        _busy.value = "Bringing the board's Byteling over…"
        try {
            val j = board.requestObj("petget") ?: run { say("The board didn't answer"); return@launch }
            val raw = Base64.decode(j.getString("b64"), Base64.DEFAULT)
            withContext(Dispatchers.Default) {
                for (off in raw.indices step 90) {
                    val chunk = raw.copyOfRange(off, minOf(raw.size, off + 90))
                    val r = JSONObject(Core.command("petput $off ${b64(chunk)}"))
                    if (!r.optBoolean("ok")) throw IllegalStateException(r.optString("err"))
                }
                val r = JSONObject(Core.command("petcommit ${j.getLong("crc")}"))
                if (!r.optBoolean("ok")) throw IllegalStateException(r.optString("err"))
            }
            board.requestObj("settings")?.optString("nick")?.let { Core.command("set nick $it") }
            say("Your phone now has the board's Byteling")
            _showPet.value++
        } catch (e: Exception) {
            say("Transfer failed: ${e.message}")
        } finally {
            _busy.value = null
        }
    }

    // ---- board hub ----
    val boardSettings = MutableStateFlow<JSONObject?>(null)
    val boardLog = MutableStateFlow<JSONArray?>(null)

    fun loadBoardSettings() = viewModelScope.launch { boardSettings.value = board.requestObj("settings") }
    fun loadBoardLog() = viewModelScope.launch { boardLog.value = board.request("log") as? JSONArray }

    fun boardAct(a: String) = viewModelScope.launch {
        val r = board.requestObj("act $a")
        if (r != null && !r.optBoolean("ok")) say("Not now: ${r.optString("err").replace('_', ' ')}")
    }

    fun boardSet(key: String, value: String) = viewModelScope.launch {
        val r = board.requestObj("set $key $value")
        if (r?.optBoolean("ok") != true) say("The board refused $key")
        loadBoardSettings()
    }

    fun boardWifi(ssid: String, pass: String) = viewModelScope.launch {
        if (ssid.isBlank()) { say("Enter the network name"); return@launch }
        val a = board.requestObj("set ssid $ssid")
        val b = board.requestObj("set pass $pass")
        say(if (a?.optBoolean("ok") == true && b?.optBoolean("ok") == true) "Sent. The board is joining $ssid" else "The board didn't take it")
    }

    fun boardSync() { board.send("sync"); say("The board is syncing its clock and weather") }
    fun boardLed() = viewModelScope.launch {
        val r = board.requestObj("led 3")
        if (r?.optBoolean("ok") != true) say("The board didn't flash its LED")
    }
    fun boardNewEgg() { board.send("newegg yes"); say("The board has a new egg") }

    // ---- phone pet settings (the same keys as the board) ----
    val petSettings = MutableStateFlow<JSONObject?>(null)
    fun loadPetSettings() { petSettings.value = runCatching { JSONObject(Core.command("settings")) }.getOrNull() }
    fun petSet(key: String, value: String) {
        val r = JSONObject(Core.command("set $key $value"))
        if (!r.optBoolean("ok")) say("Couldn't set $key")
        loadPetSettings()
    }
    fun petNewEgg() { Core.command("newegg yes"); say("A new egg!"); _showPet.value++ }

    override fun onCleared() {
        Core.save()
        board.disconnect()
    }
}
