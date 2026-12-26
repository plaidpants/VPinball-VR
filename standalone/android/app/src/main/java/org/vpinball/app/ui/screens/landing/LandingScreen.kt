package org.vpinball.app.ui.screens.landing

import android.content.Intent
import android.content.res.Configuration
import android.net.Uri
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeContent
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.grid.LazyGridState
import androidx.compose.foundation.lazy.grid.rememberLazyGridState
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.text.input.clearText
import androidx.compose.foundation.text.input.rememberTextFieldState
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.TopAppBarDefaults
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.onSizeChanged
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.FileProvider
import androidx.core.net.toUri
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import dev.chrisbanes.haze.HazeState
import dev.chrisbanes.haze.haze
import java.io.File
import java.io.FileOutputStream
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import org.koin.androidx.compose.koinViewModel
import org.vpinball.app.Link
import org.vpinball.app.R
import org.vpinball.app.SAFFileSystem
import org.vpinball.app.Table
import org.vpinball.app.TableManager
import org.vpinball.app.TablePack
import org.vpinball.app.TableViewMode
import org.vpinball.app.VPinballModel
import org.vpinball.app.ui.screens.common.ProgressOverlay
import org.vpinball.app.ui.screens.settings.SettingsBottomSheet
import org.vpinball.app.ui.theme.DarkBlack
import org.vpinball.app.ui.theme.LightBlack
import org.vpinball.app.ui.theme.VPinballTheme
import org.vpinball.app.ui.theme.VpxDarkYellow
import org.vpinball.app.ui.theme.VpxRed
import org.vpinball.app.ui.util.koinActivityViewModel
import org.vpinball.app.util.FileUtils
import org.vpinball.app.util.hasScriptFile

