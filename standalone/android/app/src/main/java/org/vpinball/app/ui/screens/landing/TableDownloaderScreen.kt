package org.vpinball.app.ui.screens.landing

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.grid.GridCells
import androidx.compose.foundation.lazy.grid.LazyVerticalGrid
import androidx.compose.foundation.lazy.grid.items
import androidx.compose.foundation.text.input.TextFieldLineLimits
import androidx.compose.foundation.text.input.rememberTextFieldState
import androidx.compose.foundation.text.input.setTextAndPlaceCursorAtEnd
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import java.util.Locale
import org.vpinball.app.TableManager
import org.vpinball.app.download.ArchiveTableEntry
import org.vpinball.app.download.DownloadProgress
import org.vpinball.app.download.DownloadState
import org.vpinball.app.download.QueuedTable
import org.vpinball.app.download.TableDownloadQueue
import org.vpinball.app.ui.theme.VPinballTheme

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun TableDownloaderScreen(onClose: () -> Unit) {
    BackHandler(onBack = onClose)
    LaunchedEffect(Unit) { TableDownloadQueue.loadIndex() }
    val source by TableDownloadQueue.source.collectAsState()
    var isEditingSource by remember { mutableStateOf(false) }
    val entries by TableDownloadQueue.entries.collectAsState()
    val isLoading by TableDownloadQueue.isLoading.collectAsState()
    val status by TableDownloadQueue.status.collectAsState()
    val progress by TableDownloadQueue.progress.collectAsState()
    val queue by TableDownloadQueue.queue.collectAsState()
    val tables by TableManager.getInstance().tables.collectAsState()

    val queued = remember(queue) { queue.associateBy { it.entry.name } }
    val waiting = remember(queue) { queue.filter { it.state == DownloadState.WAITING } }
    val waitingPositions = remember(waiting) { waiting.withIndex().associate { (i, item) -> item.entry.name to i + 1 } }
    val installed = remember(tables) { tables.map { it.name }.toSet() }

    // Kept while the downloader is closed
    var filter by downloaderFilter
    val focusManager = LocalFocusManager.current
    val searchState = rememberTextFieldState(filter.query)
    var searchIsFocused by remember { mutableStateOf(false) }
    var showKeyboard by remember { mutableStateOf(false) }
    LaunchedEffect(searchState.text) { filter = filter.copy(query = searchState.text.toString()) }
    fun searchableName(entry: ArchiveTableEntry) = entry.name + " " + entry.importedName // The file name often tells more, like being made for VR
    val availableTags = remember(entries) { TableFilter.availableTags(entries.map { searchableName(it) }) }
    val filteredEntries = remember(entries, filter) { filter.apply(entries) { searchableName(it) } }

    val isDownloading = queue.any { it.state == DownloadState.DOWNLOADING }
    val isImporting = queue.any { it.state == DownloadState.IMPORTING }

    VPinballTheme {
        Scaffold(
            topBar = {
                TopAppBar(
                    title = { Text("Table Downloader") },
                    navigationIcon = { IconButton(onClick = onClose) { Text("X") } },
                )
            }
        ) { padding ->
            val currentSource = source
            if (currentSource == null || isEditingSource) {
                SourceEditor(
                    currentLink = currentSource?.link.orEmpty(),
                    onCancel = if (currentSource != null) ({ isEditingSource = false }) else null,
                    onAccepted = { isEditingSource = false },
                    modifier = Modifier.fillMaxSize().padding(padding),
                )
                return@Scaffold
            }
            Box(modifier = Modifier.fillMaxSize().padding(padding)) {
                Column(modifier = Modifier.fillMaxSize().padding(16.dp)) {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Text(currentSource.title, style = MaterialTheme.typography.titleMedium, maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.weight(1f))
                        TextButton(onClick = { isEditingSource = true }, enabled = !isDownloading && !isImporting) { Text("Change link") }
                    }
                    Spacer(Modifier.height(8.dp))
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        if (isLoading) {
                            CircularProgressIndicator(modifier = Modifier.size(20.dp), strokeWidth = 2.dp)
                            Spacer(Modifier.width(12.dp))
                        }
                        Text(status, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f))
                        if (isDownloading) {
                            TextButton(onClick = { TableDownloadQueue.cancelCurrent() }) { Text("Cancel") }
                        }
                    }
                    if (isDownloading || isImporting) {
                        Spacer(Modifier.height(8.dp))
                        val p = progress
                        if (p != null) {
                            LinearProgressIndicator(progress = { p.fraction }, modifier = Modifier.fillMaxWidth())
                            Spacer(Modifier.height(4.dp))
                            Text(progressText(p), style = MaterialTheme.typography.labelSmall)
                        } else {
                            LinearProgressIndicator(modifier = Modifier.fillMaxWidth())
                        }
                    }
                    if (waiting.isNotEmpty()) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            val size = waiting.sumOf { it.entry.totalSize }
                            Text(
                                "${waiting.size} waiting (${sizeText(size)}). You can close this screen or play meanwhile.",
                                style = MaterialTheme.typography.bodySmall,
                                modifier = Modifier.weight(1f),
                            )
                            TextButton(onClick = { TableDownloadQueue.clearWaiting() }) { Text("Clear waiting") }
                        }
                    }
                    if (entries.isNotEmpty()) {
                        Spacer(Modifier.height(8.dp))
                        WithVrKeyboard {
                            LandingScreenSearchBar(
                                searchTextFieldState = searchState,
                                searchText = filter.query,
                                searchBarHeight = 58.dp,
                                searchBarOpacity = 1f,
                                isSearching = searchIsFocused || showKeyboard || filter.query.isNotEmpty(),
                                focusManager = focusManager,
                                onFocusChanged = {
                                    searchIsFocused = it
                                    if (it && useVrKeyboard) showKeyboard = true
                                },
                                onCancel = { showKeyboard = false },
                            )
                        }
                        TableFilterChips(available = availableTags, selected = filter.tags, onToggle = { filter = filter.toggle(it) })
                        if (filter.isActive) Text("${filteredEntries.size} of ${entries.size} tables", style = MaterialTheme.typography.bodySmall)
                    }
                    Spacer(Modifier.height(8.dp))
                    LazyVerticalGrid(columns = GridCells.Adaptive(minSize = 220.dp)) {
                        items(filteredEntries, key = { it.name }) { entry ->
                            TableCard(
                                entry = entry,
                                item = queued[entry.name],
                                waitingPosition = waitingPositions[entry.name],
                                isInstalled = entry.importedName in installed,
                            )
                        }
                    }
                }
                if (showKeyboard) {
                    VrKeyboard(
                        state = searchState,
                        onDone = {
                            showKeyboard = false
                            focusManager.clearFocus()
                        },
                        modifier = Modifier.align(Alignment.BottomCenter),
                    )
                }
            }
        }
    }
}

