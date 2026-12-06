package dev.byteling.app

import dev.byteling.app.nativecore.Core
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL

/**
 * The pet's sky follows the real weather, like on the board: location from the pet's settings
 * (lat/lon) or roughly from the IP address, weather from Open-Meteo. No accounts or keys.
 */
object Weather {
    // the last report, also passed on to boards without their own internet
    @Volatile var lastCode = -1
    @Volatile var lastTemp = 0f
    @Volatile var lastDay = true
    @Volatile var lastPlace = ""

    private var lat = 0.0
    private var lon = 0.0
    private var place = ""

    private fun get(url: String): String? = runCatching {
        val c = URL(url).openConnection() as HttpURLConnection
        c.connectTimeout = 6000
        c.readTimeout = 8000
        try {
            if (c.responseCode != 200) null else c.inputStream.bufferedReader().readText()
        } finally {
            c.disconnect()
        }
    }.getOrNull()

    /** Returns true if the pet got fresh weather. */
    suspend fun refresh(): Boolean = withContext(Dispatchers.IO) {
        val s = runCatching { JSONObject(Core.command("settings")) }.getOrNull()
        val sLat = s?.optDouble("lat", 0.0) ?: 0.0
        val sLon = s?.optDouble("lon", 0.0) ?: 0.0
        if (sLat != 0.0 || sLon != 0.0) {
            lat = sLat; lon = sLon
        } else if (lat == 0.0 && lon == 0.0) {
            val j = get("http://ip-api.com/json/?fields=status,lat,lon,city")?.let { runCatching { JSONObject(it) }.getOrNull() }
            if (j != null && j.optString("status") == "success") {
                lat = j.optDouble("lat"); lon = j.optDouble("lon"); place = j.optString("city")
            }
        }
        if (lat == 0.0 && lon == 0.0) return@withContext false
        val url = "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f&current=temperature_2m,weather_code,is_day&timezone=auto"
            .format(java.util.Locale.US, lat, lon)
        val j = get(url)?.let { runCatching { JSONObject(it) }.getOrNull() } ?: return@withContext false
        val cur = j.optJSONObject("current") ?: return@withContext false
        lastCode = cur.optInt("weather_code", -1)
        lastTemp = cur.optDouble("temperature_2m", 0.0).toFloat()
        lastDay = cur.optInt("is_day", 1) != 0
        lastPlace = place
        Core.setWeather(lastCode, lastTemp, lastDay, place)
        true
    }
}
