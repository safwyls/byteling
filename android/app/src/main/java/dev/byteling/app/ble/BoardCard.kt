package dev.byteling.app.ble

import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.util.zip.CRC32

/**
 * The board's SD card, through its commands (firmware card.cpp): backups, the battery log, past
 * lives with their stat timelines, and the sprite library. Everything goes over the Bluetooth
 * link; sprite uploads use the board's web server instead when it's on the same Wi-Fi (much
 * faster), and fall back to Bluetooth.
 */
class BoardCard(private val board: BoardLink) {

    data class Status(val present: Boolean, val totalMB: Long, val freeMB: Long, val uid: String, val err: String = "")

    suspend fun status(mount: Boolean = false): Status? {
        val r = board.requestObj(if (mount) "card mount" else "card", 6000) ?: return null
        if (!r.has("card")) return null   // a board without a card slot (or older firmware)
        return Status(r.optInt("card") == 1, r.optLong("totalMB"), r.optLong("freeMB"), r.optString("uid"), r.optString("err"))
    }

    // ---- backups ----

    data class BackupFile(val rel: String, val saved: Long)
    data class BoardBackups(val uid: String, val here: Boolean, val board: String, val pet: String, val species: String,
                            val alive: Boolean, val saved: Long, val files: List<BackupFile>)

    suspend fun backups(): List<BoardBackups>? {
        val r = board.requestObj("backups", 8000) ?: return null
        if (!r.optBoolean("ok")) return null
        val a = r.optJSONArray("boards") ?: return emptyList()
        return (0 until a.length()).map { i ->
            val o = a.getJSONObject(i)
            val f = o.optJSONArray("files")
            val files = if (f == null) emptyList() else (0 until f.length()).map {
                val x = f.getJSONObject(it)
                BackupFile(x.optString("rel"), x.optLong("saved"))
            }.sortedByDescending { it.saved }
            BoardBackups(o.optString("uid"), o.optInt("here") == 1, o.optString("board"), o.optString("pet"),
                o.optString("species"), o.optInt("alive") == 1, o.optLong("saved"), files)
        }.sortedWith(compareByDescending<BoardBackups> { it.here }.thenByDescending { it.saved })
    }

    /** null = done, else why not. */
    suspend fun backupNow(): String? = errOf(board.requestObj("backup", 15000))
    suspend fun restore(rel: String): String? = errOf(board.requestObj("restore $rel", 20000))
    /** A dead pet back as it was at its last timeline row (every 30 min while it was alive). */
    suspend fun revive(): String? = errOf(board.requestObj("revive", 20000))

    // ---- battery log ----

    data class BattRow(val t: Long, val mv: Int, val pct: Int, val flags: Int) {
        val charging get() = flags and 1 != 0
        val full get() = flags and 2 != 0
        val screen get() = flags and 4 != 0
        val asleep get() = flags and 8 != 0
    }

    suspend fun battDays(): List<String> {
        val a = board.requestObj("battdays", 6000)?.optJSONArray("days") ?: return emptyList()
        return (0 until a.length()).map { a.getString(it) }
    }

    suspend fun battLog(day: String, progress: (Float) -> Unit = {}): List<BattRow>? {
        val csv = fetchText("battlog $day", progress) ?: return null
        return csv.lineSequence().drop(1).mapNotNull { l ->
            val f = l.split(',')
            if (f.size < 4) null
            else BattRow(f[0].toLongOrNull() ?: return@mapNotNull null, f[1].toIntOrNull() ?: 0, f[2].toIntOrNull() ?: -1,
                f[3].toIntOrNull() ?: 0)
        }.toList()
    }

    // ---- past lives ----

    data class Form(val sheet: String, val name: String, val at: Long)
    data class Life(val born: Long, val ended: Long, val ageMin: Long, val generation: Int, val end: String,
                    val current: Boolean, val mistakes: Int, val trainings: Int, val battles: Int, val wins: Int,
                    val difficulty: String, val nick: String, val forms: List<Form>) {
        val name get() = nick.ifEmpty { forms.lastOrNull()?.name ?: "?" }
        val sheet get() = forms.lastOrNull()?.sheet ?: "egg"
    }

    suspend fun lives(): List<Life>? {
        val out = ArrayList<Life>()
        var off = 0L
        while (off >= 0 && out.size < 2000) {
            val r = board.requestObj("lives $off", 6000) ?: return if (out.isEmpty()) null else out
            if (!r.optBoolean("ok")) return if (out.isEmpty()) null else out
            val a = r.optJSONArray("lives") ?: break
            for (i in 0 until a.length()) {
                val o = a.getJSONObject(i)
                val fa = o.optJSONArray("forms")
                val forms = if (fa == null) emptyList() else (0 until fa.length()).map {
                    val f = fa.getJSONObject(it)
                    Form(f.optString("sheet"), f.optString("name"), f.optLong("at"))
                }
                out += Life(o.optLong("born"), o.optLong("ended"), o.optLong("ageMin"), o.optInt("generation"),
                    o.optString("end"), o.optInt("current") == 1, o.optInt("mistakes"), o.optInt("trainings"),
                    o.optInt("battles"), o.optInt("wins"), o.optString("difficulty"), o.optString("nick"), forms)
            }
            off = r.optLong("next", -1)
        }
        return out
    }