/** Asks for the link to download tables from. */
@Composable
private fun SourceEditor(currentLink: String, onCancel: (() -> Unit)?, onAccepted: () -> Unit, modifier: Modifier = Modifier) {
    val state = rememberTextFieldState(currentLink)
    val clipboard = LocalClipboardManager.current
    val focusRequester = remember { FocusRequester() }
    var error by remember { mutableStateOf("") }
    LaunchedEffect(state.text) { error = "" }
    fun accept() {
        if (TableDownloadQueue.setSource(state.text.toString())) onAccepted()
        else error = "This link is not supported. It must be an Internet Archive item, or an https link to an .xml list of files."
    }
    Box(modifier = modifier) {
        Column(modifier = Modifier.fillMaxSize().padding(16.dp)) {
            Text("Where should tables be downloaded from?", style = MaterialTheme.typography.titleMedium)
            Spacer(Modifier.height(8.dp))
            Text(
                "Enter the link or the name of an Internet Archive item, or the link of your own list of tables. You can copy it in the browser of the headset, " +
                    "then paste it here. Only use tables and ROMs that you have the right to use. You can also add your own files with Import from Files.",
                style = MaterialTheme.typography.bodyMedium,
            )
            Spacer(Modifier.height(12.dp))
            WithVrKeyboard { OutlinedTextField(state = state, lineLimits = TextFieldLineLimits.SingleLine, modifier = Modifier.fillMaxWidth().focusRequester(focusRequester)) }
            LaunchedEffect(Unit) { focusRequester.requestFocus() } // Shows the cursor
            if (error.isNotEmpty()) Text(error, color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall)
            Spacer(Modifier.height(8.dp))
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Button(onClick = { accept() }, enabled = state.text.isNotBlank()) { Text("Use this link") }
                OutlinedButton(onClick = { clipboard.getText()?.text?.let { state.setTextAndPlaceCursorAtEnd(it.trim()) } }) { Text("Paste") }
                if (onCancel != null) TextButton(onClick = onCancel) { Text("Cancel") }
            }
        }
        if (useVrKeyboard) VrKeyboard(state = state, onDone = { accept() }, modifier = Modifier.align(Alignment.BottomCenter), forLinks = true)
    }
}

