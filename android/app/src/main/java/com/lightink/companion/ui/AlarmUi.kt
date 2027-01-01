package com.lightink.companion.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.DatePicker
import androidx.compose.material3.DatePickerDialog
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.ListItem
import androidx.compose.material3.ListItemDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TimeInput
import androidx.compose.material3.rememberDatePickerState
import androidx.compose.material3.rememberTimePickerState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.lightink.companion.Alarm
import com.lightink.companion.AlarmWarning
import com.lightink.companion.Protocol
import com.lightink.companion.WatchState
import com.lightink.companion.WatchStore
import com.lightink.companion.alarmWarning
import kotlinx.coroutines.delay
import java.time.DayOfWeek
import java.time.Instant
import java.time.LocalDate
import java.time.ZoneId
import java.time.ZoneOffset
import java.time.format.DateTimeFormatter
import java.time.format.FormatStyle
import java.time.format.TextStyle
import java.util.Locale

/** An alarm slot: what it is set to, a switch, and the editor when tapped. */
@Composable
internal fun AlarmRow(state: WatchState, setting: Protocol.Setting) {
    val alarm = state.alarm(setting.id)
    var editing by remember { mutableStateOf(false) }
    // A timer that ran out shows as off, the watch says so at its next sync
    var now by remember { mutableLongStateOf(Alarm.currentMinute()) }
    LaunchedEffect(Unit) {
        while (true) {
            delay(10_000)
            now = Alarm.currentMinute()
        }
    }
    val next = alarm?.next(now)

    ListItem(
        modifier = Modifier.clickable(enabled = alarm != null) { editing = true },
        headlineContent = {
            Text(alarm?.let(::title) ?: setting.name, style = MaterialTheme.typography.titleLarge)
        },
        supportingContent = {
            Column {
                if (alarm == null) {
                    Text("Not known yet")
                } else {
                    Text("${setting.name}: ${whenText(alarm)}")
                    Text(alertText(alarm, setting))
                    if (next != null) Text("Next ${minuteText(next)}")
                }
                if (setting.id in state.pendingAlarms) {
                    Text("Waiting for the watch", color = MaterialTheme.colorScheme.primary)
                    alarm?.let { state.alarmWarning(setting.id, it, now) }?.let { Warning(it) }
                }
            }
        },
        colors = ListItemDefaults.colors(containerColor = CardDefaults.cardColors().containerColor),
        trailingContent = {
            Switch(
                checked = next != null,
                enabled = alarm != null,
                onCheckedChange = { on ->
                    if (alarm != null)
                        WatchStore.setAlarm(setting, if (on) alarm.switchedOn() else alarm.copy(enabled = false))
                },
            )
        },
    )
    if (editing && alarm != null) {
        AlarmDialog(state, setting, alarm, onDismiss = { editing = false }, onSave = {
            editing = false
            WatchStore.setAlarm(setting, it)
        })
    }
}

/** The change reaches the watch too late. */
@Composable
private fun Warning(warning: AlarmWarning) {
    Text(
        "⚠ " + warningText(warning),
        color = MaterialTheme.colorScheme.error,
        style = MaterialTheme.typography.bodySmall,
    )
}

private fun warningText(w: AlarmWarning): String {
    val sync = if (w.sync != null) "The watch syncs next around ${minuteText(w.sync)}."
    else "The watch doesn't sync by itself now (Auto sync off, or low battery)."
    val effect = when {
        w.rings == null -> "Until then it won't ring at ${minuteText(w.misses!!)}."
        w.misses == null -> "Until then it still rings at ${minuteText(w.rings)}, as set before."
        w.rings == w.misses -> "Until then it rings at ${minuteText(w.rings)} as set before, without this change."
        else -> "Until then it still rings at ${minuteText(w.rings)}, as set before, and not at ${minuteText(w.misses)}."
    }
    return "$sync $effect To change it now, use Bluetooth › Sync now on the watch."
}

private fun timeText(a: Alarm) = "%02d:%02d".format(a.hour, a.minute)

private fun title(a: Alarm): String = when (a.mode) {
    Alarm.Mode.TIMER -> "Timer ${timeText(a)}"
    Alarm.Mode.REPEAT -> "Every ${timeText(a)}"
    else -> timeText(a)
}

// Monday first
private val kWeek = DayOfWeek.entries
private fun bit(day: DayOfWeek) = 1 shl (day.value % 7)

private fun whenText(a: Alarm): String = when (a.mode) {
    Alarm.Mode.SINGLE -> dateText(a.date)
    Alarm.Mode.WEEKLY -> when (a.days) {
        0 -> "no day"
        0x7F -> "every day"
        else -> kWeek.filter { a.days and bit(it) != 0 }
            .joinToString(" ") { it.getDisplayName(TextStyle.SHORT, Locale.getDefault()) }
    }
    Alarm.Mode.TIMER -> "once"
    Alarm.Mode.REPEAT -> "until switched off"
}

private fun soundName(setting: Protocol.Setting, sound: Int) =
    setting.options.getOrElse(sound) { sound.toString() }

private fun alertText(a: Alarm, setting: Protocol.Setting): String {
    val parts = buildList {
        if (a.sound != 0) add(soundName(setting, a.sound))
        if (a.vibrate) add("vibration")
        if (isEmpty()) add("silent") else add(a.ring.label)
    }
    return parts.joinToString(", ").replaceFirstChar(Char::uppercase)
}

private fun dateText(date: LocalDate) =
    date.format(DateTimeFormatter.ofLocalizedDate(FormatStyle.MEDIUM))

