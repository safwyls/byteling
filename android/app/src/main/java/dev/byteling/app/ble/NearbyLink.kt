package dev.byteling.app.ble

import android.Manifest
import android.annotation.SuppressLint
import android.bluetooth.BluetoothManager
import android.bluetooth.le.AdvertiseData
import android.bluetooth.le.AdvertisingSet
import android.bluetooth.le.AdvertisingSetCallback
import android.bluetooth.le.AdvertisingSetParameters
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import android.os.SystemClock
import androidx.core.content.ContextCompat
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch

/**
 * Phone-to-phone LINK over BLE advertisements, no pairing or connection: the same idea as the
 * boards' ESP-NOW link (firmware/byteling/link.cpp). Each phone puts a small packet in its
 * advertisement and listens for everyone else's.
 *
 * The packet is manufacturer data under 0xFFFF (the id set aside for testing), kept to 24 bytes
 * so it fits a legacy advertisement with room to spare:
 *
 *   HELLO   'B' 1 seq from[4] species strength effort power[2] stage name[<=11]
 *   others  'B' t seq from[4] to[4] seed[4] species strength effort power[2] stage item
 *           t: 2 challenge, 3 accept, 4 decline, 5 gift
 *
 * Numbers are big-endian. HELLO goes out while the LINK screen is open; a message replaces it for
 * 4 s and is heard once per (sender, seq). Listening runs whenever the app is in front, so a
 * challenge reaches a phone that isn't on its LINK screen (like a board).
 */
@SuppressLint("MissingPermission")
class NearbyLink(private val context: Context, private val scope: CoroutineScope) {

    data class Peer(val uid: Long, val species: Int, val strength: Int, val effort: Int, val power: Int,
                    val stage: Int, val name: String, val seenMs: Long)

    sealed class Event {
        data class Challenge(val from: Peer, val seed: Long) : Event()
        data class Answer(val from: Peer, val accept: Boolean, val seed: Long) : Event()
        data class Gift(val from: Peer, val item: Int) : Event()
    }

    /** Ours, kept across runs. Never 0 or 1 (1 is the connected board on the LINK screen). */
    val uid: Long = run {
        val p = context.getSharedPreferences("link", Context.MODE_PRIVATE)
        var u = p.getLong("nearbyUid", 0L)
        if (u < 2) {
            u = 2 + (Math.random() * 0x7FFFFFF0).toLong()
            p.edit().putLong("nearbyUid", u).apply()
        }
        u
    }

    private val _peers = MutableStateFlow<List<Peer>>(emptyList())
    /** Phones nearby with their LINK screen open; empty while ours is closed. */
    val peers: StateFlow<List<Peer>> = _peers.asStateFlow()
    private val _events = MutableSharedFlow<Event>(extraBufferCapacity = 16)
    val events: SharedFlow<Event> = _events

    private val manager = context.getSystemService(BluetoothManager::class.java)
    private val adapter get() = manager?.adapter

    private val heard = HashMap<Long, Peer>()        // everyone's last HELLO (names for messages too)
    private val lastSeq = HashMap<Long, Int>()       // per sender, the last message handled
    private var foreground = false
    private var linkOpen = false
    private var card = ""                            // Core.linkCard()
    private var seq = 0
    private var message: ByteArray? = null
    private var messageUntil = 0L
    private var scanMode = -1                        // -1 off, else the ScanSettings mode running
    private var helloAt = 0L

    init {
        scope.launch {
            while (true) {
                delay(1000)
                tick()
            }
        }
    }

