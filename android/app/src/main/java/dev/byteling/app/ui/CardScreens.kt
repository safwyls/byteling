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
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.FilterChip
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import dev.byteling.app.AppViewModel
import dev.byteling.app.Sprites
import dev.byteling.app.ble.BoardCard
import kotlinx.coroutines.launch
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

// ---- the card on the Board screen ----

/** Shows only for boards with a card slot (they answer "card"). */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun SdCardCard(vm: AppViewModel, open: (String) -> Unit) {
    var st by remember { mutableStateOf<BoardCard.Status?>(null) }
    var asked by remember { mutableStateOf(false) }
    val scope = rememberCoroutineScope()
    LaunchedEffect(Unit) { st = vm.card.status(); asked = true }
    val s = st ?: return
    Card("SD card") {
        if (!s.present) {
            Text("No card in the board (or it can't be read).", color = Pal.dim, fontSize = 13.sp)
            if (s.err.isNotEmpty()) Text("Board says: ${s.err}", color = Pal.warn, fontFamily = Mono, fontSize = 11.sp)
            OutlinedButton(onClick = { scope.launch { st = vm.card.status(mount = true) ?: st } }) { Text("Look again") }
            return@Card
        }
        Text("${gb(s.freeMB)} free of ${gb(s.totalMB)}", color = Pal.text, fontFamily = Mono, fontSize = 13.sp)
        Text("The board backs up its pet every 15 minutes and before it sleeps, logs its battery every minute, " +
            "and keeps every pet's life here.", color = Pal.dim, fontSize = 12.sp)
        val board by vm.board.state.collectAsState()
        var reviveAsk by remember { mutableStateOf(false) }
        if (board?.optInt("alive", 1) == 0) {
            Spacer(Modifier.height(6.dp))
            Text("Its pet has died. If that wasn't fair, the card can bring it back as it was at its last " +
                "timeline row (one every 30 minutes while it lived).", color = Pal.gold, fontSize = 12.sp)
            OutlinedButton(onClick = { reviveAsk = true }) { Text("Revive from the timeline") }
        }
        if (reviveAsk) AlertDialog(
            onDismissRequest = { reviveAsk = false },
            title = { Text("Revive ${board?.optString("name") ?: "it"}?") },
            text = { Text("It comes back with the age, hearts, weight and mistakes of its last timeline row, and its " +
                "death is taken out of past pets. Anything after that row is undone.") },
            confirmButton = {
                TextButton(onClick = {
                    reviveAsk = false
                    scope.launch { vm.say(vm.card.revive()?.let { "Couldn't revive it: $it" } ?: "It's back") }
                }) { Text("Revive") }
            },
            dismissButton = { TextButton(onClick = { reviveAsk = false }) { Text("Cancel") } },
        )
        Spacer(Modifier.height(6.dp))
        FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            OutlinedButton(onClick = {
                scope.launch { vm.say(vm.card.backupNow()?.let { "Backup failed: $it" } ?: "Backed up to the card") }
            }) { Text("Back up now") }
            OutlinedButton(onClick = { open("backups") }) { Text("Backups") }
            OutlinedButton(onClick = { open("battery") }) { Text("Battery log") }
            OutlinedButton(onClick = { open("lives") }) { Text("Past pets") }
            OutlinedButton(onClick = { open("library") }) { Text("Sprite library") }
        }
    }
}

private fun gb(mb: Long) = if (mb >= 1024) "%.1f GB".format(Locale.US, mb / 1024.0) else "$mb MB"
private val dayFmt = SimpleDateFormat("MMM d, HH:mm", Locale.getDefault())
private fun whenText(t: Long) = if (t < 1_700_000_000L) "before the clock was set" else dayFmt.format(Date(t * 1000))
private fun ageText(min: Long): String {
    val d = min / 1440
    val h = min % 1440 / 60
    return if (d > 0) "${d}d ${h}h" else "${h}h ${min % 60}m"
}

// ---- the pages ----