private fun minuteText(minute: Long): String {
    val t = Instant.ofEpochSecond(minute * 60).atZone(ZoneId.systemDefault())
    val time = t.format(DateTimeFormatter.ofPattern("HH:mm"))
    return if (t.toLocalDate() == LocalDate.now()) time else "${dateText(t.toLocalDate())} $time"
}

/** Edits a copy, so the watch never picks up an alarm that is half changed. */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun AlarmDialog(
    state: WatchState,
    setting: Protocol.Setting,
    alarm: Alarm,
    onDismiss: () -> Unit,
    onSave: (Alarm) -> Unit,
) {
    var edited by remember { mutableStateOf(alarm) }
    var pickTime by remember { mutableStateOf(false) }
    var pickDate by remember { mutableStateOf(false) }
    // As it would be saved: a date that passed is already the next one
    val saved = edited.switchedOn()
    val possible = saved.next(Alarm.currentMinute()) != null

    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(setting.name) },
        text = {
            Column(Modifier.verticalScroll(rememberScrollState()), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Field("Type") {
                    Picker(edited.mode.label, Alarm.Mode.entries.map { it.label }) {
                        edited = edited.copy(mode = Alarm.Mode.entries[it])
                    }
                }
                TextButton(onClick = { pickTime = true }, Modifier.fillMaxWidth()) {
                    Text(timeText(edited), style = MaterialTheme.typography.displayMedium)
                }
                when (edited.mode) {
                    Alarm.Mode.SINGLE -> Field("Date") {
                        TextButton(onClick = { pickDate = true }) { Text(dateText(saved.date)) }
                    }
                    Alarm.Mode.WEEKLY -> Days(edited.days) { edited = edited.copy(days = it) }
                    else -> Text(
                        "Hours and minutes, counted from the moment you save. The watch gets it at its next sync.",
                        style = MaterialTheme.typography.bodySmall,
                    )
                }
                if (!possible) {
                    Text(
                        if (edited.isTimer) "Set a time over 00:00" else "Pick at least one day",
                        color = MaterialTheme.colorScheme.error,
                        style = MaterialTheme.typography.bodySmall,
                    )
                }
                if (possible) state.alarmWarning(setting.id, saved, Alarm.currentMinute())?.let { Warning(it) }
                Field("Sound") {
                    Picker(soundName(setting, edited.sound), setting.options) { edited = edited.copy(sound = it) }
                }
                Field("Vibration") {
                    Switch(checked = edited.vibrate, onCheckedChange = { edited = edited.copy(vibrate = it) })
                }
                Field("Rings for") {
                    Picker(edited.ring.label, Alarm.Ring.entries.map { it.label }) {
                        edited = edited.copy(ring = Alarm.Ring.entries[it])
                    }
                }
            }
        },
        confirmButton = {
            // Again, a timer counts from now
            TextButton(onClick = { onSave(edited.switchedOn()) }, enabled = possible) { Text("Save") }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Cancel") } },
    )

    if (pickTime) {
        // Of its own: the keyboard would cover the rest of the alarm
        val time = rememberTimePickerState(edited.hour, edited.minute, is24Hour = true)
        AlertDialog(
            onDismissRequest = { pickTime = false },
            title = { Text(if (edited.isTimer) "Hours and minutes" else "Time") },
            text = { TimeInput(time) },
            confirmButton = {
                TextButton(onClick = {
                    pickTime = false
                    edited = edited.copy(hour = time.hour, minute = time.minute)
                }) { Text("OK") }
            },
            dismissButton = { TextButton(onClick = { pickTime = false }) { Text("Cancel") } },
        )
    }
    if (pickDate) {
        // The picker counts in UTC days
        val date = rememberDatePickerState(
            saved.date.atStartOfDay(ZoneOffset.UTC).toInstant().toEpochMilli(),
            yearRange = 2024..2099, // As the watch
        )
        DatePickerDialog(
            onDismissRequest = { pickDate = false },
            confirmButton = {
                TextButton(onClick = {
                    pickDate = false
                    date.selectedDateMillis?.let {
                        edited = edited.copy(date = Instant.ofEpochMilli(it).atZone(ZoneOffset.UTC).toLocalDate())
                    }
                }) { Text("OK") }
            },
            dismissButton = { TextButton(onClick = { pickDate = false }) { Text("Cancel") } },
        ) { DatePicker(date) }
    }
}

@Composable
private fun Field(name: String, content: @Composable () -> Unit) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Text(name, Modifier.weight(1f), style = MaterialTheme.typography.bodyLarge)
        content()
    }
}

@Composable
private fun Picker(text: String, options: List<String>, onPick: (Int) -> Unit) {
    var open by remember { mutableStateOf(false) }
    Box {
        TextButton(onClick = { open = true }) { Text("$text  ▾") }
        DropdownMenu(expanded = open, onDismissRequest = { open = false }) {
            options.forEachIndexed { i, label ->
                DropdownMenuItem(text = { Text(label) }, onClick = {
                    open = false
                    onPick(i)
                })
            }
        }
    }
}

@Composable
private fun Days(days: Int, onChange: (Int) -> Unit) {
    Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(4.dp)) {
        for (day in kWeek) {
            val on = days and bit(day) != 0
            Surface(
                onClick = { onChange(days xor bit(day)) },
                shape = CircleShape,
                color = if (on) MaterialTheme.colorScheme.primary else MaterialTheme.colorScheme.surfaceVariant,
                modifier = Modifier.weight(1f).aspectRatio(1f),
            ) {
                Box(contentAlignment = Alignment.Center) {
                    Text(day.getDisplayName(TextStyle.NARROW, Locale.getDefault()))
                }
            }
        }
    }
}
