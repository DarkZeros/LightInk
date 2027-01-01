package com.lightink.companion

import android.Manifest
import android.annotation.SuppressLint
import android.content.Context
import android.content.pm.PackageManager
import android.location.LocationManager
import android.os.Build
import android.os.CancellationSignal
import androidx.core.content.ContextCompat
import androidx.core.location.LocationManagerCompat
import java.util.Locale
import kotlin.math.roundToInt

/**
 * Where the watch is, for its sunrise and sunset: the bytes of firmware/main/location.h,
 * see docs/ble_protocol.md.
 */
data class Location(
    val lat: Int, // In 0.0001 degrees (11 m), as the watch keeps them
    val lon: Int,
    val source: Source = Source.APP,
) {
    /** Who set it on the watch. */
    enum class Source(val label: String) {
        NONE("Not set"),
        DEFAULT("The watch's default, not a real position"),
        WIFI("Guessed by the watch from its WiFi"),
        GPS("From the watch's GPS"),
        APP("Set in the app"),
    }

    val text get() = "${degrees(lat)}, ${degrees(lon)}"
    fun samePlace(other: Location?) = other != null && lat == other.lat && lon == other.lon

    fun encode(): ByteArray {
        val out = ByteArray(SIZE)
        for (i in 0..3) {
            out[i] = (lat shr (8 * i)).toByte()
            out[4 + i] = (lon shr (8 * i)).toByte()
        }
        out[8] = source.ordinal.toByte()
        return out
    }

    companion object {
        const val SIZE = 12

        fun decode(data: ByteArray): Location? {
            if (data.size != SIZE) return null
            fun i32(at: Int) = (0..3).fold(0) { v, i -> v or ((data[at + i].toInt() and 0xFF) shl (8 * i)) }
            val source = Source.entries.getOrNull(data[8].toInt()) ?: return null
            return Location(i32(0), i32(4), source)
        }

        /** Always with a '.', whatever the phone's language: it is typed back that way. */
        fun degrees(v: Int): String = "%.4f".format(Locale.ROOT, v / 10_000.0)

        fun of(lat: Double, lon: Double) =
            Location((lat * 10_000).roundToInt(), (lon * 10_000).roundToInt())

        /** Typed degrees, a decimal comma too. Null if it isn't a number up to [limit]. */
        fun parse(text: String, limit: Int): Double? = text.trim().replace(',', '.').replace('−', '-')
            .toDoubleOrNull()?.takeIf { it >= -limit && it <= limit }

        /** "51.4384, -0.5118" as maps copy it, null if it isn't two numbers. */
        fun splitPair(text: String): Pair<String, String>? =
            Regex("""\s*([-−]?\d+\.\d+)\s*,\s*([-−]?\d+\.\d+)\s*""").matchEntire(text)
                ?.destructured?.let { (lat, lon) -> lat to lon }
    }
}

/** The phone's own position, once, when the user asks. A rough one is enough for the sun. */
object PhoneLocation {
    const val PERMISSION = Manifest.permission.ACCESS_COARSE_LOCATION

    fun allowed(context: Context) =
        ContextCompat.checkSelfPermission(context, PERMISSION) == PackageManager.PERMISSION_GRANTED

    /** Calls back on the main thread with the position, or null and what to tell the user. */
    @SuppressLint("MissingPermission") // The caller checks allowed()
    fun get(context: Context, cancel: CancellationSignal, onResult: (Location?, String?) -> Unit) {
        val manager = context.getSystemService(LocationManager::class.java)
        if (!LocationManagerCompat.isLocationEnabled(manager)) {
            onResult(null, "Location is off on the phone")
            return
        }
        // Before Android 12 the GPS needs the precise permission
        val providers = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            listOf(LocationManager.FUSED_PROVIDER, LocationManager.NETWORK_PROVIDER, LocationManager.GPS_PROVIDER)
        } else listOf(LocationManager.NETWORK_PROVIDER)
        val provider = providers.firstOrNull { LocationManagerCompat.hasProvider(manager, it) && manager.isProviderEnabled(it) }
        if (provider == null) {
            onResult(null, "The phone has no location service")
            return
        }
        // Gives up by itself after 30 s, with null
        LocationManagerCompat.getCurrentLocation(
            manager, provider, cancel, ContextCompat.getMainExecutor(context),
        ) { found ->
            if (!cancel.isCanceled) {
                if (found != null) onResult(Location.of(found.latitude, found.longitude), null)
                else onResult(null, "The phone didn't find its location")
            }
        }
    }
}