@Composable
fun CardPage(vm: AppViewModel, page: String, back: () -> Unit) {
    Column(Modifier.verticalScroll(rememberScrollState()).padding(vertical = 8.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.padding(horizontal = 8.dp)) {
            TextButton(onClick = back) { Text("< Back") }
            Text(when (page) {
                "backups" -> "Backups"
                "battery" -> "Battery log"
                "lives" -> "Past pets"
                else -> "Sprite library"
            }, color = Pal.gold, fontFamily = Mono, fontSize = 16.sp)
        }
        when (page) {
            "backups" -> BackupsPage(vm)
            "battery" -> BatteryPage(vm)
            "lives" -> LivesPage(vm)
            "library" -> LibraryPage(vm)
        }
        Spacer(Modifier.height(24.dp))
    }
}

@Composable
private fun Loading(what: String, progress: Float? = null) = Card {
    Text(what, color = Pal.dim, fontSize = 13.sp)
    if (progress != null) LinearProgressIndicator(progress = { progress }, modifier = Modifier.fillMaxWidth().padding(top = 6.dp))
}

// ---- backups ----

@Composable
private fun BackupsPage(vm: AppViewModel) {
    var list by remember { mutableStateOf<List<BoardCard.BoardBackups>?>(null) }
    var failed by remember { mutableStateOf(false) }
    var confirm by remember { mutableStateOf<Pair<BoardCard.BoardBackups, BoardCard.BackupFile>?>(null) }
    val scope = rememberCoroutineScope()
    LaunchedEffect(Unit) { list = vm.card.backups(); failed = list == null }
    val l = list
    if (l == null) { if (failed) Card { Text("Couldn't read the card.", color = Pal.warn) } else Loading("Reading backups…"); return }
    if (l.isEmpty()) { Card { Text("No backups on the card yet.", color = Pal.dim) }; return }
    for (b in l) {
        Card(if (b.here) "This board" else "Another board (${boardName(b.board)})") {
            Text("${b.pet} · ${b.species}${if (b.alive) "" else " (gone)"}", color = Pal.text, fontSize = 14.sp)
            for (f in b.files) {
                Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.fillMaxWidth()) {
                    Column(Modifier.weight(1f)) {
                        Text(whenText(f.saved), color = Pal.text, fontFamily = Mono, fontSize = 13.sp)
                        Text(when {
                            f.rel.endsWith("/backup.bkp") -> "latest"
                            f.rel.contains("/daily/") -> "daily"
                            f.rel.contains("/recent/") -> "earlier (kept from before the latest)"
                            f.rel.contains("/replaced-") -> "replaced by a restore"
                            else -> ""
                        }, color = Pal.dim, fontSize = 11.sp)
                    }
                    TextButton(onClick = { confirm = b to f }) { Text("Restore") }
                }
            }
        }
    }
    confirm?.let { (b, f) ->
        AlertDialog(
            onDismissRequest = { confirm = null },
            title = { Text("Restore ${b.pet}?") },
            text = {
                Text("The board's pet is replaced by ${b.pet} as it was on ${whenText(f.saved)}." +
                    (if (b.here) " Its settings come back too." else " It keeps its own screen and Wi-Fi settings.") +
                    " The pet it has now is kept on the card.")
            },
            confirmButton = {
                TextButton(onClick = {
                    confirm = null
                    scope.launch {
                        val err = vm.card.restore(f.rel)
                        vm.say(err?.let { "Restore failed: $it" } ?: "${b.pet} is back on the board")
                        list = vm.card.backups()
                    }
                }) { Text("Restore") }
            },
            dismissButton = { TextButton(onClick = { confirm = null }) { Text("Cancel") } },
        )
    }
}

private fun boardName(id: String) = when {
    id.contains("c6") -> "C6 touch"
    id == "esp32-lcd" -> "S3"
    id.contains("amoled") -> "S3 AMOLED"
    else -> id
}

