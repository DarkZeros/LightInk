package com.lightink.companion.ui

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.gestures.detectTapGestures
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.drawText
import androidx.compose.ui.text.rememberTextMeasurer
import androidx.compose.ui.unit.dp
import com.lightink.companion.Protocol
import com.lightink.companion.WatchState
import java.time.Instant
import java.time.ZoneId
import java.time.format.DateTimeFormatter
import kotlin.math.roundToInt

/** The watch's battery graph: a reading a day, the average use and the time left. */
@Composable
internal fun BatteryCard(state: WatchState) {
    val history = state.batteryHistory
    // A reading picked with the finger, until the next sync
    var picked by remember(history) { mutableStateOf<Int?>(null) }
    Card(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text("Battery", style = MaterialTheme.typography.titleMedium)
            Text(summary(state), style = MaterialTheme.typography.bodyMedium)
            if (history.permille.isEmpty()) {
                Text(
                    "The watch keeps a reading a day. They show here after it has synced some.",
                    style = MaterialTheme.typography.bodySmall,
                )
            } else {
                BatteryGraph(history, picked, onPick = { picked = it })
                Text(
                    picked?.let { "${day(history, it)}: ${percent(history.permille[it])}" }
                        ?: "One reading a day. Touch the graph to read one.",
                    style = MaterialTheme.typography.bodySmall,
                )
            }
        }
    }
}

private fun percent(permille: Int) = "%.1f %%".format(permille / 10f)

private fun summary(state: WatchState): String {
    val now = "${percent(state.batteryPermille)} at the last sync"
    val perDay = state.batteryHistory.perDay() ?: return now
    val average = "average %+.2f %% a day".format(perDay / 10)
    if (perDay >= 0) return "$now, $average"
    val left = state.batteryPermille / -perDay
    return "$now, $average, about ${if (left < 10) "%.1f".format(left) else "%.0f".format(left)} days left"
}

private fun day(history: Protocol.BatteryHistory, i: Int): String =
    Instant.ofEpochSecond(history.time(i)).atZone(ZoneId.systemDefault())
        .format(DateTimeFormatter.ofPattern("d MMM"))

@Composable
private fun BatteryGraph(history: Protocol.BatteryHistory, picked: Int?, onPick: (Int) -> Unit) {
    val readings = history.permille
    val line = MaterialTheme.colorScheme.primary
    val grid = MaterialTheme.colorScheme.outlineVariant
    val surface = CardDefaults.cardColors().containerColor
    val label = MaterialTheme.typography.labelSmall.copy(color = MaterialTheme.colorScheme.onSurfaceVariant)
    val measurer = rememberTextMeasurer()
    // As on the watch: at least a week wide
    val span = (readings.size - 1).coerceAtLeast(7)
    val description = "Battery graph, ${readings.size} daily readings, " +
        "from ${percent(readings.first())} on ${day(history, 0)} " +
        "to ${percent(readings.last())} on ${day(history, readings.lastIndex)}"
    val leftPad = 36.dp
    val rightPad = 8.dp

    Canvas(
        Modifier
            .fillMaxWidth()
            .height(180.dp)
            .semantics { contentDescription = description }
            .pointerInput(readings) {
                detectTapGestures { onPick(indexAt(it.x, leftPad.toPx(), size.width - rightPad.toPx(), span, readings.lastIndex)) }
            }
            // Sideways: up and down still scrolls the page
            .pointerInput(readings) {
                detectHorizontalDragGestures { change, _ ->
                    change.consume()
                    onPick(indexAt(change.position.x, leftPad.toPx(), size.width - rightPad.toPx(), span, readings.lastIndex))
                }
            },
    ) {
        val left = leftPad.toPx()
        val right = size.width - rightPad.toPx()
        val top = 8.dp.toPx()
        val bottom = size.height - 24.dp.toPx()
        fun at(i: Int) = Offset(
            left + (right - left) * i / span,
            bottom - (bottom - top) * readings[i].coerceIn(0, 1000) / 1000,
        )

        for (p in listOf(0, 50, 100)) {
            val y = bottom - (bottom - top) * p / 100
            drawLine(grid, Offset(left, y), Offset(right, y), 1.dp.toPx())
            val text = measurer.measure("$p%", label)
            drawText(text, topLeft = Offset(left - 6.dp.toPx() - text.size.width, y - text.size.height / 2))
        }
        // The first day and the last, when they don't run into each other
        val first = measurer.measure(day(history, 0), label)
        val labelY = bottom + 6.dp.toPx()
        drawText(first, topLeft = Offset(left, labelY))
        if (readings.size > 1) {
            val last = measurer.measure(day(history, readings.lastIndex), label)
            val x = (at(readings.lastIndex).x - last.size.width / 2).coerceAtMost(size.width - last.size.width)
            if (x > left + first.size.width + 8.dp.toPx()) drawText(last, topLeft = Offset(x, labelY))
        }

        val path = Path()
        readings.indices.forEach { i -> at(i).let { if (i == 0) path.moveTo(it.x, it.y) else path.lineTo(it.x, it.y) } }
        drawPath(path, line, style = Stroke(2.dp.toPx(), cap = StrokeCap.Round, join = StrokeJoin.Round))

        // A dot on the newest reading or on the picked one
        val marked = at((picked ?: readings.lastIndex).coerceAtMost(readings.lastIndex))
        if (picked != null) drawLine(grid, Offset(marked.x, top), Offset(marked.x, bottom), 1.dp.toPx())
        drawCircle(surface, 6.dp.toPx(), marked)
        drawCircle(line, 4.dp.toPx(), marked)
    }
}

private fun indexAt(x: Float, left: Float, right: Float, span: Int, last: Int) =
    ((x - left) / (right - left) * span).roundToInt().coerceIn(0, last)
