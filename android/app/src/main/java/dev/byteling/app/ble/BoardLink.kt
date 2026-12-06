package dev.byteling.app.ble

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.os.Build
import android.os.ParcelUuid
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withTimeoutOrNull
import org.json.JSONArray
import org.json.JSONObject
import java.util.UUID

/**
 * BLE link to a Byteling board (protocol in firmware/byteling/ble.h).
 *
 * Commands go to CMD as text lines. Everything comes back on OUT as newline-terminated JSON,
 * {"re":"<command>","data":...}, split into MTU-sized notifications; the board also pushes
 * {"re":"state",...} whenever its pet changes. Android's GATT allows one operation at a time,
 * so all reads/writes go through a serial queue.
 */
@SuppressLint("MissingPermission")
class BoardLink(private val context: Context, private val scope: CoroutineScope) {

    enum class Status { IDLE, SCANNING, CONNECTING, CONNECTED, ASLEEP }
    data class Found(val address: String, val name: String, val rssi: Int)

    private val _status = MutableStateFlow(Status.IDLE)
    val status: StateFlow<Status> = _status.asStateFlow()
    private val _found = MutableStateFlow<List<Found>>(emptyList())
    val found: StateFlow<List<Found>> = _found.asStateFlow()
    private val _state = MutableStateFlow<JSONObject?>(null)
    val state: StateFlow<JSONObject?> = _state.asStateFlow()
    private val _linkEvents = kotlinx.coroutines.flow.MutableSharedFlow<JSONObject>(extraBufferCapacity = 8)
    /** LINK messages the board pushes: {"type":"challenge"|"gift",...} (see firmware ble.h). */
    val linkEvents: kotlinx.coroutines.flow.SharedFlow<JSONObject> = _linkEvents
    private val _message = MutableStateFlow<String?>(null)
    val message: StateFlow<String?> = _message.asStateFlow()

    private val manager = context.getSystemService(BluetoothManager::class.java)
    val bluetoothOn: Boolean get() = manager?.adapter?.isEnabled == true

    private var gatt: BluetoothGatt? = null
    private var cmdChar: BluetoothGattCharacteristic? = null
    private var outChar: BluetoothGattCharacteristic? = null
    private var userDisconnect = false
    private var retries = 0
    @Volatile private var boardSleeping = false
    private var reconnectJob: Job? = null
    private var scanJob: Job? = null

    // ---- serial GATT queue ----
    private sealed class Op {
        class Write(val bytes: ByteArray) : Op()
        class EnableNotify(val ch: BluetoothGattCharacteristic) : Op()
    }
    private val ops = Channel<Op>(Channel.UNLIMITED)
    @Volatile private var pending: CompletableDeferred<Boolean>? = null

    // ---- replies ----
    private val rx = StringBuilder()
    private val waiting = HashMap<String, CompletableDeferred<Any?>>()
    private val requestLock = Mutex()

    init {
        scope.launch {
            for (op in ops) {
                val g = gatt ?: continue
                val done = CompletableDeferred<Boolean>()
                pending = done
                val started = runCatching { start(g, op) }.getOrDefault(false)
                if (started) withTimeoutOrNull(3000) { done.await() }
                pending = null
            }
        }
    }

    private fun start(g: BluetoothGatt, op: Op): Boolean = when (op) {
        is Op.Write -> {
            val ch = cmdChar ?: return false
            if (Build.VERSION.SDK_INT >= 33) {
                g.writeCharacteristic(ch, op.bytes, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT) ==
                    BluetoothGatt.GATT_SUCCESS
            } else {
                @Suppress("DEPRECATION")
                ch.writeType = BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
                @Suppress("DEPRECATION")
                ch.value = op.bytes
                @Suppress("DEPRECATION")
                g.writeCharacteristic(ch)
            }
        }
        is Op.EnableNotify -> {
            g.setCharacteristicNotification(op.ch, true)
            val d = op.ch.getDescriptor(CCCD)
            if (d == null) false
            else if (Build.VERSION.SDK_INT >= 33) {
                g.writeDescriptor(d, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE) == BluetoothGatt.GATT_SUCCESS
            } else {
                @Suppress("DEPRECATION")
                d.value = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
                @Suppress("DEPRECATION")
                g.writeDescriptor(d)
            }
        }
    }

    // ---- public API ----

    fun clearMessage() { _message.value = null }