// ---- battery log ----

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun BatteryPage(vm: AppViewModel) {
    var days by remember { mutableStateOf<List<String>?>(null) }
    var day by remember { mutableStateOf<String?>(null) }
    var rows by remember { mutableStateOf<List<BoardCard.BattRow>?>(null) }
    var progress by remember { mutableStateOf(0f) }
    LaunchedEffect(Unit) { days = vm.card.battDays(); day = days?.firstOrNull() }
    LaunchedEffect(day) {
        val d = day ?: return@LaunchedEffect
        rows = null
        progress = 0f
        rows = vm.card.battLog(d) { progress = it } ?: emptyList()
    }
    val ds = days
    if (ds == null) { Loading("Reading the log…"); return }
    if (ds.isEmpty()) { Card { Text("No battery log yet: the board writes one every few minutes while it runs.", color = Pal.dim) }; return }
    Card {
        FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            for (d in ds.take(14)) FilterChip(selected = d == day, onClick = { day = d }, label = { Text(dayLabel(d)) })
        }
    }
    val r = rows
    if (r == null) { Loading("Fetching ${dayLabel(day ?: "")}…", progress); return }
    if (r.isEmpty()) { Card { Text("Nothing logged that day.", color = Pal.dim) }; return }
    Card(dayLabel(day ?: "")) {
        BatteryChart(r)
        Spacer(Modifier.height(6.dp))
        Row {
            Legend(Pal.acc, "running")
            Legend(Pal.good, "charging")
            Legend(Pal.dim, "asleep")
        }
        Spacer(Modifier.height(6.dp))
        for (line in batterySummary(r)) Text(line, color = Pal.text, fontFamily = Mono, fontSize = 12.sp)
    }
}

@Composable
private fun Legend(c: Color, label: String) {
    Canvas(Modifier.padding(top = 5.dp, end = 4.dp).width(10.dp).height(10.dp)) { drawRect(c) }
    Text(label, color = Pal.dim, fontSize = 11.sp, modifier = Modifier.padding(end = 12.dp))
}

private fun dayLabel(d: String): String {
    if (d.length != 8 || !d.all { it.isDigit() }) return d
    val p = SimpleDateFormat("yyyyMMdd", Locale.US).parse(d) ?: return d
    return SimpleDateFormat("EEE MMM d", Locale.getDefault()).format(p)
}

private fun batterySummary(r: List<BoardCard.BattRow>): List<String> {
    val first = r.first()
    val last = r.last()
    val hours = (last.t - first.t) / 3600.0
    val out = ArrayList<String>()
    out += "%.2f V (%d%%) -> %.2f V (%d%%) over %.1f h".format(Locale.US, first.mv / 1000.0, first.pct, last.mv / 1000.0,
        last.pct, hours)
    // drain while not charging, split by screen on / off / asleep
    fun rate(pick: (BoardCard.BattRow) -> Boolean): String? {
        var dp = 0.0
        var dt = 0.0
        for (i in 1 until r.size) {
            val a = r[i - 1]
            val b = r[i]
            val gap = b.t - a.t
            if (gap <= 0 || gap > 20 * 60 || a.charging || b.charging || a.pct < 0 || b.pct < 0 || !pick(b)) continue
            dp += (a.pct - b.pct).toDouble()
            dt += gap / 3600.0
        }
        return if (dt >= 0.25) "%.1f %%/h over %.1f h".format(Locale.US, dp / dt, dt) else null
    }
    rate { it.screen && !it.asleep }?.let { out += "Screen on:  $it" }
    rate { !it.screen && !it.asleep }?.let { out += "Screen off: $it" }
    rate { it.asleep }?.let { out += "Asleep:     $it" }
    val minMv = r.minOf { it.mv }
    out += "Lowest %.2f V".format(Locale.US, minMv / 1000.0)
    return out
}