    /** A life's stat rows: header names to values, oldest first. */
    suspend fun timeline(born: Long, progress: (Float) -> Unit = {}): List<Map<String, String>>? {
        val csv = fetchText("timeline $born", progress) ?: return null
        val lines = csv.lines().filter { it.isNotBlank() }
        if (lines.isEmpty()) return emptyList()
        val head = lines[0].split(',')
        return lines.drop(1).map { l -> head.zip(l.split(',')).toMap() }
    }

    // ---- sprite library ----

    data class LibItem(val sheet: String, val label: String, val size: Long, val installed: Boolean)

    suspend fun lib(): List<LibItem>? {
        val out = ArrayList<LibItem>()
        var off = 0L
        while (off >= 0) {
            val r = board.requestObj("lib $off", 8000) ?: return if (out.isEmpty()) null else out
            if (!r.optBoolean("ok")) return if (out.isEmpty()) null else out
            val a = r.optJSONArray("items") ?: break
            for (i in 0 until a.length()) {
                val o = a.getJSONObject(i)
                out += LibItem(o.optString("sheet"), o.optString("label"), o.optLong("size"), o.optInt("installed") == 1)
            }
            off = r.optLong("next", -1)
        }
        return out.sortedWith(compareBy({ it.sheet }, { it.label }))
    }

    suspend fun install(sheet: String, label: String) = errOf(board.requestObj("libinstall $sheet $label", 15000))
    suspend fun saveInstalled(sheet: String, label: String) = errOf(board.requestObj("libsave $sheet $label", 15000))
    suspend fun delete(sheet: String, label: String) = errOf(board.requestObj("libdel $sheet $label", 6000))
    suspend fun revert(sheet: String) = errOf(board.requestObj("librevert $sheet", 6000))

    /** Puts a .spr in the library: over Wi-Fi when `ip` answers, else in Bluetooth pieces. */
    suspend fun upload(sheet: String, label: String, spr: ByteArray, ip: String?, progress: (Float) -> Unit): String? {
        if (!ip.isNullOrBlank() && ip != "0.0.0.0") {
            val viaWifi = runCatching { kotlinx.coroutines.withContext(kotlinx.coroutines.Dispatchers.IO) { httpUpload(ip, sheet, label, spr) } }
            viaWifi.getOrNull()?.let { if (it.isEmpty()) return null else return it }
        }
        for (off in spr.indices step PIECE) {
            val k = minOf(PIECE, spr.size - off)
            val b64 = android.util.Base64.encodeToString(spr, off, k, android.util.Base64.NO_WRAP)
            val r = board.requestObj("libput $sheet $label $off $b64", 6000)
                ?: board.requestObj("libput $sheet $label $off $b64", 6000)   // one retry
                ?: return "the board stopped answering"
            if (!r.optBoolean("ok")) return r.optString("err", "upload failed")
            progress((off + k).toFloat() / spr.size)
        }
        val crc = CRC32().apply { update(spr) }.value
        return errOf(board.requestObj("libcommit $sheet $label ${spr.size} $crc", 15000))
    }

    /** "" = kept, a message = refused, null = couldn't reach the board over Wi-Fi. */
    private fun httpUpload(ip: String, sheet: String, label: String, spr: ByteArray): String? {
        val boundary = "byteling${System.nanoTime()}"
        val c = URL("http://$ip/api/card/lib?sheet=$sheet&label=$label").openConnection() as HttpURLConnection
        c.connectTimeout = 2500
        c.readTimeout = 20000
        c.doOutput = true
        c.requestMethod = "POST"
        c.setRequestProperty("Content-Type", "multipart/form-data; boundary=$boundary")
        val head = "--$boundary\r\nContent-Disposition: form-data; name=\"file\"; filename=\"$label.spr\"\r\n" +
            "Content-Type: application/octet-stream\r\n\r\n"
        val tail = "\r\n--$boundary--\r\n"
        c.setFixedLengthStreamingMode(head.length + spr.size + tail.length)
        return try {
            c.outputStream.use { it.write(head.toByteArray()); it.write(spr); it.write(tail.toByteArray()) }
            val code = c.responseCode
            val body = (if (code < 400) c.inputStream else c.errorStream)?.bufferedReader()?.readText() ?: ""
            val j = runCatching { JSONObject(body) }.getOrNull()
            if (code == 200 && j?.optBoolean("ok") == true) "" else j?.optString("err") ?: "HTTP $code"
        } catch (e: java.io.IOException) {
            null
        } finally {
            c.disconnect()
        }
    }

    // ---- helpers ----

    /** Pages of a CSV file ("cmd <offset>" until next is -1). */
    private suspend fun fetchText(cmd: String, progress: (Float) -> Unit): String? {
        val sb = StringBuilder()
        var off = 0L
        while (off >= 0) {
            val r = board.requestObj("$cmd $off", 6000) ?: return if (sb.isEmpty()) null else sb.toString()
            if (!r.optBoolean("ok")) return if (sb.isEmpty()) null else sb.toString()
            sb.append(r.optString("data"))
            off = r.optLong("next", -1)
            val size = r.optLong("size", 1).coerceAtLeast(1)
            progress(if (off < 0) 1f else off.toFloat() / size)
        }
        return sb.toString()
    }

    private fun errOf(r: JSONObject?): String? = when {
        r == null -> "the board didn't answer"
        r.optBoolean("ok") -> null
        else -> r.optString("err", "it didn't work")
    }

    companion object {
        const val PIECE = 128   // bytes per libput: its base64 fits one Bluetooth write
    }
}
