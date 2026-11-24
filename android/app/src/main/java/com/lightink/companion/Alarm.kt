package com.lightink.companion

import java.time.Instant
import java.time.LocalDate
import java.time.LocalDateTime
import java.time.LocalTime
import java.time.ZoneId

/**
 * One alarm slot of the watch: the bytes of firmware/main/alarm.h, see
 * docs/ble_protocol.md. Times are whole minutes.
 */
data class Alarm(
    val enabled: Boolean,
    val mode: Mode,
    val sound: Int, // Option index of the setting, 0 is off
    val vibrate: Boolean,
    val ring: Ring,
    val hour: Int, // Local time, or the duration of a timer
    val minute: Int,
    val days: Int, // Weekly: one bit per day, bit 0 is Sunday
    val date: LocalDate, // Single
    val start: Long, // Timer: UTC minute it was switched on at
) {
    enum class Mode(val label: String) {
        SINGLE("Once"), WEEKLY("Weekly"), TIMER("Timer"), REPEAT("Repeat")
    }

    enum class Ring(val label: String) {
        S10("10 s"), S30("30 s"), MIN1("1 min"), MIN5("5 min")
    }

    val isTimer get() = mode == Mode.TIMER || mode == Mode.REPEAT
    val duration get() = hour * 60 + minute

    /** The next time it rings after [now] (UTC minute), null if it won't. */
    fun next(now: Long, zone: ZoneId = ZoneId.systemDefault()): Long? {
        if (!enabled) return null
        if (isTimer) {
            if (duration == 0) return null
            if (now < start) return start + duration
            val count = (now - start) / duration + 1
            return if (mode == Mode.TIMER && count > 1) null else start + count * duration
        }
        val time = LocalTime.of(hour, minute)
        val today = Instant.ofEpochSecond(now * 60).atZone(zone).toLocalDate()
        val dates = if (mode == Mode.SINGLE) listOf(date)
        else (0L..7L).map { today.plusDays(it) }.filter { onDay(it) }
        return dates.map { LocalDateTime.of(it, time).atZone(zone).toEpochSecond() / 60 }
            .firstOrNull { it > now }
    }

    private fun onDay(date: LocalDate) = days shr (date.dayOfWeek.value % 7) and 1 != 0

    /** Switched on: a timer counts from now, a date that passed moves to the next one. */
    fun switchedOn(now: Long = currentMinute(), zone: ZoneId = ZoneId.systemDefault()): Alarm {
        val on = copy(enabled = true, start = if (isTimer) now else start)
        if (mode != Mode.SINGLE || on.next(now, zone) != null) return on
        val today = Instant.ofEpochSecond(now * 60).atZone(zone).toLocalDate()
        val moved = on.copy(date = today)
        return if (moved.next(now, zone) != null) moved else on.copy(date = today.plusDays(1))
    }

    fun encode(): ByteArray {
        fun bit(b: Boolean) = if (b) 1 else 0
        val fields = intArrayOf(
            bit(enabled), mode.ordinal, sound, bit(vibrate), ring.ordinal, hour, minute, days,
            date.dayOfMonth, date.monthValue, date.year - 1970, 0,
        )
        return ByteArray(SIZE) {
            if (it < fields.size) fields[it].toByte() else (start shr (8 * (it - fields.size))).toByte()
        }
    }

    companion object {
        const val SIZE = 16

        /** To the nearest minute, as the watch rounds the start of a timer. */
        fun currentMinute() = (System.currentTimeMillis() + 30_000) / 60_000

        /** Null if the bytes aren't an alarm. */
        fun decode(data: ByteArray): Alarm? {
            if (data.size != SIZE) return null
            val b = IntArray(SIZE) { data[it].toInt() and 0xFF }
            val mode = Mode.entries.getOrNull(b[1]) ?: return null
            val ring = Ring.entries.getOrNull(b[4]) ?: return null
            if (b[5] > 23 || b[6] > 59) return null
            val date = runCatching { LocalDate.of(1970 + b[10], b[9], b[8]) }.getOrNull() ?: return null
            val start = (0..3).fold(0L) { acc, i -> acc or (b[12 + i].toLong() shl (8 * i)) }
            return Alarm(b[0] != 0, mode, b[2], b[3] != 0, ring, b[5], b[6], b[7], date, start)
        }
    }
}