@Composable
private fun BatteryChart(r: List<BoardCard.BattRow>) {
    Canvas(Modifier.fillMaxWidth().height(200.dp)) {
        val t0 = r.first().t
        val t1 = maxOf(r.last().t, t0 + 600)
        val lo = minOf(3.3, r.minOf { it.mv } / 1000.0 - 0.05)
        val hi = maxOf(4.25, r.maxOf { it.mv } / 1000.0 + 0.05)
        fun x(t: Long) = ((t - t0).toFloat() / (t1 - t0)) * size.width
        fun y(v: Double) = size.height - ((v - lo) / (hi - lo)).toFloat() * size.height
        for (g in listOf(3.4, 3.7, 4.0, 4.2)) {
            if (g < lo || g > hi) continue
            drawLine(Pal.edge, Offset(0f, y(g)), Offset(size.width, y(g)), 1f)
        }
        // hour ticks
        val zone = java.util.TimeZone.getDefault()
        var h = (t0 / 3600 + 1) * 3600
        while (h < t1) {
            val local = (h + zone.getOffset(h * 1000) / 1000) % 86400 / 3600
            val big = local % 6 == 0L
            drawLine(Pal.edge, Offset(x(h), size.height), Offset(x(h), size.height - if (big) 14f else 6f), if (big) 2f else 1f)
            h += 3600
        }
        for (i in 1 until r.size) {
            val a = r[i - 1]
            val b = r[i]
            if (b.t - a.t > 20 * 60) continue   // a gap: off, or between logs
            val c = when { b.charging -> Pal.good; b.asleep -> Pal.dim; else -> Pal.acc }
            drawLine(c, Offset(x(a.t), y(a.mv / 1000.0)), Offset(x(b.t), y(b.mv / 1000.0)), 3f)
        }
        drawRect(Pal.edge, style = Stroke(1f))
    }
    Row(Modifier.fillMaxWidth()) {
        Text("%.1f V".format(Locale.US, maxOf(4.25, r.maxOf { it.mv } / 1000.0 + 0.05)), color = Pal.dim, fontSize = 10.sp,
            modifier = Modifier.weight(1f))
        Text("grid: 3.4 / 3.7 / 4.0 / 4.2 V · ticks every hour", color = Pal.dim, fontSize = 10.sp)
    }
}

// ---- past lives ----