    fun scan() {
        val scanner = manager?.adapter?.bluetoothLeScanner ?: run { _message.value = "Bluetooth is off"; return }
        stopScan()
        _found.value = emptyList()
        _status.value = Status.SCANNING
        // No hardware filter: some phones drop 128-bit service filters. Results are checked in
        // the callback instead (our service, or the name "Byteling").
        val settings = ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build()
        runCatching { scanner.startScan(null, settings, scanCb) }
            .onFailure { _message.value = "Scan failed: ${it.message}"; _status.value = Status.IDLE; return }
        scanJob = scope.launch {
            delay(12_000)
            stopScan()
        }
    }

    fun stopScan() {
        scanJob?.cancel()
        scanJob = null
        runCatching { manager?.adapter?.bluetoothLeScanner?.stopScan(scanCb) }
        if (_status.value == Status.SCANNING) _status.value = Status.IDLE
    }

    fun connect(address: String) {
        retries = 0
        reconnect(address)
    }

    private fun reconnect(address: String) {
        stopScan()
        reconnectJob?.cancel()
        closeGatt()
        userDisconnect = false
        val device: BluetoothDevice = manager?.adapter?.getRemoteDevice(address) ?: return
        _status.value = Status.CONNECTING
        gatt = device.connectGatt(context, false, gattCb, BluetoothDevice.TRANSPORT_LE)
    }

    private fun waitForWake(address: String) {
        val device: BluetoothDevice = manager?.adapter?.getRemoteDevice(address) ?: return
        _status.value = Status.ASLEEP
        gatt = device.connectGatt(context, true, gattCb, BluetoothDevice.TRANSPORT_LE)
    }

    fun disconnect() {
        boardSleeping = false
        userDisconnect = true
        reconnectJob?.cancel()
        gatt?.disconnect()
        closeGatt()
        _state.value = null
        _status.value = Status.IDLE
    }

    /** Fire and forget. Dropped while not connected. */
    fun send(line: String) {
        if (_status.value != Status.CONNECTED) return
        ops.trySend(Op.Write((line + "\n").toByteArray()))
    }

    /**
     * Sends one command and waits for its reply's "data" (a JSONObject or JSONArray), or null
     * on timeout / not connected. One request in flight at a time.
     */
    suspend fun request(line: String, timeoutMs: Long = 4000): Any? = requestLock.withLock {
        if (_status.value != Status.CONNECTED) return@withLock null
        val re = line.trim().substringBefore(' ')
        val d = CompletableDeferred<Any?>()
        synchronized(waiting) { waiting[re] = d }
        ops.trySend(Op.Write((line + "\n").toByteArray()))
        val r = withTimeoutOrNull(timeoutMs) { d.await() }
        synchronized(waiting) { waiting.remove(re) }
        r
    }

    suspend fun requestObj(line: String, timeoutMs: Long = 4000): JSONObject? = request(line, timeoutMs) as? JSONObject

    // ---- callbacks ----

    private val scanCb = object : ScanCallback() {
        override fun onScanResult(callbackType: Int, result: ScanResult) {
            val d = result.device
            val rec = result.scanRecord
            val advName = rec?.deviceName ?: runCatching { d.name }.getOrNull()
            val ours = rec?.serviceUuids?.any { it.uuid == SERVICE } == true || advName?.startsWith("Byteling") == true
            if (!ours) return
            val name = advName ?: "Byteling"
            val f = Found(d.address, name, result.rssi)
            _found.value = (_found.value.filter { it.address != f.address } + f).sortedByDescending { it.rssi }
        }

        override fun onScanFailed(errorCode: Int) {
            _message.value = "Scan failed ($errorCode)"
            _status.value = Status.IDLE
        }
    }

