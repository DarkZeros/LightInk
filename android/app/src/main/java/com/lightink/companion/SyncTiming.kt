package com.lightink.companion

/*
 * When the watch syncs next and what that means for a changed alarm. The watch decides
 * (Ble::due() and nextSyncIn() in firmware/main/ble.cpp), this follows its rules from the
 * last sync on. Times are UTC minutes, as in [Alarm].
 */

private const val HOUR = 60L
private const val DAY = 24 * HOUR
private const val MIN_BATTERY = 100 // 0.1 % units, below it the watch doesn't sync by itself

/** Minutes between the watch's own syncs, null when they are off. */
fun WatchState.syncEvery(): Long? {
    val option = settings.firstOrNull { it.id == Protocol.ID_AUTO_SYNC }
        ?.options?.getOrNull(values[Protocol.ID_AUTO_SYNC] ?: return null) ?: return null
    val (n, unit) = Regex("(\\d+)(min|h)").matchEntire(option)?.destructured ?: return null
    return n.toLong() * if (unit == "h") HOUR else 1
}

/** The watch's next own sync after [now], null if it won't do any. */
fun WatchState.nextSync(now: Long): Long? {
    val every = syncEvery() ?: return null
    if (lastSync == 0L || batteryPermille < MIN_BATTERY) return null
    val west = (values[Protocol.ID_TIME_ZONE] ?: 0).toLong()
    val nightMode = values[Protocol.ID_NIGHT] == 1

    // The hourly full wake comes on the watch's local hour
    fun hourFrom(t: Long) = Math.floorDiv(t + west + HOUR - 1, HOUR) * HOUR - west
    fun night(t: Long) = nightMode && Math.floorMod(t + west, DAY) < 7 * HOUR

    var t = lastSync / 60_000
    if (now > t) t += (now - t) / DAY * DAY // Whole days keep the rhythm
    while (t <= now) {
        // Under an hour it wakes for the sync, but at night it only has the hourly one.
        // A minute early is early enough
        t = if (every >= HOUR || night(t) || night(t + every)) hourFrom(t + every - 1) else t + every
    }
    return t
}

/** What the watch does wrong until it knows of a changed alarm. */
data class AlarmWarning(
    val sync: Long?, // The next one, null: only from the watch's menu
    val rings: Long?, // As it was before the change
    val misses: Long?, // As changed
)

/**
 * Whether the [changed] alarm of this slot comes too late to the watch: it still rings as
 * before, or doesn't ring as changed, at the latest in the minute of the next sync (the
 * watch rings its alarms before it syncs). Null when it arrives in time.
 */
fun WatchState.alarmWarning(id: Int, changed: Alarm, now: Long): AlarmWarning? {
    val known = alarms[id]
    if (known == changed) return null
    val sync = nextSync(now)
    fun early(alarm: Alarm?) = alarm?.next(now)?.takeIf { sync == null || it <= sync }
    val rings = early(known)
    val misses = early(changed)
    return if (rings == null && misses == null) null else AlarmWarning(sync, rings, misses)
}