@Composable
private fun LivesPage(vm: AppViewModel) {
    var lives by remember { mutableStateOf<List<BoardCard.Life>?>(null) }
    var failed by remember { mutableStateOf(false) }
    var open by remember { mutableStateOf<BoardCard.Life?>(null) }
    LaunchedEffect(Unit) { lives = vm.card.lives(); failed = lives == null }
    val o = open
    if (o != null) { LifeDetail(vm, o) { open = null }; return }
    val l = lives
    if (l == null) { if (failed) Card { Text("Couldn't read the card.", color = Pal.warn) } else Loading("Reading past lives…"); return }
    if (l.isEmpty()) { Card { Text("No lives recorded yet.", color = Pal.dim) }; return }
    for (life in l) {
        Card(modifier = Modifier.clickable { open = life }) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                SpriteView(life.sheet, 44)
                Spacer(Modifier.width(10.dp))
                Column(Modifier.weight(1f)) {
                    Text("${life.name} · gen ${life.generation}", color = Pal.text, fontSize = 14.sp)
                    Text(if (life.current) "alive · ${ageText(life.ageMin)} so far" else "${ageText(life.ageMin)} · ${life.end.lowercase()}",
                        color = if (life.current) Pal.good else Pal.dim, fontSize = 12.sp)
                    Text("${life.wins}/${life.battles} wins · ${life.trainings} trainings · ${life.mistakes} mistakes · ${life.difficulty.lowercase()}",
                        color = Pal.dim, fontSize = 11.sp)
                }
            }
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun LifeDetail(vm: AppViewModel, life: BoardCard.Life, back: () -> Unit) {
    var rows by remember { mutableStateOf<List<Map<String, String>>?>(null) }
    var progress by remember { mutableStateOf(0f) }
    var metric by remember { mutableStateOf("weight") }
    LaunchedEffect(life.born) { rows = vm.card.timeline(life.born) { progress = it } ?: emptyList() }
    Card {
        TextButton(onClick = back) { Text("< All pets") }
        Text("${life.name} · generation ${life.generation}", color = Pal.gold, fontFamily = Mono, fontSize = 15.sp)
        Text(if (life.current) "Alive, ${ageText(life.ageMin)} old" else "Lived ${ageText(life.ageMin)}; ${life.end.lowercase()}",
            color = Pal.dim, fontSize = 12.sp)
        Spacer(Modifier.height(8.dp))
        FlowRow(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            for (f in life.forms) Column(horizontalAlignment = Alignment.CenterHorizontally) {
                SpriteView(f.sheet, 40)
                Text(f.name, color = Pal.text, fontSize = 11.sp)
                Text(whenText(f.at), color = Pal.dim, fontSize = 10.sp)
            }
        }
    }
    val r = rows
    if (r == null) { Loading("Fetching its timeline…", progress); return }
    if (r.size < 2) { Card { Text("Not enough of a timeline yet (a row every 30 minutes).", color = Pal.dim) }; return }
    Card("Over its life") {
        FlowRow(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            for (m in listOf("weight", "power", "strength", "hunger", "effort", "mistakes", "wins"))
                FilterChip(selected = m == metric, onClick = { metric = m }, label = { Text(m) })
        }
        val pts = r.mapNotNull { row ->
            val a = row["age_min"]?.toFloatOrNull() ?: return@mapNotNull null
            val v = row[metric]?.toFloatOrNull() ?: return@mapNotNull null
            a to v
        }
        if (pts.size < 2) { Text("No data for $metric.", color = Pal.dim); return@Card }
        val lo = pts.minOf { it.second }
        val hi = maxOf(pts.maxOf { it.second }, lo + 1f)
        Canvas(Modifier.fillMaxWidth().height(160.dp).padding(top = 8.dp)) {
            val a0 = pts.first().first
            val a1 = maxOf(pts.last().first, a0 + 1f)
            fun x(a: Float) = (a - a0) / (a1 - a0) * size.width
            fun y(v: Float) = size.height - (v - lo) / (hi - lo) * size.height
            for (i in 1 until pts.size)
                drawLine(Pal.acc, Offset(x(pts[i - 1].first), y(pts[i - 1].second)), Offset(x(pts[i].first), y(pts[i].second)), 3f)
            drawRect(Pal.edge, style = Stroke(1f))
        }
        Text("%s from %s to %s · age %s to %s".format(Locale.US, metric, fmt(lo), fmt(hi),
            ageText(pts.first().first.toLong()), ageText(pts.last().first.toLong())), color = Pal.dim, fontSize = 11.sp)
    }
}

private fun fmt(v: Float) = if (v == v.toLong().toFloat()) v.toLong().toString() else "%.1f".format(Locale.US, v)

// ---- sprite library ----

@Composable
private fun LibraryPage(vm: AppViewModel) {
    var items by remember { mutableStateOf<List<BoardCard.LibItem>?>(null) }
    var failed by remember { mutableStateOf(false) }
    var adding by remember { mutableStateOf(false) }
    var working by remember { mutableStateOf<String?>(null) }
    var progress by remember { mutableStateOf<Float?>(null) }
    val scope = rememberCoroutineScope()
    suspend fun reload() { items = vm.card.lib(); failed = items == null }
    LaunchedEffect(Unit) { reload() }
    fun act(label: String, block: suspend () -> String?) = scope.launch {
        working = label
        val err = block()
        working = null
        progress = null
        vm.say(err ?: "$label: done")
        reload()
    }

    Card {
        Text("Sheets on the card can be installed on any board that reads it. Installing replaces the board's art " +
            "for that sheet; \"Built-in\" puts the original back.", color = Pal.dim, fontSize = 12.sp)
        OutlinedButton(onClick = { adding = true }, enabled = working == null) { Text("Add art to the library") }
        working?.let { Text("$it…", color = Pal.gold, fontSize = 12.sp) }
        progress?.let { LinearProgressIndicator(progress = { it }, modifier = Modifier.fillMaxWidth().padding(top = 4.dp)) }
    }
    val l = items
    if (l == null) { if (failed) Card { Text("Couldn't read the card.", color = Pal.warn) } else Loading("Reading the library…"); return }
    if (l.isEmpty()) Card { Text("The library is empty.", color = Pal.dim) }
    for ((sheet, list) in l.groupBy { it.sheet }) {
        val label = Sprites.SHEETS.firstOrNull { it.name == sheet }?.label ?: sheet
        Card(label) {
            for (it in list) {
                Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.fillMaxWidth()) {
                    Column(Modifier.weight(1f)) {
                        Text(it.label + if (it.installed) "  (installed)" else "",
                            color = if (it.installed) Pal.good else Pal.text, fontFamily = Mono, fontSize = 13.sp)
                        Text("${it.size / 1024} KB", color = Pal.dim, fontSize = 11.sp)
                    }
                    if (!it.installed)
                        TextButton(onClick = { act("Installing ${it.label}") { vm.card.install(sheet, it.label) } },
                            enabled = working == null) { Text("Install") }
                    TextButton(onClick = { act("Deleting ${it.label}") { vm.card.delete(sheet, it.label) } },
                        enabled = working == null) { Text("Delete") }
                }
            }
            TextButton(onClick = { act("Back to the built-in $label") { vm.card.revert(sheet) } }, enabled = working == null) {
                Text("Use built-in art")
            }
        }
    }
    if (adding) AddArtDialog(vm, dismiss = { adding = false }) { sheet, lbl, spr ->
        adding = false
        if (spr == null) act("Saving the board's $sheet as $lbl") { vm.card.saveInstalled(sheet, lbl) }
        else act("Uploading $lbl") {
            val ip = vm.board.state.value?.let { s -> if (s.optInt("wifi") == 2) s.optString("ip") else null }
            vm.card.upload(sheet, lbl, spr, ip) { p -> progress = p }
        }
    }
}