@OptIn(ExperimentalMaterial3Api::class, ExperimentalFoundationApi::class)
@Composable
fun LandingScreen(
    onViewFile: (file: File) -> Unit,
    onOpenDownloader: () -> Unit = {},
    modifier: Modifier = Modifier,
    vpinballModel: VPinballModel = koinActivityViewModel(),
    viewModel: LandingScreenViewModel = koinViewModel(),
) {
    val context = LocalContext.current
    val focusManager = LocalFocusManager.current
    LaunchedEffect(Unit) { viewModel.initialize(vpinballModel) }

    val errorMessage by viewModel.errorMessage.collectAsStateWithLifecycle()

    val progress = remember { mutableIntStateOf(0) }
    val status = remember { mutableStateOf("") }

    var showSettingsDialog by remember { mutableStateOf(false) }

    val tableViewMode by viewModel.tableViewMode.collectAsStateWithLifecycle()
    val tableGridSize by viewModel.tableGridSize.collectAsStateWithLifecycle()
    var showTableListModeMenu by remember { mutableStateOf(false) }

    var showImportTableMenu by remember { mutableStateOf(false) }
    var showConfirmDialog by remember { mutableStateOf(false) }
    var importUri by remember { mutableStateOf<Uri?>(null) }
    var importFilename by remember { mutableStateOf<String?>(null) }

    var searchIsFocused by remember { mutableStateOf(false) }
    var showKeyboard by remember { mutableStateOf(false) }
    val filter by viewModel.filter.collectAsStateWithLifecycle()
    val searchText = filter.query

    val isSearching by remember { derivedStateOf { searchIsFocused || showKeyboard || filter.query.isNotEmpty() } }

    val searchTextFieldState = rememberTextFieldState(searchText)

    val filteredTables by viewModel.filteredTables.collectAsStateWithLifecycle()
    val tables = vpinballModel.tables
    val availableTags = remember(tables) { TableFilter.availableTags(tables.map { it.name }) }

    val isFetchingTables by viewModel.isFetchingTables.collectAsStateWithLifecycle()
    val fetchProgress by viewModel.fetchProgress.collectAsStateWithLifecycle()
    val fetchStatus by viewModel.fetchStatus.collectAsStateWithLifecycle()

    var scrollToTable by remember { mutableStateOf<Table?>(null) }

    val lazyGridState: LazyGridState = rememberLazyGridState()
    val lazyListState: LazyListState = rememberLazyListState()

    val totalOffset by remember {
        derivedStateOf {
            when (tableViewMode) {
                TableViewMode.LIST -> lazyListState.run { (firstVisibleItemIndex * 100) + firstVisibleItemScrollOffset }
                else -> lazyGridState.run { (firstVisibleItemIndex * 100) + firstVisibleItemScrollOffset }
            }.toFloat()
        }
    }

    val maxSearchBarHeight = 58.dp
    val density = LocalDensity.current

    val searchBarHeight by remember {
        derivedStateOf {
            if (isSearching) {
                maxSearchBarHeight
            } else {
                val offsetDp = with(density) { totalOffset.toDp() }
                (maxSearchBarHeight - offsetDp).coerceIn(0.dp, maxSearchBarHeight)
            }
        }
    }

    val searchBarOpacity by remember {
        derivedStateOf {
            if (isSearching) {
                1f
            } else {
                val offsetDp = with(density) { totalOffset.toDp() }
                (1f - offsetDp / (maxSearchBarHeight / 2)).coerceIn(0f, 1f)
            }
        }
    }

    var showProgress by remember { mutableStateOf(false) }
    var title by remember { mutableStateOf<String?>(null) }

    val hazeState = remember { HazeState() }

    // Export and import of all the tables
    val transferScope = rememberCoroutineScope()
    var transfer by remember { mutableStateOf<Job?>(null) }
    var exportContent by remember { mutableStateOf<TableManager.ExportContent?>(null) }
    var packToImport by remember { mutableStateOf<Pair<Uri, TablePack.Manifest>?>(null) }
    var transferMessage by remember { mutableStateOf<Pair<String, String>?>(null) }
    val runTransfer: (String, suspend ((Int, String) -> Unit) -> Pair<String, String>) -> Unit = { name, action ->
        title = name
        progress.intValue = 0
        status.value = "Starting"
        showProgress = true
        transfer =
            CoroutineScope(Dispatchers.Main).launch {
                try {
                    transferMessage = action { inProgress, inStatus ->
                        progress.intValue = inProgress
                        status.value = inStatus
                    }
                } catch (e: CancellationException) {
                    transferMessage = "Cancelled" to "$name was stopped."
                } catch (e: Exception) {
                    transferMessage = "$name failed" to (e.message ?: e.toString())
                } finally {
                    showProgress = false
                    transfer = null
                }
            }
    }

    val launcher =
        rememberLauncherForActivityResult(contract = ActivityResultContracts.OpenDocument()) { uri ->
            uri?.let {
                FileUtils.filenameFromUri(context, uri)?.let { filename ->
                    if (FileUtils.hasValidExtension(filename, arrayOf(".vpx", ".zip", ".vpxz"))) {
                        importFilename = filename
                        importUri = uri
                        transferScope.launch {
                            val pack = if (filename.endsWith(".zip", ignoreCase = true)) TableManager.getInstance().readPack(uri) else null
                            if (pack != null) packToImport = uri to pack else showConfirmDialog = true
                        }
                    } else {
                        viewModel.setError("Unable to import table.")
                    }
                }
            }
        }

    val openUri by viewModel.importUri.collectAsStateWithLifecycle()
    LaunchedEffect(openUri) {
        val uri = openUri ?: return@LaunchedEffect
        viewModel.clearImportUri()
        FileUtils.filenameFromUri(context, uri)?.let { filename ->
            if (FileUtils.hasValidExtension(filename, arrayOf(".vpx", ".zip", ".vpxz"))) {
                importFilename = filename
                importUri = uri
                showConfirmDialog = true
            } else {
                viewModel.setError("Unable to import table.")
            }
        }
    }

    LaunchedEffect(searchTextFieldState.text) { viewModel.search(searchTextFieldState.text.toString()) }

    LaunchedEffect(Unit) { LandingScreenViewModel.scrollToTableTrigger.collect { table -> scrollToTable = table } }

    LaunchedEffect(scrollToTable, filteredTables) {
        val table = scrollToTable
        if (table != null) {
            val idx = filteredTables.indexOfFirst { it.uuid == table.uuid }
            if (idx >= 0) {
                if (tableViewMode == TableViewMode.LIST) {
                    lazyListState.animateScrollToItem(idx)
                } else {
                    lazyGridState.animateScrollToItem(idx)
                }
                scrollToTable = null
            }
        }
    }

    BackHandler(enabled = isSearching) {
        showKeyboard = false
        searchTextFieldState.clearText()
        focusManager.clearFocus()
    }

    Scaffold(
        modifier = modifier.fillMaxSize().then(if (showProgress || isFetchingTables) Modifier.haze(state = hazeState) else Modifier), // Costly, so only when needed
        containerColor = Color.LightBlack,
        topBar = {
            if (!isSearching) {
                Box(modifier = Modifier.fillMaxWidth()) {
                    TopAppBar(
                        title = {},
                        navigationIcon = {
                            Row(verticalAlignment = Alignment.CenterVertically) {
                                IconButton(onClick = { showSettingsDialog = true }) {
                                    Icon(
                                        painter = painterResource(id = R.drawable.img_sf_gearshape),
                                        contentDescription = null,
                                        tint = Color.VpxDarkYellow,
                                        modifier = Modifier.size(22.dp),
                                    )
                                }
                                Text(
                                    text = "Based on Visual Pinball X and its VR port by Sgt.Bilko",
                                    color = Color.VpxDarkYellow,
                                    fontSize = 13.sp,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis,
                                    modifier = Modifier.padding(end = 8.dp),
                                )
                            }
                        },
                        actions = {
                            Box {
                                IconButton(onClick = { showTableListModeMenu = true }) {
                                    Icon(
                                        painter = painterResource(id = R.drawable.img_sf_ellipsis_circle),
                                        contentDescription = null,
                                        tint = Color.VpxDarkYellow,
                                        modifier = Modifier.size(22.dp),
                                    )
                                }

                                TableListModeDropdownMenu(
                                    expanded = showTableListModeMenu,
                                    onDismissRequest = { showTableListModeMenu = false },
                                    viewModel = viewModel,
                                )
                            }

                            Box {
                                IconButton(onClick = { showImportTableMenu = true }) {
                                    Icon(
                                        painter = painterResource(id = R.drawable.img_sf_plus),
                                        contentDescription = null,
                                        tint = Color.VpxDarkYellow,
                                        modifier = Modifier.size(22.dp),
                                    )
                                }

                                ImportTableDropdownMenu(
                                    expanded = showImportTableMenu,
                                    onDismissRequest = { showImportTableMenu = false },
                                    onFiles = {
                                        showImportTableMenu = false

                                        launcher.launch(arrayOf("*/*"))
                                    },
                                    onImportAll = {
                                        showImportTableMenu = false
                                        launcher.launch(arrayOf("*/*"))
                                    },
                                    onExportAll = {
                                        showImportTableMenu = false
                                        transferScope.launch {
                                            val content = TableManager.getInstance().prepareExport()
                                            when {
                                                content == null ->
                                                    transferMessage =
                                                        "Export not needed" to
                                                            "Your tables are already in a folder you chose. Choose the same folder in the settings of the other version."
                                                content.tableCount == 0 -> transferMessage = "Nothing to export" to "There is no table yet."
                                                else -> exportContent = content
                                            }
                                        }
                                    },
                                    onDownloadFromArchive = {
                                        showImportTableMenu = false
                                        onOpenDownloader()
                                    },
                                )
                            }
                        },
                        colors = TopAppBarDefaults.topAppBarColors(containerColor = Color.DarkBlack),
                    )

                    Box(
                        modifier = Modifier.fillMaxWidth().padding(WindowInsets.statusBars.asPaddingValues()).height(56.dp),
                        contentAlignment = Alignment.Center,
                    ) {
                        Image(
                            painter = painterResource(id = R.drawable.img_app_logo),
                            contentDescription = null,
                            modifier = Modifier.height(44.dp).padding(top = 8.dp),
                        )
                    }
                }
            } else {
                TopAppBar(
                    title = {},
                    navigationIcon = {},
                    expandedHeight = 0.dp,
                    colors = TopAppBarDefaults.topAppBarColors(containerColor = Color.DarkBlack),
                )
            }
        },
    ) { padding ->
        BoxWithConstraints(modifier = Modifier.padding(padding).fillMaxSize()) {
            val searchBarAllowance = 24.dp
            var measuredChipsHeight by remember { mutableStateOf(48.dp) } // Depends on the number of lines they need
            val chipsHeight = if (availableTags.size > 1) measuredChipsHeight else 0.dp
            val stableAvailableHeight = (this.maxHeight - maxSearchBarHeight - chipsHeight - searchBarAllowance).coerceAtLeast(60.dp)
            Column(modifier = Modifier.fillMaxWidth()) {
                WithVrKeyboard {
                    LandingScreenSearchBar(
                        searchTextFieldState = searchTextFieldState,
                        searchText = searchText,
                        searchBarHeight = searchBarHeight,
                        searchBarOpacity = searchBarOpacity,
                        isSearching = isSearching,
                        focusManager = focusManager,
                        onFocusChanged = {
                            searchIsFocused = it
                            if (it && useVrKeyboard) showKeyboard = true
                        },
                        onCancel = { showKeyboard = false },
                    )
                }

                if (availableTags.size > 1) {
                    TableFilterChips(
                        available = availableTags,
                        selected = filter.tags,
                        onToggle = { viewModel.toggleTag(it) },
                        modifier = Modifier.onSizeChanged { measuredChipsHeight = with(density) { it.height.toDp() } },
                    )
                }

                if (tables.isEmpty()) {
                    EmptyTablesList(modifier = Modifier.fillMaxWidth().windowInsetsPadding(WindowInsets.safeContent))
                } else if (filteredTables.isEmpty()) {
                    NoResultsTableList(modifier = Modifier.fillMaxWidth().windowInsetsPadding(WindowInsets.safeContent).imePadding())
                } else {
                    TablesList(
                        tables = filteredTables,
                        viewMode = tableViewMode,
                        gridSize = tableGridSize,
                        onPlay = { table ->
                            if (vpinballModel.activeTable != null) return@TablesList
                            focusManager.clearFocus()
                            showKeyboard = false
                            val current = filteredTables.firstOrNull { it.uuid == table.uuid } ?: table
                            vpinballModel.activeTable = current
                            vpinballModel.showHUD(current.name, "Launching")
                        },
                        onRename = { table, name -> vpinballModel.launchInViewModelScope { TableManager.getInstance().renameTable(table, name) } },
                        onViewScript = { table ->
                            val viewScriptFile: () -> Unit = {
                                val file =
                                    if (SAFFileSystem.isUsingSAF()) {
                                        val tempFile = File(context.cacheDir, "view_script_${table.uuid}.vbs")
                                        val inputStream = SAFFileSystem.openInputStream(table.scriptPath)
                                        if (inputStream != null) {
                                            FileOutputStream(tempFile).use { output -> inputStream.use { input -> input.copyTo(output) } }
                                            tempFile
                                        } else {
                                            null
                                        }
                                    } else {
                                        table.scriptURL
                                    }
                                file?.let { onViewFile(it) }
                            }

                            if (table.hasScriptFile()) {
                                viewScriptFile()
                            } else {
                                title = table.name
                                progress.value = 0
                                status.value = "Extracting script"
                                showProgress = true

                                CoroutineScope(Dispatchers.Main).launch {
                                    TableManager.extractTableScript(
                                        table,
                                        onProgress = { inProgress, inStatus ->
                                            progress.value = inProgress
                                            status.value = inStatus
                                        },
                                        onComplete = {
                                            showProgress = false
                                            viewScriptFile()
                                        },
                                        onError = { showProgress = false },
                                    )
                                }
                            }
                        },
                        onShare = { table ->
                            title = table.name
                            progress.value = 0
                            status.value = "Exporting table"
                            showProgress = true

                            CoroutineScope(Dispatchers.Main).launch {
                                TableManager.shareTable(
                                    table,
                                    onProgress = { inProgress, inStatus ->
                                        progress.value = inProgress
                                        status.value = inStatus
                                    },
                                    onComplete = { path ->
                                        showProgress = false

                                        val file = File(path)
                                        val fileUri = FileProvider.getUriForFile(context, "${context.packageName}.fileprovider", file)
                                        val shareIntent =
                                            Intent(Intent.ACTION_SEND).apply {
                                                type = "application/octet-stream"
                                                putExtra(Intent.EXTRA_STREAM, fileUri)
                                                addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                                            }

                                        context.startActivity(Intent.createChooser(shareIntent, "Share File: ${file.name}").apply { addFlags(Intent.FLAG_ACTIVITY_NEW_TASK) })
                                    },
                                    onError = { showProgress = false },
                                )
                            }
                        },
                        onDelete = { table ->
                            title = table.name
                            progress.value = 0
                            status.value = "Deleting table"
                            showProgress = true

                            CoroutineScope(Dispatchers.Main).launch {
                                TableManager.getInstance()
                                    .deleteTable(
                                        table = table,
                                        onProgress = { inProgress, inStatus ->
                                            progress.value = inProgress
                                            status.value = inStatus
                                        },
                                    )
                                showProgress = false
                            }
                        },
                        modifier = Modifier.fillMaxWidth().weight(1f).padding(all = 5.dp).imePadding(),
                        lazyGridState = lazyGridState,
                        lazyListState = lazyListState,
                        availableHeightOverride = stableAvailableHeight,
                        onEditName = { // Has its own keyboard
                            showKeyboard = false
                            focusManager.clearFocus()
                        },
                    )
                }
            }

            if (showKeyboard) {
                VrKeyboard(
                    state = searchTextFieldState,
                    onDone = {
                        showKeyboard = false
                        focusManager.clearFocus()
                    },
                    modifier = Modifier.align(Alignment.BottomCenter),
                )
            }
        }
    }

    if (showConfirmDialog) {
        ImportConfirmDialog(
            filename = importFilename,
            onConfirm = {
                showConfirmDialog = false
                importUri?.let { uri ->
                    CoroutineScope(Dispatchers.Main).launch {
                        TableManager.importTable(
                            uri = uri,
                            onUpdate = { inProgress, inStatus ->
                                title = importFilename
                                progress.value = inProgress
                                status.value = inStatus
                                showProgress = true
                            },
                            onComplete = { _, _ -> showProgress = false },
                            onError = { showProgress = false },
                        )
                    }
                } ?: run { error("$importFilename was not found!") }
            },
            onDismiss = { showConfirmDialog = false },
        )
    }

    exportContent?.let { content ->
        val manager = TableManager.getInstance()
        val size = "${content.tableCount} tables, ${manager.formatSize(content.bytes)}. Free space: ${manager.formatSize(content.freeBytes)}."
        if (content.fits) {
            InlineMessage(
                title = "Export all tables?",
                text =
                    "$size\n\nThey are copied to a file in the Download folder, with their ROMs, saved scores, pictures and settings of each table. Keep the headset on until it is done.",
                confirmLabel = "Export",
                onConfirm = {
                    exportContent = null
                    runTransfer("Export") { onProgress ->
                        "Export complete" to
                            "Saved as ${manager.exportAllTables(content, onProgress)}\n\nIn the other version, use + and Import exported tables, then select this file."
                    }
                },
                onDismiss = { exportContent = null },
            )
        } else {
            InlineMessage(title = "Not enough space to export", text = size, onConfirm = { exportContent = null })
        }
    }

    packToImport?.let { (uri, pack) ->
        val manager = TableManager.getInstance()
        InlineMessage(
            title = "Import these tables?",
            text =
                "${pack.tables.size} tables, ${manager.formatSize(pack.bytes)}. Tables and scores which are already here are not changed. Keep the headset on until it is done.",
            confirmLabel = "Import",
            onConfirm = {
                packToImport = null
                runTransfer("Import") { onProgress ->
                    val count = manager.importPack(uri, pack, onProgress)
                    "Import complete" to "$count tables added. You can now delete the exported file from the Download folder to free some space."
                }
            },
            onDismiss = { packToImport = null },
        )
    }

    transferMessage?.let { (messageTitle, text) -> InlineMessage(title = messageTitle, text = text, onConfirm = { transferMessage = null }) }

    if (showProgress || isFetchingTables) {
        Box(modifier = Modifier.fillMaxSize().background(Color.Black.copy(alpha = 0.1f)).pointerInput(Unit) {})

        val displayTitle = if (isFetchingTables) "Loading Tables" else title
        val displayProgress = if (isFetchingTables) fetchProgress else progress.value
        val displayStatus = if (isFetchingTables) fetchStatus else status.value

        ProgressOverlay(title = displayTitle, progress = displayProgress, status = displayStatus, onCancel = transfer?.let { job -> { job.cancel() } }, hazeState = hazeState)
    }

    errorMessage?.let { message ->
        Box(
            modifier = Modifier
                .fillMaxSize()
                .background(Color.Black.copy(alpha = 0.8f)),
            contentAlignment = Alignment.Center,
        ) {
            Column(horizontalAlignment = Alignment.CenterHorizontally) {
                Text(text = "TILT!", style = MaterialTheme.typography.titleMedium, color = Color.VpxRed)
                Text(text = message)
                Row {
                    TextButton(onClick = { viewModel.clearError() }) {
                        Text(
                            text = "OK",
                            color = Color.VpxRed,
                            fontSize = MaterialTheme.typography.titleMedium.fontSize,
                            fontWeight = FontWeight.SemiBold,
                        )
                    }
                    TextButton(
                        onClick = {
                            viewModel.clearError()
                            Link.TROUBLESHOOTING.open(context = context)
                        }
                    ) {
                        Text(
                            text = "Learn More",
                            color = Color.VpxRed,
                            fontSize = MaterialTheme.typography.titleMedium.fontSize,
                            fontWeight = FontWeight.SemiBold,
                        )
                    }
                }
            }
        }
    }

    SettingsBottomSheet(
        webServerURL = vpinballModel.webServerURL ?: "",
        show = showSettingsDialog,
        onDismissRequest = { showSettingsDialog = false },
        onViewFile = onViewFile,
    )
}

@Preview
@Preview(uiMode = Configuration.UI_MODE_NIGHT_YES)
@Composable
private fun PreviewLandingScreen() {
    VPinballTheme { LandingScreen(onViewFile = { _ -> }, modifier = Modifier) }
}