    private val gattCb = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, newState: Int) {
            if (newState == BluetoothProfile.STATE_CONNECTED) {
                scope.launch { setUp(g) }
            } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                val address = g.device.address
                pending?.complete(false)
                failWaiting()
                if (g == gatt) closeGatt()
                _status.value = Status.IDLE
                _state.value = null
                if (boardSleeping && !userDisconnect) {
                    // Android's background connect completes whenever the board advertises again.
                    scope.launch { waitForWake(address) }
                } else if (!userDisconnect && retries < 5) {
                    retries++
                    _message.value = if (retries == 1) "Lost the board, retrying…" else null
                    reconnectJob = scope.launch {
                        delay(2000L * retries)
                        if (_status.value == Status.IDLE && !userDisconnect) reconnect(address)
                    }
                } else if (!userDisconnect) {
                    _message.value = "Couldn't reach the board. Is it on?"
                }
            }
        }

        override fun onMtuChanged(g: BluetoothGatt, mtu: Int, status: Int) { mtuDone?.complete(Unit) }

        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) { servicesDone?.complete(status) }

        override fun onCharacteristicWrite(g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int) {
            pending?.complete(status == BluetoothGatt.GATT_SUCCESS)
        }

        override fun onDescriptorWrite(g: BluetoothGatt, d: BluetoothGattDescriptor, status: Int) {
            pending?.complete(status == BluetoothGatt.GATT_SUCCESS)
        }

        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray) {
            if (c.uuid == OUT) received(value)
        }

        @Deprecated("Android 12 and older")
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic) {
            @Suppress("DEPRECATION")
            if (c.uuid == OUT) received(c.value ?: ByteArray(0))
        }
    }

    @Volatile private var mtuDone: CompletableDeferred<Unit>? = null
    @Volatile private var servicesDone: CompletableDeferred<Int>? = null

    private suspend fun setUp(g: BluetoothGatt) {
        mtuDone = CompletableDeferred()
        if (g.requestMtu(247)) withTimeoutOrNull(2500) { mtuDone?.await() }
        servicesDone = CompletableDeferred()
        if (!g.discoverServices()) { _message.value = "Service discovery failed"; g.disconnect(); return }
        withTimeoutOrNull(6000) { servicesDone?.await() } ?: run {
            _message.value = "The board didn't answer"; g.disconnect(); return
        }
        val svc = g.getService(SERVICE) ?: run {
            _message.value = "That device isn't running the Byteling firmware"; g.disconnect(); return
        }
        cmdChar = svc.getCharacteristic(CMD)
        outChar = svc.getCharacteristic(OUT)
        if (cmdChar == null || outChar == null) {
            _message.value = "Firmware too old for this app"; g.disconnect(); return
        }
        synchronized(rx) { rx.clear() }
        ops.trySend(Op.EnableNotify(outChar!!))
        _status.value = Status.CONNECTED
        retries = 0
        boardSleeping = false
        lastAddress = g.device.address
        _message.value = null
        send("state")
    }

    private fun received(bytes: ByteArray) {
        val lines = ArrayList<String>()
        synchronized(rx) {
            rx.append(bytes.toString(Charsets.UTF_8))
            while (true) {
                val i = rx.indexOf("\n")
                if (i < 0) break
                lines += rx.substring(0, i)
                rx.delete(0, i + 1)
            }
            if (rx.length > 16000) rx.clear()  // never let a lost newline grow without bound
        }
        for (l in lines) handleLine(l)
    }

    private fun handleLine(line: String) {
        val msg = runCatching { JSONObject(line) }.getOrNull() ?: return
        val re = msg.optString("re")
        val data = msg.opt("data")
        when (re) {
            "sleep" -> {
                boardSleeping = true
                _message.value = "The board went to sleep. Press its button to wake it."
            }
            "state" -> if (data is JSONObject) _state.value = data
            "link" -> if (data is JSONObject) _linkEvents.tryEmit(data)
        }
        val d = synchronized(waiting) { waiting.remove(re) }
        d?.complete(if (data is JSONObject || data is JSONArray) data else null)
    }

    private fun failWaiting() {
        val all = synchronized(waiting) { waiting.values.toList().also { waiting.clear() } }
        all.forEach { it.complete(null) }
    }

    private fun closeGatt() {
        runCatching { gatt?.close() }
        gatt = null
        cmdChar = null
        outChar = null
    }

    var lastAddress: String?
        get() = context.getSharedPreferences("link", Context.MODE_PRIVATE).getString("address", null)
        private set(v) { context.getSharedPreferences("link", Context.MODE_PRIVATE).edit().putString("address", v).apply() }

    companion object {
        val SERVICE: UUID = UUID.fromString("b7e10001-5a1e-4c2b-9f00-6279746c6e67")
        val CMD: UUID = UUID.fromString("b7e10002-5a1e-4c2b-9f00-6279746c6e67")
        val OUT: UUID = UUID.fromString("b7e10003-5a1e-4c2b-9f00-6279746c6e67")
        val CCCD: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
    }
}