/** Pick a sheet and a label, then a picture (or "what the board shows now"). spr null = copy the board's. */
@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun AddArtDialog(vm: AppViewModel, dismiss: () -> Unit, done: (String, String, ByteArray?) -> Unit) {
    var sheet by remember { mutableStateOf(Sprites.SHEETS.first().name) }
    var label by remember { mutableStateOf("") }
    var err by remember { mutableStateOf<String?>(null) }
    val ctx = LocalContext.current
    val ok = label.matches(Regex("[a-z0-9_-]{1,16}"))
    val pick = androidx.activity.compose.rememberLauncherForActivityResult(
        androidx.activity.result.contract.ActivityResultContracts.GetContent()
    ) { uri: android.net.Uri? ->
        if (uri == null) return@rememberLauncherForActivityResult
        val bmp = ctx.contentResolver.openInputStream(uri)?.use {
            android.graphics.BitmapFactory.decodeStream(it, null, android.graphics.BitmapFactory.Options().apply { inScaled = false })
        }
        if (bmp == null) { err = "Couldn't read that image"; return@rememberLauncherForActivityResult }
        val (spr, why) = Sprites.toSpr(sheet, bmp)
        if (spr == null) err = why ?: "Can't use that image" else done(sheet, label, spr)
    }
    AlertDialog(
        onDismissRequest = dismiss,
        title = { Text("Add to the library") },
        text = {
            Column {
                Text("Sheet", color = Pal.dim, fontSize = 12.sp)
                FlowRow(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                    for (s in Sprites.SHEETS) FilterChip(selected = s.name == sheet, onClick = { sheet = s.name }, label = { Text(s.label) })
                }
                OutlinedTextField(value = label, onValueChange = { label = it.lowercase().take(16) },
                    label = { Text("Label (a-z, 0-9, _ -)") }, singleLine = true)
                err?.let { Text(it, color = Pal.warn, fontSize = 12.sp) }
                Text("Pictures follow the same rules as the board's web page: square frames side by side.",
                    color = Pal.dim, fontSize = 11.sp)
            }
        },
        confirmButton = {
            TextButton(onClick = { err = null; pick.launch("image/png") }, enabled = ok) { Text("Pick a PNG") }
        },
        dismissButton = {
            Row {
                TextButton(onClick = { done(sheet, label, null) }, enabled = ok) { Text("Copy the board's") }
                TextButton(onClick = dismiss) { Text("Cancel") }
            }
        },
    )
}
