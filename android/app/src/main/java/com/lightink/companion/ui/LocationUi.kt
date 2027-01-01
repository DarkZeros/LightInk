package com.lightink.companion.ui

import android.os.CancellationSignal
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.ListItem
import androidx.compose.material3.ListItemDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import com.lightink.companion.Location
import com.lightink.companion.PhoneLocation
import com.lightink.companion.Protocol
import com.lightink.companion.WatchState
import com.lightink.companion.WatchStore

/** The watch's location: who set it, a button to take the phone's, an editor when tapped. */
@Composable
internal fun LocationRow(state: WatchState, setting: Protocol.Setting) {
    val context = LocalContext.current
    val location = state.location()
    var editing by remember { mutableStateOf(false) }
    var searching by remember { mutableStateOf(false) }
    var problem by remember { mutableStateOf<String?>(null) }
    val cancel = remember { CancellationSignal() }
    DisposableEffect(Unit) { onDispose { cancel.cancel() } }

    fun take() {
        searching = true
        problem = null
        PhoneLocation.get(context, cancel) { found, error ->
            searching = false
            problem = error
            if (found != null) WatchStore.setLocation(found)
        }
    }
    val ask = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        if (granted) take() else problem = "The app isn't allowed to see the phone's location"
    }

    ListItem(
        modifier = Modifier.clickable { editing = true },
        headlineContent = { Text(setting.name) },
        supportingContent = {
            Column {
                Text(location?.source?.label ?: "Not known yet")
                if (state.pendingLocation != null)
                    Text("Waiting for the watch", color = MaterialTheme.colorScheme.primary)
                problem?.let { Text(it, color = MaterialTheme.colorScheme.error) }
                TextButton(
                    onClick = { if (PhoneLocation.allowed(context)) take() else ask.launch(PhoneLocation.PERMISSION) },
                    enabled = !searching,
                    contentPadding = PaddingValues(0.dp),
                ) { Text(if (searching) "Looking for the phone…" else "Use the phone's") }
            }
        },
        colors = ListItemDefaults.colors(containerColor = CardDefaults.cardColors().containerColor),
        trailingContent = {
            TextButton(onClick = { editing = true }) {
                Text(
                    if (location == null || location.source == Location.Source.NONE) "Set" else location.text,
                    style = MaterialTheme.typography.bodyLarge,
                )
            }
        },
    )
    if (editing) {
        LocationDialog(location, onDismiss = { editing = false }, onSave = {
            editing = false
            problem = null
            WatchStore.setLocation(it)
        })
    }
}

@Composable
private fun LocationDialog(location: Location?, onDismiss: () -> Unit, onSave: (Location) -> Unit) {
    val known = location?.takeIf { it.source != Location.Source.NONE }
    var latText by remember { mutableStateOf(known?.let { Location.degrees(it.lat) } ?: "") }
    var lonText by remember { mutableStateOf(known?.let { Location.degrees(it.lon) } ?: "") }
    val lat = Location.parse(latText, 90)
    val lon = Location.parse(lonText, 180)
    // Both at once, pasted from a map into either field
    fun typed(text: String, set: (String) -> Unit) {
        val pair = Location.splitPair(text)
        if (pair == null) set(text) else {
            latText = pair.first
            lonText = pair.second
        }
    }
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text("Location") },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Text("In degrees, negative to the south and to the west. You can paste both from a map.")
                // The normal keyboard: many number pads have no minus sign
                OutlinedTextField(
                    value = latText,
                    onValueChange = { t -> typed(t) { latText = it } },
                    label = { Text("Latitude") },
                    isError = latText.isNotBlank() && lat == null,
                    supportingText = { Text("−90 to 90") },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth(),
                )
                OutlinedTextField(
                    value = lonText,
                    onValueChange = { t -> typed(t) { lonText = it } },
                    label = { Text("Longitude") },
                    isError = lonText.isNotBlank() && lon == null,
                    supportingText = { Text("−180 to 180") },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth(),
                )
            }
        },
        confirmButton = {
            TextButton(
                enabled = lat != null && lon != null,
                onClick = { if (lat != null && lon != null) onSave(Location.of(lat, lon)) },
            ) { Text("Save") }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text("Cancel") } },
    )
}