private val downloaderFilter = mutableStateOf(TableFilter())

@Composable
private fun TableCard(entry: ArchiveTableEntry, item: QueuedTable?, waitingPosition: Int?, isInstalled: Boolean) {
    val isBusy = item?.state == DownloadState.DOWNLOADING || item?.state == DownloadState.IMPORTING
    val isWaiting = item?.state == DownloadState.WAITING
    val colors =
        when {
            isBusy -> CardDefaults.cardColors(containerColor = MaterialTheme.colorScheme.primaryContainer, contentColor = MaterialTheme.colorScheme.onPrimaryContainer)
            isWaiting -> CardDefaults.cardColors(containerColor = MaterialTheme.colorScheme.secondaryContainer, contentColor = MaterialTheme.colorScheme.onSecondaryContainer)
            isInstalled -> CardDefaults.cardColors(containerColor = Color(0xFF1E4D2B), contentColor = Color(0xFFD7F5DD)) // Green
            else -> CardDefaults.cardColors()
        }
    Card(modifier = Modifier.padding(4.dp), colors = colors, onClick = { if (!isBusy && (!isInstalled || isWaiting)) TableDownloadQueue.toggle(entry) }) {
        Column(Modifier.padding(12.dp)) {
            Text(entry.name, maxLines = 2, overflow = TextOverflow.Ellipsis, minLines = 2)
            Spacer(Modifier.height(4.dp))
            val size = sizeText(entry.totalSize) + if (entry.b2sPath != null) " + backglass" else ""
            val label =
                when {
                    item?.state == DownloadState.DOWNLOADING -> "Downloading  $size"
                    item?.state == DownloadState.IMPORTING -> "Adding the table..."
                    isWaiting -> "Waiting (#$waitingPosition), select to remove"
                    isInstalled -> "\u2713 Installed"
                    item?.state == DownloadState.FAILED -> "Failed: ${item.message}. Select to try again"
                    else -> "Download  $size"
                }
            Text(label, style = MaterialTheme.typography.labelSmall, maxLines = 2, overflow = TextOverflow.Ellipsis)
        }
    }
}

private fun sizeText(bytes: Long): String {
    val mb = bytes.toDouble() / (1024 * 1024)
    return if (mb >= 1000) String.format(Locale.US, "%.1f GB", mb / 1024) else "${mb.toLong().coerceAtLeast(1)} MB"
}

private fun progressText(p: DownloadProgress): String {
    val text = "${sizeText(p.receivedBytes)} of ${sizeText(p.totalBytes)}"
    if (p.bytesPerSecond <= 0) return text
    val seconds = ((p.totalBytes - p.receivedBytes).coerceAtLeast(0) / p.bytesPerSecond)
    val left = if (seconds >= 60) "${(seconds + 30) / 60} min left" else "$seconds s left"
    return text + String.format(Locale.US, ", %.1f MB/s, ", p.bytesPerSecond.toDouble() / (1024 * 1024)) + left
}