    fun hasPermissions(): Boolean {
        val need = if (Build.VERSION.SDK_INT >= 31)
            listOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_ADVERTISE)
        else listOf(Manifest.permission.ACCESS_FINE_LOCATION)
        return need.all { ContextCompat.checkSelfPermission(context, it) == PackageManager.PERMISSION_GRANTED }
    }

    /** Can this phone advertise at all? (A few can only listen.) */
    val canAdvertise: Boolean get() = adapter?.bluetoothLeAdvertiser != null

    fun setForeground(on: Boolean) { foreground = on; refresh() }

    /** The LINK screen opened or closed; card is what we show others. */
    fun setLinkOpen(on: Boolean, card: String) {
        val changed = on != linkOpen || card != this.card
        linkOpen = on
        this.card = card
        if (!on) _peers.value = emptyList()
        if (changed) { helloAt = 0; refresh() }
    }

    fun challenge(to: Long, seed: Long, card: String) = send(T_CHALLENGE, to, seed, 0, card)
    fun answer(to: Long, accept: Boolean, seed: Long, card: String) =
        send(if (accept) T_ACCEPT else T_DECLINE, to, seed, 0, card)
    fun gift(to: Long, item: Int, card: String) = send(T_GIFT, to, 0, item, card)

    /** After permissions are granted or Bluetooth comes on. */
    fun retry() { scanMode = -1; stopScan(); refresh() }

    // ---- sending ----

    private fun send(type: Int, to: Long, seed: Long, item: Int, card: String): Boolean {
        val c = parseCard(card) ?: return false
        seq = (seq + 1) and 0xFF
        val b = ByteArray(22)
        b[0] = MAGIC; b[1] = type.toByte(); b[2] = seq.toByte()
        put32(b, 3, uid); put32(b, 7, to); put32(b, 11, seed)
        b[15] = c.species.toByte(); b[16] = c.strength.toByte(); b[17] = c.effort.toByte()
        b[18] = (c.power shr 8).toByte(); b[19] = c.power.toByte()
        b[20] = c.stage.toByte(); b[21] = item.toByte()
        message = b
        messageUntil = SystemClock.elapsedRealtime() + 4000
        refresh()
        return true
    }

    private fun hello(): ByteArray? {
        val c = parseCard(card) ?: return null
        val name = c.name.filter { it.code in 32..126 }.take(11).toByteArray(Charsets.US_ASCII)
        val b = ByteArray(13 + name.size)
        b[0] = MAGIC; b[1] = T_HELLO.toByte(); b[2] = seq.toByte()
        put32(b, 3, uid)
        b[7] = c.species.toByte(); b[8] = c.strength.toByte(); b[9] = c.effort.toByte()
        b[10] = (c.power shr 8).toByte(); b[11] = c.power.toByte(); b[12] = c.stage.toByte()
        name.copyInto(b, 13)
        return b
    }

    private fun tick() {
        val now = SystemClock.elapsedRealtime()
        heard.entries.removeAll { now - it.value.seenMs > 30_000 }
        publish(now)
        // A fresh HELLO every few seconds, in case a phone's radio drops repeats of the same packet.
        if (linkOpen && now - helloAt > 3000) { seq = (seq + 1) and 0xFF; helloAt = now; refresh(force = true) }
        else if (message != null && now >= messageUntil) refresh()
    }

    private fun publish(now: Long) {
        _peers.value = if (!linkOpen) emptyList()
        else heard.values.filter { now - it.seenMs < 8000 }.sortedBy { it.uid }
    }

    private fun ready() = foreground && adapter?.isEnabled == true && hasPermissions()

    private fun refresh(force: Boolean = false) {
        // Listen while the app is in front: hard while LINK is open, lightly otherwise.
        val want = if (!ready()) -1
            else if (linkOpen) ScanSettings.SCAN_MODE_LOW_LATENCY else ScanSettings.SCAN_MODE_BALANCED
        if (want != scanMode) {
            stopScan()
            if (want >= 0) startScan(want)
        }
        val now = SystemClock.elapsedRealtime()
        if (message != null && now >= messageUntil) message = null
        val payload = when {
            adapter?.isEnabled != true || !hasPermissions() -> null
            message != null -> message
            linkOpen && foreground -> hello()
            else -> null
        }
        advertise(payload, force)
    }

    // ---- scanning ----

    private val scanCb = object : ScanCallback() {
        override fun onScanResult(callbackType: Int, result: ScanResult) {
            result.scanRecord?.getManufacturerSpecificData(MFR)?.let { handle(it) }
        }
        override fun onBatchScanResults(results: MutableList<ScanResult>) { results.forEach { onScanResult(0, it) } }
        override fun onScanFailed(errorCode: Int) { scanMode = -1 }
    }

    private fun startScan(mode: Int) {
        val scanner = adapter?.bluetoothLeScanner ?: return
        val filter = ScanFilter.Builder().setManufacturerData(MFR, byteArrayOf(MAGIC), byteArrayOf(-1)).build()
        val settings = ScanSettings.Builder().setScanMode(mode).build()
        if (runCatching { scanner.startScan(listOf(filter), settings, scanCb) }.isSuccess) scanMode = mode
    }

    private fun stopScan() {
        if (scanMode >= 0) runCatching { adapter?.bluetoothLeScanner?.stopScan(scanCb) }
        scanMode = -1
    }

    private fun handle(d: ByteArray) {
        if (d.size < 13 || d[0] != MAGIC) return
        val type = d[1].toInt()
        val sq = u8(d, 2)
        val from = u32(d, 3)
        if (from == uid || from < 2) return
        val now = SystemClock.elapsedRealtime()
        if (type == T_HELLO) {
            val name = String(d, 13, d.size - 13, Charsets.US_ASCII).trimEnd('\u0000').filter { it.code in 32..126 }
            heard[from] = Peer(from, u8(d, 7), u8(d, 8), u8(d, 9), u16(d, 10), u8(d, 12), name, now)
            publish(now)
            return
        }
        if (d.size < 22 || u32(d, 7) != uid) return
        if (lastSeq[from] == sq) return
        lastSeq[from] = sq
        val seed = u32(d, 11)
        val known = heard[from]
        val p = Peer(from, u8(d, 15), u8(d, 16), u8(d, 17), u16(d, 18), u8(d, 20), known?.name ?: "", now)
        val e = when (type) {
            T_CHALLENGE -> Event.Challenge(p, seed)
            T_ACCEPT -> Event.Answer(p, true, seed)
            T_DECLINE -> Event.Answer(p, false, seed)
            T_GIFT -> Event.Gift(p, u8(d, 21))
            else -> return
        }
        _events.tryEmit(e)
    }

    // ---- advertising ----

    private var set: AdvertisingSet? = null
    private var starting = false
    private var onAir: ByteArray? = null

    private fun data(p: ByteArray) = AdvertiseData.Builder()
        .setIncludeDeviceName(false).setIncludeTxPowerLevel(false)
        .addManufacturerData(MFR, p).build()

    private val setCb = object : AdvertisingSetCallback() {
        override fun onAdvertisingSetStarted(s: AdvertisingSet?, txPower: Int, status: Int) {
            starting = false
            if (status != ADVERTISE_SUCCESS || s == null) { set = null; onAir = null; return }
            set = s
            val c = onAir
            if (c == null) runCatching { adapter?.bluetoothLeAdvertiser?.stopAdvertisingSet(this) }.also { set = null }
            else runCatching { s.setAdvertisingData(data(c)) }  // it may have changed while starting
        }
        override fun onAdvertisingSetStopped(s: AdvertisingSet?) { if (set === s) set = null }
    }

    private fun advertise(p: ByteArray?, force: Boolean) {
        val adv = adapter?.bluetoothLeAdvertiser ?: return
        if (!force && p.contentEquals(onAir) && (p == null || set != null || starting)) return
        onAir = p
        if (p == null) {
            if (set != null || starting) runCatching { adv.stopAdvertisingSet(setCb) }
            set = null
            starting = false
            return
        }
        set?.let { runCatching { it.setAdvertisingData(data(p)) }; return }
        if (starting) return  // onAdvertisingSetStarted puts the latest payload on air
        val params = AdvertisingSetParameters.Builder()
            .setLegacyMode(true).setConnectable(false).setScannable(false)
            .setInterval(AdvertisingSetParameters.INTERVAL_LOW)
            .setTxPowerLevel(AdvertisingSetParameters.TX_POWER_MEDIUM)
            .build()
        starting = runCatching { adv.startAdvertisingSet(params, data(p), null, null, null, setCb) }.isSuccess
    }

    // ---- bytes ----

    private data class Card(val species: Int, val strength: Int, val effort: Int, val power: Int, val stage: Int,
                            val name: String)

    private fun parseCard(s: String): Card? {
        val f = s.trim().split(' ', limit = 6)
        if (f.size < 5) return null
        val n = f.take(5).map { it.toIntOrNull() ?: return null }
        return Card(n[0], n[1], n[2], n[3].coerceIn(0, 65535), n[4], f.getOrElse(5) { "" })
    }

    private fun put32(b: ByteArray, at: Int, v: Long) {
        b[at] = (v shr 24).toByte(); b[at + 1] = (v shr 16).toByte(); b[at + 2] = (v shr 8).toByte(); b[at + 3] = v.toByte()
    }
    private fun u8(b: ByteArray, at: Int) = b[at].toInt() and 0xFF
    private fun u16(b: ByteArray, at: Int) = (u8(b, at) shl 8) or u8(b, at + 1)
    private fun u32(b: ByteArray, at: Int): Long =
        (u8(b, at).toLong() shl 24) or (u8(b, at + 1).toLong() shl 16) or (u8(b, at + 2).toLong() shl 8) or u8(b, at + 3).toLong()

    companion object {
        const val MFR = 0xFFFF
        const val MAGIC: Byte = 0x42  // 'B'
        const val T_HELLO = 1
        const val T_CHALLENGE = 2
        const val T_ACCEPT = 3
        const val T_DECLINE = 4
        const val T_GIFT = 5
    }
}
