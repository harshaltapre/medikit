package com.smartmed.dispenser.ui

import androidx.compose.animation.AnimatedContent
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.spring
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.togetherWith
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.gestures.detectHorizontalDragGestures
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.automirrored.rounded.ArrowForward
import androidx.compose.material.icons.automirrored.rounded.KeyboardArrowLeft
import androidx.compose.material.icons.automirrored.rounded.KeyboardArrowRight
import androidx.compose.material.icons.automirrored.rounded.Logout
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Analytics
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.CloudDone
import androidx.compose.material.icons.rounded.CloudOff
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.Delete
import androidx.compose.material.icons.rounded.Edit
import androidx.compose.material.icons.rounded.EventBusy
import androidx.compose.material.icons.rounded.Home
import androidx.compose.material.icons.rounded.Key
import androidx.compose.material.icons.rounded.KeyboardArrowDown
import androidx.compose.material.icons.rounded.Notifications
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Router
import androidx.compose.material.icons.rounded.Schedule
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.Visibility
import androidx.compose.material.icons.rounded.VisibilityOff
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.SnackbarHost
import androidx.compose.material3.SnackbarHostState
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TextField
import androidx.compose.material3.TextFieldDefaults
import androidx.compose.material3.TimePicker
import androidx.compose.material3.rememberTimePickerState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.draw.rotate
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.rotate
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.platform.LocalClipboardManager
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.text.withStyle
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.smartmed.dispenser.model.DeviceStatus
import com.smartmed.dispenser.model.DispenserSlot
import com.smartmed.dispenser.model.MedicineAlarm
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import java.text.SimpleDateFormat
import java.util.Calendar
import java.util.Date
import java.util.Locale
import kotlin.math.PI
import kotlin.math.abs
import kotlin.math.cos
import kotlin.math.max
import kotlin.math.min
import kotlin.math.sin

private val ForestTeal = Color(0xFF173B37)
private val MutedTeal = Color(0xFF2D534F)
private val SoftMint = Color(0xFF8AA8A4)
private val WarmGold = Color(0xFFEBB864)
private val SoftCard = Color(0xFFF4F6F8)
private val InkDark = Color(0xFF182221)
private val InkMuted = Color(0xFF7D8A8E)
private val PhoneGreen = Color(0xFF6FD285)
private val StatusGreen = Color(0xFF15803D)
private val StatusGreenBg = Color(0xFFDCFCE7)
private val StatusRed = Color(0xFFDC2626)
private val StatusRedBg = Color(0xFFFEE2E2)

private enum class AppPage {
    Home,
    AddAlarm,
    Settings
}

private fun medAccentColor(slotNumber: Int): Color = when ((slotNumber - 1).mod(8)) {
    0 -> WarmGold
    1 -> Color(0xFFF2C5C5)
    2 -> Color(0xFFA9B8F5)
    3 -> Color(0xFF9EE0C2)
    4 -> Color(0xFFF7D4A8)
    5 -> Color(0xFFCBB6F7)
    6 -> Color(0xFFA3D8F4)
    else -> Color(0xFFF5B7CE)
}

@Composable
fun DispenserAppRoot(
    state: DispenserUiState,
    viewModel: DispenserViewModel,
    onGoogleSignInClick: () -> Unit,
    onFullSignOut: () -> Unit
) {
    val snackbarHostState = remember { SnackbarHostState() }

    LaunchedEffect(state.statusMessage, state.errorMessage) {
        val msg = state.errorMessage ?: state.statusMessage
        if (msg != null) {
            snackbarHostState.showSnackbar(msg)
            viewModel.clearMessages()
        }
    }

    if (!state.isSignedIn) {
        Scaffold(snackbarHost = { SnackbarHost(snackbarHostState) }) { padding ->
            WelcomeAuthScreen(
                isLoading = state.isLoading,
                modifier = Modifier.padding(padding),
                onGoogleSignInClick = onGoogleSignInClick,
                onEmailSignIn = viewModel::signIn,
                onEmailRegister = viewModel::register
            )
        }
        return
    }

    var activePage by remember { mutableStateOf(AppPage.Home) }

    Scaffold(
        containerColor = Color.White,
        snackbarHost = { SnackbarHost(snackbarHostState) },
        bottomBar = {
            CurvedBottomBar(
                activePage = activePage,
                onSelectPage = { activePage = it }
            )
        }
    ) { padding ->
        Box(
            modifier = Modifier
                .fillMaxSize()
                .padding(padding)
        ) {
            AnimatedContent(
                targetState = activePage,
                transitionSpec = {
                    val forward = targetState.ordinal >= initialState.ordinal
                    val enterSlide = slideInHorizontally(
                        animationSpec = tween(durationMillis = 190, easing = FastOutSlowInEasing)
                    ) { fullWidth -> if (forward) fullWidth / 8 else -fullWidth / 8 }
                    val exitSlide = slideOutHorizontally(
                        animationSpec = tween(durationMillis = 160, easing = FastOutSlowInEasing)
                    ) { fullWidth -> if (forward) -fullWidth / 8 else fullWidth / 8 }
                    (enterSlide + fadeIn(tween(160))) togetherWith (exitSlide + fadeOut(tween(130)))
                },
                label = "windowTransition"
            ) { page ->
                when (page) {
                    AppPage.Home -> HomeDashboardScreen(
                        state = state,
                        onNavigate = { activePage = it },
                        onDropSlot = { slotNum, qty -> viewModel.dropSlotNow(slotNum, qty) },
                        onSaveSlot = viewModel::saveSlot,
                        onToggleAlarm = viewModel::toggleAlarm,
                        onDeleteAlarm = viewModel::deleteAlarm
                    )

                    AppPage.AddAlarm -> AddAlarmScreen(
                        slots = state.slots,
                        onBack = { activePage = AppPage.Home },
                        onSaveAlarm = { slotNum, times, qty, skipDates, enabled ->
                            viewModel.saveAlarm(slotNum, times, qty, skipDates, enabled)
                            activePage = AppPage.Home
                        }
                    )

                    AppPage.Settings -> SettingsHardwareScreen(
                        state = state,
                        onSignOut = onFullSignOut,
                        onCopyApiKey = { viewModel.showStatusMessage("Permanent API key copied for ESP8266") },
                        onRegenerateApiKey = viewModel::regenerateApiKey,
                        onSaveSlot = viewModel::saveSlot,
                        onSetAllSlotsFilled = viewModel::setAllSlotsFilled,
                        onUpdateDeviceId = viewModel::updateDeviceId,
                        onSyncRtcClock = viewModel::syncRtcClockNow
                    )
                }
            }
        }
    }
}

// -----------------------------------------------------------------------------
// Screen 1: Welcome / Google Sign-In ("Your Personal Drug Cabinet")
// -----------------------------------------------------------------------------
@Composable
private fun WelcomeAuthScreen(
    isLoading: Boolean,
    modifier: Modifier = Modifier,
    onGoogleSignInClick: () -> Unit,
    onEmailSignIn: (String, String) -> Unit,
    onEmailRegister: (String, String, String) -> Unit
) {
    var showEmailDialog by remember { mutableStateOf(false) }
    var isRegisterMode by remember { mutableStateOf(false) }

    Column(
        modifier = modifier
            .fillMaxSize()
            .background(ForestTeal)
            .padding(horizontal = 24.dp, vertical = 28.dp),
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        Surface(
            shape = RoundedCornerShape(16.dp),
            color = MutedTeal
        ) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                modifier = Modifier.padding(horizontal = 12.dp, vertical = 6.dp)
            ) {
                Box(
                    modifier = Modifier
                        .size(8.dp)
                        .clip(CircleShape)
                        .background(WarmGold)
                )
                Spacer(Modifier.width(7.dp))
                Text(
                    text = "MediKit",
                    color = WarmGold,
                    fontSize = 13.sp,
                    fontWeight = FontWeight.Bold
                )
            }
        }
        Spacer(Modifier.height(10.dp))
        Text(
            text = "Your Personal",
            color = Color.White,
            fontSize = 31.sp,
            fontWeight = FontWeight.Bold
        )
        Column(horizontalAlignment = Alignment.CenterHorizontally) {
            Text(
                text = "Drug Cabinet",
                color = Color.White,
                fontSize = 31.sp,
                fontWeight = FontWeight.Bold
            )
            Canvas(
                modifier = Modifier
                    .width(185.dp)
                    .height(12.dp)
            ) {
                val p = Path().apply {
                    moveTo(0f, size.height * 0.7f)
                    cubicTo(
                        size.width * 0.25f, 0f,
                        size.width * 0.45f, size.height,
                        size.width * 0.65f, size.height * 0.3f
                    )
                    cubicTo(
                        size.width * 0.8f, 0f,
                        size.width * 0.9f, size.height * 0.85f,
                        size.width, size.height * 0.4f
                    )
                }
                drawPath(
                    path = p,
                    color = WarmGold,
                    style = Stroke(width = 4.dp.toPx(), cap = StrokeCap.Round)
                )
            }
        }
        Spacer(Modifier.height(10.dp))
        Text(
            text = "Be in control of your meds",
            color = Color(0xFFC4D3D0),
            fontSize = 14.sp
        )

        Spacer(Modifier.height(20.dp))
        WelcomeIllustration(
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth()
        )
        Spacer(Modifier.height(18.dp))

        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(14.dp),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Surface(
                shape = CircleShape,
                color = Color.White,
                modifier = Modifier
                    .size(56.dp)
                    .clickable(enabled = !isLoading) { onGoogleSignInClick() }
            ) {
                Box(contentAlignment = Alignment.Center) {
                    Canvas(modifier = Modifier.size(26.dp)) {
                        val stroke = 4.5.dp.toPx()
                        drawArc(Color(0xFFEA4335), -145f, 110f, false, style = Stroke(stroke))
                        drawArc(Color(0xFFFBBC05), 145f, 70f, false, style = Stroke(stroke))
                        drawArc(Color(0xFF34A853), 40f, 105f, false, style = Stroke(stroke))
                        drawArc(Color(0xFF4285F4), -10f, 55f, false, style = Stroke(stroke))
                        drawLine(
                            color = Color(0xFF4285F4),
                            start = Offset(size.width * 0.52f, size.height * 0.5f),
                            end = Offset(size.width * 0.94f, size.height * 0.5f),
                            strokeWidth = stroke
                        )
                    }
                }
            }

            Button(
                onClick = onGoogleSignInClick,
                enabled = !isLoading,
                shape = RoundedCornerShape(28.dp),
                colors = ButtonDefaults.buttonColors(
                    containerColor = WarmGold,
                    contentColor = InkDark
                ),
                modifier = Modifier
                    .weight(1f)
                    .height(56.dp)
            ) {
                Text(
                    if (isLoading) "Signing in..." else "Get started",
                    fontSize = 16.sp,
                    fontWeight = FontWeight.SemiBold
                )
                Spacer(Modifier.width(10.dp))
                Icon(
                    Icons.AutoMirrored.Rounded.ArrowForward,
                    contentDescription = null,
                    modifier = Modifier
                        .size(18.dp)
                        .rotate(-45f)
                )
            }
        }

        Spacer(Modifier.height(16.dp))
        Row(verticalAlignment = Alignment.CenterVertically) {
            Text(
                text = "Already have an account? ",
                color = Color(0xFFC4D3D0),
                fontSize = 13.sp
            )
            Text(
                text = "Sign in",
                color = Color.White,
                fontWeight = FontWeight.Bold,
                fontSize = 13.sp,
                modifier = Modifier.clickable {
                    isRegisterMode = false
                    showEmailDialog = true
                }
            )
        }
    }

    if (showEmailDialog) {
        EmailAuthDialog(
            isRegisterMode = isRegisterMode,
            isLoading = isLoading,
            onToggleMode = { isRegisterMode = !isRegisterMode },
            onDismiss = { showEmailDialog = false },
            onSignIn = { e, p ->
                showEmailDialog = false
                onEmailSignIn(e, p)
            },
            onRegister = { e, p, n ->
                showEmailDialog = false
                onEmailRegister(e, p, n)
            }
        )
    }
}

@Composable
private fun WelcomeIllustration(modifier: Modifier = Modifier) {
    Canvas(modifier = modifier) {
        val cx = size.width / 2f
        val cy = size.height * 0.55f
        val phoneW = size.width * 0.44f
        val phoneH = size.height * 0.62f

        drawCircle(
            color = Color(0xFFF0C258),
            radius = 22.dp.toPx(),
            center = Offset(cx - phoneW * 0.72f, cy - phoneH * 0.42f)
        )
        drawCircle(InkDark, 2.dp.toPx(), Offset(cx - phoneW * 0.76f, cy - phoneH * 0.45f))
        drawCircle(InkDark, 2.dp.toPx(), Offset(cx - phoneW * 0.68f, cy - phoneH * 0.45f))

        drawRoundRect(
            color = Color(0xFF8A79EB),
            topLeft = Offset(cx - phoneW * 0.92f, cy - phoneH * 0.14f),
            size = Size(phoneW * 0.65f, phoneH * 0.25f),
            cornerRadius = CornerRadius(18.dp.toPx())
        )

        drawRoundRect(
            color = Color(0xFFE76F82),
            topLeft = Offset(cx - phoneW * 0.88f, cy + phoneH * 0.16f),
            size = Size(phoneW * 0.52f, phoneH * 0.2f),
            cornerRadius = CornerRadius(16.dp.toPx())
        )

        drawRoundRect(
            color = Color(0xFFD8E874),
            topLeft = Offset(cx - 10.dp.toPx(), cy - phoneH * 0.72f),
            size = Size(58.dp.toPx(), 42.dp.toPx()),
            cornerRadius = CornerRadius(14.dp.toPx())
        )

        drawRoundRect(
            color = Color.White,
            topLeft = Offset(cx + phoneW * 0.38f, cy - phoneH * 0.34f),
            size = Size(72.dp.toPx(), 64.dp.toPx()),
            cornerRadius = CornerRadius(18.dp.toPx())
        )
        val crossCx = cx + phoneW * 0.38f + 36.dp.toPx()
        val crossCy = cy - phoneH * 0.34f + 32.dp.toPx()
        drawLine(Color(0xFF4D5CEB), Offset(crossCx - 12.dp.toPx(), crossCy), Offset(crossCx + 12.dp.toPx(), crossCy), 7.dp.toPx(), StrokeCap.Round)
        drawLine(Color(0xFF4D5CEB), Offset(crossCx, crossCy - 12.dp.toPx()), Offset(crossCx, crossCy + 12.dp.toPx()), 7.dp.toPx(), StrokeCap.Round)

        val skinColor = Color(0xFFF3C09E)
        drawRoundRect(
            color = skinColor,
            topLeft = Offset(cx - phoneW * 0.66f, cy + phoneH * 0.12f),
            size = Size(phoneW * 0.36f, phoneH * 0.42f),
            cornerRadius = CornerRadius(24.dp.toPx())
        )
        drawRoundRect(
            color = skinColor,
            topLeft = Offset(cx + phoneW * 0.3f, cy + phoneH * 0.12f),
            size = Size(phoneW * 0.36f, phoneH * 0.42f),
            cornerRadius = CornerRadius(24.dp.toPx())
        )

        drawRoundRect(
            color = PhoneGreen,
            topLeft = Offset(cx - phoneW / 2f, cy - phoneH / 2f),
            size = Size(phoneW, phoneH),
            cornerRadius = CornerRadius(24.dp.toPx())
        )
        drawCircle(InkDark, 3.5.dp.toPx(), Offset(cx - phoneW * 0.15f, cy - phoneH * 0.34f))
        drawCircle(InkDark, 3.5.dp.toPx(), Offset(cx + phoneW * 0.15f, cy - phoneH * 0.34f))
        drawArc(
            color = InkDark,
            startAngle = 15f,
            sweepAngle = 150f,
            useCenter = false,
            topLeft = Offset(cx - 14.dp.toPx(), cy - phoneH * 0.28f),
            size = Size(28.dp.toPx(), 16.dp.toPx()),
            style = Stroke(width = 3.dp.toPx(), cap = StrokeCap.Round)
        )
        for (row in 0..2) {
            for (col in 0..3) {
                drawCircle(
                    color = ForestTeal,
                    radius = 3.5.dp.toPx(),
                    center = Offset(
                        cx - phoneW * 0.27f + col * (phoneW * 0.18f),
                        cy + phoneH * 0.08f + row * (phoneH * 0.11f)
                    )
                )
            }
        }
    }
}

@Composable
private fun EmailAuthDialog(
    isRegisterMode: Boolean,
    isLoading: Boolean,
    onToggleMode: () -> Unit,
    onDismiss: () -> Unit,
    onSignIn: (String, String) -> Unit,
    onRegister: (String, String, String) -> Unit
) {
    var fullName by remember { mutableStateOf("") }
    var email by remember { mutableStateOf("") }
    var password by remember { mutableStateOf("") }

    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(if (isRegisterMode) "Create MediKit Account" else "Sign In to MediKit") },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                if (isRegisterMode) {
                    OutlinedTextField(
                        value = fullName,
                        onValueChange = { fullName = it },
                        label = { Text("Your Name") },
                        singleLine = true
                    )
                }
                OutlinedTextField(
                    value = email,
                    onValueChange = { email = it },
                    label = { Text("Email") },
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Email),
                    singleLine = true
                )
                OutlinedTextField(
                    value = password,
                    onValueChange = { password = it },
                    label = { Text("Password (6+ chars)") },
                    visualTransformation = PasswordVisualTransformation(),
                    singleLine = true
                )
                TextButton(onClick = onToggleMode) {
                    Text(if (isRegisterMode) "Already have an account? Sign in" else "Need an account? Register")
                }
            }
        },
        confirmButton = {
            Button(
                onClick = {
                    if (isRegisterMode) onRegister(email, password, fullName)
                    else onSignIn(email, password)
                },
                enabled = !isLoading && email.isNotBlank() && password.length >= 6,
                colors = ButtonDefaults.buttonColors(containerColor = ForestTeal)
            ) {
                Text(if (isRegisterMode) "Register" else "Sign In", color = Color.White)
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) { Text("Cancel") }
        }
    )
}

// -----------------------------------------------------------------------------
// Screen 2: Home Dashboard (MediKit Layout + 8-Slot Customizable Wheel)
// -----------------------------------------------------------------------------
@Composable
private fun HomeDashboardScreen(
    state: DispenserUiState,
    onNavigate: (AppPage) -> Unit,
    onDropSlot: (Int, Int) -> Unit,
    onSaveSlot: (Int, String, String, Boolean) -> Unit,
    onToggleAlarm: (String, Boolean) -> Unit,
    onDeleteAlarm: (String) -> Unit
) {
    val firstName = remember(state.userName) {
        state.userName.trim().substringBefore(" ").ifBlank { "Friend" }
    }
    val monthOptions = remember {
        val fmt = SimpleDateFormat("MMMM yyyy", Locale.getDefault())
        val cal = Calendar.getInstance()
        val current = fmt.format(cal.time)
        cal.add(Calendar.MONTH, 1)
        val next = fmt.format(cal.time)
        cal.add(Calendar.MONTH, -2)
        val prev = fmt.format(cal.time)
        listOf(current, next, prev)
    }
    var monthIndex by remember { mutableIntStateOf(0) }
    val dateItems = remember { buildWeekDates() }
    var selectedDateIndex by remember { mutableIntStateOf(1) }
    var alarmOffset by remember { mutableIntStateOf(0) }
    var editingSlot by remember { mutableStateOf<DispenserSlot?>(null) }

    val selectedYmd = dateItems.getOrNull(selectedDateIndex)?.third ?: ""
    val activeAlarmsForDay = remember(state.alarms, selectedYmd) {
        val enabled = state.alarms.filter { it.enabled && selectedYmd !in it.skipDates }
        if (enabled.isNotEmpty()) enabled else state.alarms
    }
    val orderedAlarms = remember(activeAlarmsForDay, alarmOffset) {
        if (activeAlarmsForDay.isEmpty()) emptyList()
        else {
            val shift = alarmOffset % activeAlarmsForDay.size
            activeAlarmsForDay.drop(shift) + activeAlarmsForDay.take(shift)
        }
    }

    val lowStockCount = remember(state.slots) { state.slots.count { it.isAssigned && !it.filled } }
    val online = state.isHardwareOnline
    var nowMs by remember { mutableLongStateOf(System.currentTimeMillis()) }
    LaunchedEffect(Unit) {
        while (true) {
            delay(1_000L)
            nowMs = System.currentTimeMillis()
        }
    }
    val dropLogsItemIndex = 6 +
        (if (orderedAlarms.isEmpty()) 1 else orderedAlarms.size) +
        2 + state.slots.size + 1 +
        (if (state.alarms.isEmpty()) 1 else state.alarms.size)
    val listState = rememberLazyListState()
    val coroutineScope = rememberCoroutineScope()

    LazyColumn(
        state = listState,
        modifier = Modifier
            .fillMaxSize()
            .background(Color.White),
        contentPadding = PaddingValues(horizontal = 20.dp, vertical = 14.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp)
    ) {
        // 1. Header row: Avatar portrait + "Hi, <Name> 👋" + Bell Alert icon
        item {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    modifier = Modifier.clickable { onNavigate(AppPage.Settings) }
                ) {
                    PortraitAvatar(modifier = Modifier.size(46.dp))
                    Spacer(Modifier.width(12.dp))
                    Text(
                        text = buildAnnotatedString {
                            withStyle(SpanStyle(fontWeight = FontWeight.Normal, color = InkDark)) {
                                append("Hi, ")
                            }
                            withStyle(SpanStyle(fontWeight = FontWeight.Bold, color = InkDark)) {
                                append("$firstName 👋")
                            }
                        },
                        fontSize = 21.sp
                    )
                }

                Box(
                    modifier = Modifier
                        .size(40.dp)
                        .clip(CircleShape)
                        .clickable {
                            coroutineScope.launch {
                                listState.animateScrollToItem(index = dropLogsItemIndex)
                            }
                        },
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = Icons.Rounded.Notifications,
                        contentDescription = "Drop Logs & Alerts",
                        tint = InkDark,
                        modifier = Modifier.size(25.dp)
                    )
                    Box(
                        modifier = Modifier
                            .align(Alignment.TopEnd)
                            .padding(top = 6.dp, end = 6.dp)
                            .size(9.dp)
                            .clip(CircleShape)
                            .background(if (lowStockCount > 0 || !online) StatusRed else InkDark)
                    )
                }
            }
        }

        // 2. Month Header + Compact Online / RTC Status Pill
        item {
            val parts = monthOptions[monthIndex].split(" ")
            val mName = parts.firstOrNull() ?: "November"
            val mYear = parts.getOrNull(1) ?: "2026"
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    modifier = Modifier.clickable {
                        monthIndex = (monthIndex + 1) % monthOptions.size
                    }
                ) {
                    Text(
                        text = buildAnnotatedString {
                            withStyle(SpanStyle(fontWeight = FontWeight.Bold, color = InkDark)) {
                                append("$mName ")
                            }
                            withStyle(SpanStyle(fontWeight = FontWeight.Normal, color = InkDark)) {
                                append(mYear)
                            }
                        },
                        fontSize = 16.sp
                    )
                    Spacer(Modifier.width(4.dp))
                    Icon(
                        imageVector = Icons.Rounded.KeyboardArrowDown,
                        contentDescription = "Change month",
                        tint = InkDark,
                        modifier = Modifier.size(18.dp)
                    )
                }

                Surface(
                    shape = RoundedCornerShape(14.dp),
                    color = if (online) StatusGreenBg else StatusRedBg,
                    modifier = Modifier.clickable { onNavigate(AppPage.Settings) }
                ) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp)
                    ) {
                        Icon(
                            imageVector = if (online) Icons.Rounded.CloudDone else Icons.Rounded.CloudOff,
                            contentDescription = null,
                            tint = if (online) StatusGreen else StatusRed,
                            modifier = Modifier.size(14.dp)
                        )
                        Spacer(Modifier.width(5.dp))
                        Text(
                            text = if (online) "RTC Synced" else "Offline · RTC",
                            color = if (online) StatusGreen else StatusRed,
                            fontSize = 11.sp,
                            fontWeight = FontWeight.Bold
                        )
                    }
                }
            }
        }

        // 3. 7 Vertical-Oval Date Pills (Signature MediKit Date Strip)
        item {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .horizontalScroll(rememberScrollState()),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                dateItems.forEachIndexed { idx, (dayNum, wkName, _) ->
                    val selected = idx == selectedDateIndex
                    Column(
                        modifier = Modifier
                            .width(60.dp)
                            .height(88.dp)
                            .clip(RoundedCornerShape(30.dp))
                            .background(if (selected) ForestTeal else SoftCard)
                            .clickable { selectedDateIndex = idx },
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.Center
                    ) {
                        Text(
                            text = dayNum,
                            color = if (selected) Color.White else InkDark,
                            fontSize = 18.sp,
                            fontWeight = FontWeight.Bold
                        )
                        Spacer(Modifier.height(3.dp))
                        Text(
                            text = wkName,
                            color = if (selected) Color(0xFFB5C7C4) else InkMuted,
                            fontSize = 12.sp
                        )
                    }
                }
            }
        }

        // 4. 8-Slot Compartment Analytics Card (ForestTeal + WarmGold)
        item {
            Surface(
                shape = RoundedCornerShape(28.dp),
                color = ForestTeal,
                modifier = Modifier.fillMaxWidth()
            ) {
                Column(
                    modifier = Modifier.padding(18.dp),
                    verticalArrangement = Arrangement.spacedBy(12.dp)
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Icon(Icons.Rounded.Analytics, contentDescription = null, tint = WarmGold, modifier = Modifier.size(19.dp))
                            Spacer(Modifier.width(7.dp))
                            Text("8-Slot Analytics", color = Color.White, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        }
                        Surface(shape = RoundedCornerShape(12.dp), color = MutedTeal) {
                            Text(
                                text = "${state.analytics.totalGiven} given · ${state.analytics.totalLoaded}/8 loaded",
                                color = WarmGold,
                                fontSize = 11.sp,
                                fontWeight = FontWeight.Bold,
                                modifier = Modifier.padding(horizontal = 10.dp, vertical = 4.dp)
                            )
                        }
                    }

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(10.dp)
                    ) {
                        AnalyticsMiniPill("Given", "${state.analytics.totalGiven}", Modifier.weight(1f))
                        AnalyticsMiniPill("Loaded", "${state.analytics.totalLoaded}/8", Modifier.weight(1f))
                        AnalyticsMiniPill("Success", "${state.analytics.adherencePercent}%", Modifier.weight(1f))
                    }

                    // Compact 2 x 4 compartment overview inside Analytics card
                    Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                        listOf(state.slots.take(4), state.slots.drop(4).take(4)).forEach { rowSlots ->
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                horizontalArrangement = Arrangement.spacedBy(8.dp)
                            ) {
                                rowSlots.forEach { slot ->
                                    val isCurrent = online && state.deviceStatus.currentSlot == slot.slotNumber
                                    Surface(
                                        shape = RoundedCornerShape(14.dp),
                                        color = if (slot.filled) MutedTeal else Color(0xFF1F4743),
                                        modifier = Modifier
                                            .weight(1f)
                                            .border(
                                                width = if (isCurrent) 1.5.dp else 0.dp,
                                                color = if (isCurrent) WarmGold else Color.Transparent,
                                                shape = RoundedCornerShape(14.dp)
                                            )
                                            .clickable { editingSlot = slot }
                                    ) {
                                        Column(
                                            modifier = Modifier.padding(horizontal = 8.dp, vertical = 7.dp),
                                            horizontalAlignment = Alignment.Start
                                        ) {
                                            Row(
                                                modifier = Modifier.fillMaxWidth(),
                                                horizontalArrangement = Arrangement.SpaceBetween,
                                                verticalAlignment = Alignment.CenterVertically
                                            ) {
                                                Text(
                                                    text = "S${slot.slotNumber}",
                                                    color = if (slot.filled) WarmGold else SoftMint,
                                                    fontSize = 10.sp,
                                                    fontWeight = FontWeight.Bold
                                                )
                                                Box(
                                                    modifier = Modifier
                                                        .size(7.dp)
                                                        .clip(CircleShape)
                                                        .background(if (slot.filled) WarmGold else Color(0xFF3E6662))
                                                )
                                            }
                                            Spacer(Modifier.height(2.dp))
                                            Text(
                                                text = if (slot.isAssigned) slot.name else "Empty",
                                                color = if (slot.isAssigned) Color.White else SoftMint,
                                                fontSize = 10.sp,
                                                fontWeight = FontWeight.SemiBold,
                                                maxLines = 1,
                                                overflow = TextOverflow.Ellipsis
                                            )
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // 5. "To take" header + "+ Add Alarm" + circular < > arrows
        item {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(top = 2.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = "To take",
                    color = InkDark,
                    fontSize = 19.sp,
                    fontWeight = FontWeight.Bold
                )
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    Surface(
                        shape = RoundedCornerShape(14.dp),
                        color = WarmGold,
                        modifier = Modifier.clickable { onNavigate(AppPage.AddAlarm) }
                    ) {
                        Text(
                            text = "+ Add Alarm",
                            color = InkDark,
                            fontSize = 12.sp,
                            fontWeight = FontWeight.Bold,
                            modifier = Modifier.padding(horizontal = 10.dp, vertical = 6.dp)
                        )
                    }
                    CircleArrowButton(
                        icon = Icons.AutoMirrored.Rounded.KeyboardArrowLeft,
                        onClick = {
                            if (activeAlarmsForDay.isNotEmpty()) {
                                alarmOffset = (alarmOffset - 1 + activeAlarmsForDay.size) % activeAlarmsForDay.size
                            }
                        }
                    )
                    CircleArrowButton(
                        icon = Icons.AutoMirrored.Rounded.KeyboardArrowRight,
                        onClick = {
                            if (activeAlarmsForDay.isNotEmpty()) {
                                alarmOffset = (alarmOffset + 1) % activeAlarmsForDay.size
                            }
                        }
                    )
                }
            }
        }

        // 6. Swipeable Dose Cards (Signature White Cutout Halo + Warm Gold Reveal)
        if (orderedAlarms.isEmpty()) {
            item {
                Surface(
                    shape = RoundedCornerShape(26.dp),
                    color = SoftCard,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(16.dp),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Text(
                            text = "No alarms set yet. Tap + Add Alarm to schedule from your 8 slots.",
                            color = InkMuted,
                            fontSize = 13.sp,
                            modifier = Modifier.weight(1f)
                        )
                        Spacer(Modifier.width(10.dp))
                        Button(
                            onClick = { onNavigate(AppPage.AddAlarm) },
                            shape = RoundedCornerShape(18.dp),
                            colors = ButtonDefaults.buttonColors(containerColor = ForestTeal)
                        ) {
                            Text("+ Alarm", color = Color.White, fontSize = 12.sp, fontWeight = FontWeight.Bold)
                        }
                    }
                }
            }
        } else {
            itemsIndexed(
                items = orderedAlarms,
                key = { idx, alm -> "dose_${alm.id}_$idx" }
            ) { idx, alarm ->
                val slot = state.slots.firstOrNull { it.slotNumber == alarm.slotNumber }
                    ?: DispenserSlot(slotNumber = alarm.slotNumber, name = alarm.medicineName)
                ToTakeDoseCard(
                    alarm = alarm,
                    slot = slot,
                    defaultPeekGold = idx == 1,
                    onDropNow = { onDropSlot(slot.slotNumber, alarm.quantity) },
                    onDeleteAlarm = { onDeleteAlarm(alarm.id) }
                )
            }
        }

        // 7. 8-Slot Customizable Wheel Section
        item {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(top = 4.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = "8-Slot Wheel",
                    color = InkDark,
                    fontSize = 18.sp,
                    fontWeight = FontWeight.Bold
                )
                Surface(shape = RoundedCornerShape(14.dp), color = ForestTeal) {
                    Text(
                        text = "${state.analytics.totalLoaded}/8 loaded · ${state.analytics.totalGiven} given",
                        color = WarmGold,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Bold,
                        modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp)
                    )
                }
            }
        }

        // Interactive 8-slot wheel status strip (shows live ESP8266 currentSlot)
        item {
            Surface(
                shape = RoundedCornerShape(22.dp),
                color = SoftCard,
                modifier = Modifier.fillMaxWidth()
            ) {
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 12.dp, vertical = 10.dp),
                    verticalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        state.slots.forEach { slot ->
                            val isCurrent = online && state.deviceStatus.currentSlot == slot.slotNumber
                            Box(
                                modifier = Modifier
                                    .size(34.dp)
                                    .clip(CircleShape)
                                    .background(
                                        when {
                                            slot.filled -> ForestTeal
                                            else -> Color.White
                                        }
                                    )
                                    .border(
                                        width = if (isCurrent) 2.5.dp else 1.5.dp,
                                        color = when {
                                            isCurrent -> WarmGold
                                            slot.filled -> ForestTeal
                                            else -> Color(0xFFCBD5E1)
                                        },
                                        shape = CircleShape
                                    )
                                    .clickable { editingSlot = slot },
                                contentAlignment = Alignment.Center
                            ) {
                                Text(
                                    text = "${slot.slotNumber}",
                                    color = if (slot.filled) Color.White else InkMuted,
                                    fontSize = 12.sp,
                                    fontWeight = FontWeight.Bold
                                )
                            }
                        }
                    }
                    Text(
                        text = if (online) {
                            val curSlot = state.deviceStatus.currentSlot.coerceIn(1, 8)
                            "Active Position: Slot $curSlot/8 (${(curSlot - 1) * 45}°) · State: ${state.deviceStatus.dispensingState}"
                        } else {
                            "Offline mode — changes sync automatically when ESP8266 connects"
                        },
                        color = if (online) ForestTeal else InkMuted,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.SemiBold,
                        modifier = Modifier.padding(horizontal = 4.dp)
                    )
                }
            }
        }

        itemsIndexed(
            items = state.slots,
            key = { _, slot -> "wheel_slot_${slot.slotNumber}" }
        ) { _, slot ->
            val isCurrent = online && state.deviceStatus.currentSlot == slot.slotNumber
            Surface(
                shape = RoundedCornerShape(26.dp),
                color = SoftCard,
                modifier = Modifier
                    .fillMaxWidth()
                    .border(
                        width = if (isCurrent) 1.5.dp else 0.dp,
                        color = if (isCurrent) WarmGold else Color.Transparent,
                        shape = RoundedCornerShape(26.dp)
                    )
            ) {
                Column(
                    modifier = Modifier.padding(14.dp),
                    verticalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.weight(1f)) {
                            Box(
                                modifier = Modifier
                                    .size(46.dp)
                                    .clip(CircleShape)
                                    .background(Color.White),
                                contentAlignment = Alignment.Center
                            ) {
                                PillArtwork(
                                    isTablet = slot.slotNumber % 2 == 0,
                                    accentColor = medAccentColor(slot.slotNumber),
                                    modifier = Modifier.size(26.dp)
                                )
                            }
                            Spacer(Modifier.width(12.dp))
                            Column(modifier = Modifier.weight(1f)) {
                                Row(
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(6.dp)
                                ) {
                                    Text(
                                        text = "Slot ${slot.slotNumber}",
                                        color = InkMuted,
                                        fontSize = 11.sp,
                                        fontWeight = FontWeight.SemiBold
                                    )
                                    Surface(
                                        shape = RoundedCornerShape(8.dp),
                                        color = if (slot.filled) StatusGreenBg else Color.White
                                    ) {
                                        Text(
                                            text = if (slot.filled) "Loaded" else "Empty",
                                            color = if (slot.filled) StatusGreen else InkMuted,
                                            fontSize = 10.sp,
                                            fontWeight = FontWeight.Bold,
                                            modifier = Modifier.padding(horizontal = 6.dp, vertical = 2.dp)
                                        )
                                    }
                                    if (isCurrent) {
                                        Surface(
                                            shape = RoundedCornerShape(8.dp),
                                            color = WarmGold
                                        ) {
                                            Text(
                                                text = "ALIGNED",
                                                color = InkDark,
                                                fontSize = 9.sp,
                                                fontWeight = FontWeight.Bold,
                                                modifier = Modifier.padding(horizontal = 6.dp, vertical = 2.dp)
                                            )
                                        }
                                    }
                                }
                                Text(
                                    text = when {
                                        !slot.isAssigned -> "Tap Edit to assign medicine"
                                        slot.dosage.isNotBlank() -> "${slot.name} (${slot.dosage})"
                                        else -> slot.name
                                    },
                                    color = if (slot.isAssigned) InkDark else InkMuted,
                                    fontSize = 15.sp,
                                    fontWeight = FontWeight.Bold,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis
                                )
                                if (slot.givenQty > 0) {
                                    Text(
                                        text = "${slot.givenQty} dispensed",
                                        color = ForestTeal,
                                        fontSize = 11.sp,
                                        fontWeight = FontWeight.Medium
                                    )
                                }
                            }
                        }

                        Box(
                            modifier = Modifier
                                .size(34.dp)
                                .clip(CircleShape)
                                .background(Color.White)
                                .clickable { editingSlot = slot },
                            contentAlignment = Alignment.Center
                        ) {
                            Icon(
                                Icons.Rounded.Edit,
                                contentDescription = "Edit Slot ${slot.slotNumber}",
                                tint = ForestTeal,
                                modifier = Modifier.size(16.dp)
                            )
                        }
                    }

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        Button(
                            onClick = { onDropSlot(slot.slotNumber, 1) },
                            shape = RoundedCornerShape(20.dp),
                            colors = ButtonDefaults.buttonColors(
                                containerColor = if (slot.filled) ForestTeal else MutedTeal
                            ),
                            contentPadding = PaddingValues(horizontal = 10.dp, vertical = 8.dp),
                            modifier = Modifier.weight(1f)
                        ) {
                            Text(
                                text = if (slot.filled) "Drop Slot ${slot.slotNumber}" else "Rotate & Drop",
                                color = Color.White,
                                fontWeight = FontWeight.Bold,
                                fontSize = 12.sp
                            )
                        }

                        Button(
                            onClick = { editingSlot = slot },
                            shape = RoundedCornerShape(20.dp),
                            colors = ButtonDefaults.buttonColors(
                                containerColor = WarmGold,
                                contentColor = InkDark
                            ),
                            contentPadding = PaddingValues(horizontal = 10.dp, vertical = 8.dp),
                            modifier = Modifier.weight(1f)
                        ) {
                            Icon(Icons.Rounded.Edit, contentDescription = null, modifier = Modifier.size(14.dp))
                            Spacer(Modifier.width(4.dp))
                            Text("Edit / Load", fontWeight = FontWeight.Bold, fontSize = 12.sp)
                        }
                    }
                }
            }
        }

        // 8. Synced RTC Alarms List
        item {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(top = 4.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Column {
                    Text(
                        text = "Synced Alarms",
                        color = InkDark,
                        fontSize = 18.sp,
                        fontWeight = FontWeight.Bold
                    )
                    Text(
                        text = if (state.isEspAlarmSynced) {
                            "ESP8266 EEPROM: ${state.deviceStatus.syncedAlarmCount} active · RTC retained"
                        } else if (state.alarms.isNotEmpty()) {
                            "Phone AlarmManager active · ESP8266 sync queued"
                        } else {
                            "Stored on ESP8266 EEPROM until deleted"
                        },
                        color = if (state.isEspAlarmSynced) StatusGreen else InkMuted,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Medium
                    )
                }
                Surface(
                    shape = RoundedCornerShape(16.dp),
                    color = WarmGold,
                    modifier = Modifier.clickable { onNavigate(AppPage.AddAlarm) }
                ) {
                    Text(
                        text = "+ Set Alarm",
                        color = InkDark,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.Bold,
                        modifier = Modifier.padding(horizontal = 12.dp, vertical = 6.dp)
                    )
                }
            }
        }

        if (state.alarms.isEmpty()) {
            item {
                Surface(shape = RoundedCornerShape(24.dp), color = SoftCard, modifier = Modifier.fillMaxWidth()) {
                    Text(
                        text = "No RTC alarms yet. Tap + below to choose a medicine, set multiple times, and add skip dates.",
                        color = InkMuted,
                        fontSize = 13.sp,
                        modifier = Modifier.padding(16.dp)
                    )
                }
            }
        } else {
            itemsIndexed(
                items = state.alarms,
                key = { idx, alm -> "alm_${alm.id}_$idx" }
            ) { _, alarm ->
                Surface(shape = RoundedCornerShape(26.dp), color = SoftCard, modifier = Modifier.fillMaxWidth()) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(14.dp),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.weight(1f)) {
                            Box(
                                modifier = Modifier
                                    .size(44.dp)
                                    .clip(CircleShape)
                                    .background(Color.White),
                                contentAlignment = Alignment.Center
                            ) {
                                Icon(Icons.Rounded.Schedule, contentDescription = null, tint = ForestTeal)
                            }
                            Spacer(Modifier.width(12.dp))
                            Column {
                                Text(
                                    text = "Slot ${alarm.slotNumber} · ${alarm.medicineName} (${alarm.quantity})",
                                    fontWeight = FontWeight.Bold,
                                    color = InkDark,
                                    fontSize = 14.sp
                                )
                                Text(
                                    text = alarm.times.joinToString(" · ") { format12h(it) },
                                    fontSize = 12.sp,
                                    color = ForestTeal,
                                    fontWeight = FontWeight.SemiBold
                                )
                                val countdownText = formatAlarmCountdown(alarm, nowMs)
                                Surface(
                                    shape = RoundedCornerShape(8.dp),
                                    color = if (alarm.enabled) Color.White else Color(0xFFE5E7EB),
                                    modifier = Modifier.padding(top = 3.dp)
                                ) {
                                    Text(
                                        text = countdownText,
                                        fontSize = 10.sp,
                                        fontWeight = FontWeight.Bold,
                                        color = if (alarm.enabled) StatusGreen else InkMuted,
                                        modifier = Modifier.padding(horizontal = 7.dp, vertical = 2.dp)
                                    )
                                }
                                if (alarm.skipDates.isNotEmpty()) {
                                    Text(
                                        text = "Skip: ${alarm.skipDates.joinToString(", ")}",
                                        fontSize = 11.sp,
                                        color = StatusRed
                                    )
                                }
                            }
                        }
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            MediKitIconSwitch(
                                checked = alarm.enabled,
                                icon = Icons.Rounded.Notifications,
                                onCheckedChange = { onToggleAlarm(alarm.id, it) }
                            )
                            IconButton(onClick = { onDeleteAlarm(alarm.id) }) {
                                Icon(Icons.Rounded.Delete, contentDescription = "Delete alarm", tint = InkMuted)
                            }
                        }
                    }
                }
            }
        }

        // 9. Real-Time Pill Drop Logs
        item {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(top = 4.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    text = "Real-Time Pill Drop Logs",
                    color = InkDark,
                    fontSize = 18.sp,
                    fontWeight = FontWeight.Bold
                )
                Surface(shape = RoundedCornerShape(14.dp), color = SoftCard) {
                    Text(
                        text = "${state.history.size} logs",
                        color = ForestTeal,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.Bold,
                        modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp)
                    )
                }
            }
        }

        if (state.history.isEmpty()) {
            item {
                Surface(shape = RoundedCornerShape(24.dp), color = SoftCard, modifier = Modifier.fillMaxWidth()) {
                    Text(
                        text = "No pills dropped yet. Real-time RTC alarm drops and manual drops appear here.",
                        color = InkMuted,
                        fontSize = 13.sp,
                        modifier = Modifier.padding(16.dp)
                    )
                }
            }
        } else {
            itemsIndexed(
                items = state.history.take(15),
                key = { idx, ev -> "log_${ev.id}_$idx" }
            ) { _, ev ->
                Surface(shape = RoundedCornerShape(26.dp), color = SoftCard, modifier = Modifier.fillMaxWidth()) {
                    Row(
                        modifier = Modifier.padding(14.dp),
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Box(
                            modifier = Modifier
                                .size(44.dp)
                                .clip(CircleShape)
                                .background(WarmGold),
                            contentAlignment = Alignment.Center
                        ) {
                            Icon(Icons.Rounded.Check, contentDescription = null, tint = InkDark)
                        }
                        Spacer(Modifier.width(12.dp))
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = "Slot ${ev.slotNumber} · ${ev.medicineName}",
                                fontWeight = FontWeight.Bold,
                                color = InkDark,
                                fontSize = 14.sp
                            )
                            Text(
                                text = "${if (ev.source == "rtc_alarm") "RTC Alarm" else "Manual"} · ${ev.dispensedQty} given · ${formatTimestampMs(ev.timestampMs)}",
                                fontSize = 11.sp,
                                color = InkMuted
                            )
                        }
                        Text(
                            text = ev.status.uppercase(Locale.US),
                            fontSize = 11.sp,
                            fontWeight = FontWeight.Bold,
                            color = if (ev.status.equals("completed", ignoreCase = true)) ForestTeal else StatusRed
                        )
                    }
                }
            }
        }
    }

    editingSlot?.let { target ->
        EditSlotDialog(
            slot = target,
            onDismiss = { editingSlot = null },
            onSave = { name, dosage, filled ->
                onSaveSlot(target.slotNumber, name, dosage, filled)
                editingSlot = null
            }
        )
    }
}

@Composable
private fun AnalyticsMiniPill(
    label: String,
    value: String,
    modifier: Modifier = Modifier
) {
    Surface(
        shape = RoundedCornerShape(18.dp),
        color = MutedTeal,
        modifier = modifier
    ) {
        Column(
            modifier = Modifier.padding(horizontal = 10.dp, vertical = 8.dp),
            horizontalAlignment = Alignment.CenterHorizontally
        ) {
            Text(value, color = Color.White, fontSize = 17.sp, fontWeight = FontWeight.Bold)
            Text(label, color = Color(0xFFC4D3D0), fontSize = 11.sp)
        }
    }
}

@Composable
private fun PortraitAvatar(modifier: Modifier = Modifier) {
    Canvas(
        modifier = modifier
            .clip(CircleShape)
            .background(Color(0xFFF6E3D3))
    ) {
        val w = size.width
        val h = size.height
        drawCircle(
            color = Color(0xFFB5545D),
            radius = w * 0.42f,
            center = Offset(w * 0.5f, h * 0.96f)
        )
        drawCircle(
            color = Color(0xFFE7B697),
            radius = w * 0.24f,
            center = Offset(w * 0.5f, h * 0.46f)
        )
        drawArc(
            color = Color(0xFF3E2924),
            startAngle = 190f,
            sweepAngle = 160f,
            useCenter = true,
            topLeft = Offset(w * 0.25f, h * 0.16f),
            size = Size(w * 0.5f, h * 0.36f)
        )
    }
}

@Composable
private fun CircleArrowButton(
    icon: ImageVector,
    onClick: () -> Unit
) {
    Box(
        modifier = Modifier
            .size(30.dp)
            .clip(CircleShape)
            .border(1.dp, Color(0xFFE0E4E8), CircleShape)
            .clickable { onClick() },
        contentAlignment = Alignment.Center
    ) {
        Icon(icon, contentDescription = null, tint = InkDark, modifier = Modifier.size(18.dp))
    }
}

@Composable
private fun ToTakeDoseCard(
    alarm: MedicineAlarm,
    slot: DispenserSlot,
    defaultPeekGold: Boolean,
    onDropNow: () -> Unit,
    onDeleteAlarm: () -> Unit
) {
    var revealed by remember(alarm.id, defaultPeekGold) { mutableStateOf(defaultPeekGold) }
    val endPadding by animateDpAsState(
        targetValue = if (revealed) 112.dp else 0.dp,
        label = "doseCardReveal"
    )

    Box(
        modifier = Modifier
            .fillMaxWidth()
            .height(106.dp),
        contentAlignment = Alignment.CenterStart
    ) {
        if (endPadding > 0.dp) {
            Row(
                modifier = Modifier
                    .fillMaxSize()
                    .padding(start = 38.dp)
                    .clip(RoundedCornerShape(34.dp))
                    .background(WarmGold)
                    .padding(end = 12.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.End),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Box(
                    modifier = Modifier
                        .size(38.dp)
                        .clip(CircleShape)
                        .background(StatusRedBg)
                        .clickable {
                            onDeleteAlarm()
                            revealed = false
                        },
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = Icons.Rounded.Delete,
                        contentDescription = "Delete alarm",
                        tint = StatusRed,
                        modifier = Modifier.size(20.dp)
                    )
                }
                Box(
                    modifier = Modifier
                        .size(38.dp)
                        .clip(CircleShape)
                        .background(ForestTeal)
                        .clickable {
                            onDropNow()
                            revealed = false
                        },
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        imageVector = Icons.Rounded.Check,
                        contentDescription = "Drop dose now",
                        tint = Color.White,
                        modifier = Modifier.size(20.dp)
                    )
                }
            }
        }

        Box(
            modifier = Modifier
                .fillMaxSize()
                .padding(end = endPadding)
                .pointerInput(alarm.id) {
                    detectHorizontalDragGestures { _, dragAmount ->
                        if (dragAmount < -12f) revealed = true
                        else if (dragAmount > 12f) revealed = false
                    }
                },
            contentAlignment = Alignment.CenterStart
        ) {
            Row(
                modifier = Modifier
                    .fillMaxSize()
                    .padding(start = if (revealed) 28.dp else 0.dp)
                    .clip(RoundedCornerShape(34.dp))
                    .background(SoftCard)
                    .clickable { revealed = !revealed }
                    .padding(start = if (revealed) 56.dp else 94.dp, end = 22.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text(
                        text = "Slot ${slot.slotNumber} · ${if (slot.filled) "Loaded" else "Empty"} · ${alarm.quantity} pill(s)",
                        color = InkMuted,
                        fontSize = 12.sp,
                        maxLines = 1
                    )
                    Spacer(Modifier.height(3.dp))
                    Text(
                        text = if (slot.dosage.isNotBlank()) "${slot.displayName}, ${slot.dosage}" else slot.displayName,
                        color = InkDark,
                        fontSize = 16.sp,
                        fontWeight = FontWeight.Bold,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                    Spacer(Modifier.height(4.dp))
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(
                            Icons.Rounded.Schedule,
                            contentDescription = null,
                            tint = InkDark,
                            modifier = Modifier.size(14.dp)
                        )
                        Spacer(Modifier.width(5.dp))
                        Text(
                            text = alarm.times.joinToString(", ") { format12h(it) },
                            color = InkDark,
                            fontSize = 13.sp,
                            fontWeight = FontWeight.Bold,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                }
            }

            Box(
                modifier = Modifier
                    .padding(start = if (revealed) 0.dp else 14.dp)
                    .size(76.dp)
                    .clip(CircleShape)
                    .background(Color.White),
                contentAlignment = Alignment.Center
            ) {
                Box(
                    modifier = Modifier
                        .size(66.dp)
                        .clip(CircleShape)
                        .background(if (revealed) SoftCard else Color.White),
                    contentAlignment = Alignment.Center
                ) {
                    PillArtwork(
                        isTablet = slot.slotNumber % 2 == 0,
                        accentColor = medAccentColor(slot.slotNumber),
                        modifier = Modifier.size(38.dp)
                    )
                }
            }
        }
    }
}

@Composable
private fun PillArtwork(
    isTablet: Boolean,
    accentColor: Color,
    modifier: Modifier = Modifier
) {
    Canvas(modifier = modifier) {
        if (isTablet) {
            val r = size.minDimension * 0.42f
            drawCircle(color = Color(0xFFE0E5EA), radius = r, center = Offset(center.x + 2f, center.y + 3f))
            drawCircle(color = Color.White, radius = r)
            drawCircle(color = Color(0xFFD5DCE2), radius = r, style = Stroke(width = 1.5.dp.toPx()))
            drawLine(
                color = Color(0xFFBAC3CA),
                start = Offset(center.x - r * 0.65f, center.y),
                end = Offset(center.x + r * 0.65f, center.y),
                strokeWidth = 2.dp.toPx(),
                cap = StrokeCap.Round
            )
        } else {
            rotate(degrees = -42f) {
                val w = size.width * 0.44f
                val h = size.height * 0.84f
                val left = center.x - w / 2f
                val top = center.y - h / 2f
                drawRoundRect(
                    color = accentColor,
                    topLeft = Offset(left, top),
                    size = Size(w, h * 0.56f),
                    cornerRadius = CornerRadius(w / 2f)
                )
                drawRoundRect(
                    color = Color(0xFFF6F7F9),
                    topLeft = Offset(left, top + h * 0.44f),
                    size = Size(w, h * 0.56f),
                    cornerRadius = CornerRadius(w / 2f)
                )
                drawRoundRect(
                    color = Color(0xFFD8DEE4),
                    topLeft = Offset(left, top),
                    size = Size(w, h),
                    cornerRadius = CornerRadius(w / 2f),
                    style = Stroke(width = 1.dp.toPx())
                )
            }
        }
    }
}

// -----------------------------------------------------------------------------
// Bottom Navigation Bar (EXACT Original Flowing Liquid Water-Drop & Wave Motion)
// -----------------------------------------------------------------------------
@Composable
private fun CurvedBottomBar(
    activePage: AppPage,
    onSelectPage: (AppPage) -> Unit
) {
    val tabCount = 3f
    val targetFraction = (activePage.ordinal + 0.5f) / tabCount
    val headFraction by animateFloatAsState(
        targetValue = targetFraction,
        animationSpec = spring(dampingRatio = 0.84f, stiffness = 780f),
        label = "waterDomeHead"
    )
    val tailFraction by animateFloatAsState(
        targetValue = targetFraction,
        animationSpec = spring(dampingRatio = 0.74f, stiffness = 340f),
        label = "waterDomeTail"
    )

    var previousPage by remember { mutableStateOf(activePage) }
    val waveAnim = remember { Animatable(1f) }

    LaunchedEffect(activePage) {
        if (activePage != previousPage) {
            previousPage = activePage
            waveAnim.snapTo(0f)
            waveAnim.animateTo(
                targetValue = 1f,
                animationSpec = tween(durationMillis = 340, easing = FastOutSlowInEasing)
            )
        }
    }

    Box(
        modifier = Modifier
            .fillMaxWidth()
            .background(Color.White)
            .navigationBarsPadding()
            .height(64.dp)
            .clipToBounds()
    ) {
        Canvas(modifier = Modifier.fillMaxSize()) {
            val w = size.width
            val h = size.height
            val tabWidth = w / tabCount
            val settlePeakY = 7.dp.toPx()

            drawLine(
                color = ForestTeal.copy(alpha = 0.08f),
                start = Offset(0f, 1.dp.toPx()),
                end = Offset(w, 1.dp.toPx()),
                strokeWidth = 1.dp.toPx()
            )

            val headX = w * headFraction
            val tailX = w * tailFraction
            val spread = abs(headX - tailX)
            val motion = (spread / (tabWidth * 0.65f)).coerceIn(0f, 1f)
            val baseDomeW = tabWidth * 1.35f

            if (motion <= 0.005f) {
                val startX = headX - baseDomeW / 2f
                val endX = headX + baseDomeW / 2f
                val domePath = Path().apply {
                    moveTo(startX, h)
                    cubicTo(
                        startX + baseDomeW * 0.24f, h,
                        headX - baseDomeW * 0.29f, settlePeakY,
                        headX, settlePeakY
                    )
                    cubicTo(
                        headX + baseDomeW * 0.29f, settlePeakY,
                        endX - baseDomeW * 0.24f, h,
                        endX, h
                    )
                    close()
                }
                drawPath(domePath, color = ForestTeal)
            } else {
                val moveDir = if (headX >= tailX) 1f else -1f
                val wavePhase = (waveAnim.value * 2.5f * PI).toFloat()
                val leftBase = min(headX, tailX) - baseDomeW * 0.50f
                val rightBase = max(headX, tailX) + baseDomeW * 0.50f

                // 1. Secondary translucent water wave trailing & oscillating behind the drop
                val trailCrestX = (tailX * 0.62f + headX * 0.38f) -
                    moveDir * 10.dp.toPx() * motion +
                    cos(wavePhase) * 8.dp.toPx() * motion
                val trailLeft = min(leftBase - 14.dp.toPx() * motion, trailCrestX - baseDomeW * 0.52f)
                val trailRight = max(rightBase + 14.dp.toPx() * motion, trailCrestX + baseDomeW * 0.52f)
                val trailLeftSpan = (trailCrestX - trailLeft).coerceAtLeast(1f)
                val trailRightSpan = (trailRight - trailCrestX).coerceAtLeast(1f)
                val trailPeakY = (settlePeakY + 3.dp.toPx() + 3.5.dp.toPx() * cos(wavePhase) * motion)
                    .coerceAtLeast(settlePeakY)

                val trailPath = Path().apply {
                    moveTo(trailLeft, h)
                    cubicTo(
                        trailLeft + trailLeftSpan * 0.46f, h,
                        trailCrestX - trailLeftSpan * 0.56f, trailPeakY,
                        trailCrestX, trailPeakY
                    )
                    cubicTo(
                        trailCrestX + trailRightSpan * 0.56f, trailPeakY,
                        trailRight - trailRightSpan * 0.46f, h,
                        trailRight, h
                    )
                    close()
                }
                drawPath(trailPath, color = MutedTeal.copy(alpha = 0.28f * motion))

                // 2. Primary stretched liquid wave body gliding to clicked tab
                val crestX = (headX * 0.68f + tailX * 0.32f) + sin(wavePhase) * 6.dp.toPx() * motion
                val leftSpan = (crestX - leftBase).coerceAtLeast(1f)
                val rightSpan = (rightBase - crestX).coerceAtLeast(1f)
                val peakY = (settlePeakY + 8.dp.toPx() * motion + 2.5.dp.toPx() * sin(wavePhase) * motion)
                    .coerceAtLeast(settlePeakY)

                val domePath = Path().apply {
                    moveTo(leftBase, h)
                    cubicTo(
                        leftBase + leftSpan * 0.48f, h,
                        crestX - leftSpan * 0.58f, peakY,
                        crestX, peakY
                    )
                    cubicTo(
                        crestX + rightSpan * 0.58f, peakY,
                        rightBase - rightSpan * 0.48f, h,
                        rightBase, h
                    )
                    close()
                }
                drawPath(domePath, color = ForestTeal)

                // 3. Small trailing water droplets that pinch off & merge back into the dome
                val dropAlpha = (motion * 0.9f).coerceIn(0f, 1f)
                val drop1X = tailX - moveDir * (20.dp.toPx() * motion + 4.dp.toPx() * sin(wavePhase))
                val drop1Y = (h - 20.dp.toPx() - 4.dp.toPx() * abs(sin(wavePhase)))
                    .coerceIn(10.dp.toPx(), h - 6.dp.toPx())
                drawCircle(
                    color = ForestTeal.copy(alpha = dropAlpha),
                    radius = (4.5.dp.toPx() * motion).coerceAtLeast(0.1f),
                    center = Offset(drop1X, drop1Y)
                )

                val drop2X = tailX - moveDir * (34.dp.toPx() * motion + 5.dp.toPx() * cos(wavePhase))
                val drop2Y = (h - 12.dp.toPx() - 3.dp.toPx() * abs(cos(wavePhase)))
                    .coerceIn(12.dp.toPx(), h - 4.dp.toPx())
                drawCircle(
                    color = MutedTeal.copy(alpha = dropAlpha * 0.75f),
                    radius = (3.dp.toPx() * motion).coerceAtLeast(0.1f),
                    center = Offset(drop2X, drop2Y)
                )
            }
        }

        Row(
            modifier = Modifier.fillMaxSize(),
            verticalAlignment = Alignment.CenterVertically
        ) {
            BottomNavIcon(
                icon = Icons.Rounded.Home,
                label = "Home",
                selected = activePage == AppPage.Home,
                modifier = Modifier.weight(1f),
                onClick = { onSelectPage(AppPage.Home) }
            )
            BottomNavIcon(
                icon = Icons.Rounded.Add,
                label = "Set Alarm",
                selected = activePage == AppPage.AddAlarm,
                iconSize = 27.dp,
                modifier = Modifier.weight(1f),
                onClick = { onSelectPage(AppPage.AddAlarm) }
            )
            BottomNavIcon(
                icon = Icons.Rounded.Settings,
                label = "Settings",
                selected = activePage == AppPage.Settings,
                modifier = Modifier.weight(1f),
                onClick = { onSelectPage(AppPage.Settings) }
            )
        }
    }
}

@Composable
private fun BottomNavIcon(
    icon: ImageVector,
    label: String,
    selected: Boolean,
    modifier: Modifier = Modifier,
    iconSize: Dp = 24.dp,
    onClick: () -> Unit
) {
    val iconColor by animateColorAsState(
        targetValue = if (selected) Color.White else InkMuted,
        animationSpec = tween(durationMillis = 160),
        label = "navIconColor"
    )
    val iconOffsetY by animateDpAsState(
        targetValue = if (selected) (-1).dp else 2.dp,
        animationSpec = spring(dampingRatio = 0.85f, stiffness = 600f),
        label = "navIconOffsetY"
    )
    val dotColor by animateColorAsState(
        targetValue = if (selected) WarmGold else Color.Transparent,
        animationSpec = tween(durationMillis = 150),
        label = "navDotColor"
    )

    Column(
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.Center,
        modifier = modifier
            .fillMaxHeight()
            .clickable(
                interactionSource = remember { MutableInteractionSource() },
                indication = null,
                onClick = onClick
            )
            .offset(y = iconOffsetY)
    ) {
        Icon(
            imageVector = icon,
            contentDescription = label,
            tint = iconColor,
            modifier = Modifier.size(iconSize)
        )
        Spacer(Modifier.height(3.dp))
        Box(
            modifier = Modifier
                .size(width = if (selected) 10.dp else 4.dp, height = 4.dp)
                .clip(CircleShape)
                .background(dotColor)
        )
    }
}

// -----------------------------------------------------------------------------
// Screen 3 (+ Tab): Set Alarm for Any of the 8 Customizable Slots
// -----------------------------------------------------------------------------
@OptIn(ExperimentalMaterial3Api::class)
@Composable
private fun AddAlarmScreen(
    slots: List<DispenserSlot>,
    onBack: () -> Unit,
    onSaveAlarm: (Int, List<String>, Int, List<String>, Boolean) -> Unit
) {
    var selectedSlotNumber by remember { mutableIntStateOf(1) }
    var quantity by remember { mutableIntStateOf(1) }
    var showClockPicker by remember { mutableStateOf(false) }
    val selectedTimes = remember { mutableStateListOf<String>() }
    var notifyEnabled by remember { mutableStateOf(true) }
    var customSkipDate by remember { mutableStateOf("") }
    val skipDates = remember { mutableStateListOf<String>() }

    val selectedSlot = slots.firstOrNull { it.slotNumber == selectedSlotNumber } ?: slots.first()
    val matchingLoadedCount = remember(slots, selectedSlot) {
        if (!selectedSlot.isAssigned) 1
        else slots.count { it.filled && it.name.equals(selectedSlot.name, ignoreCase = true) }.coerceAtLeast(1)
    }
    if (quantity > matchingLoadedCount) quantity = matchingLoadedCount
    val nextDays = remember { buildNextSevenDates() }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(Color.White)
            .verticalScroll(rememberScrollState())
    ) {
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .background(
                    color = ForestTeal,
                    shape = RoundedCornerShape(bottomStart = 34.dp, bottomEnd = 34.dp)
                )
        ) {
            Column(
                horizontalAlignment = Alignment.CenterHorizontally,
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(top = 12.dp, bottom = 34.dp)
            ) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(horizontal = 16.dp),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    IconButton(onClick = onBack) {
                        Icon(Icons.AutoMirrored.Rounded.ArrowBack, contentDescription = "Back", tint = Color.White)
                    }
                    Column(horizontalAlignment = Alignment.CenterHorizontally) {
                        Text(
                            text = "Slot $selectedSlotNumber of 8",
                            color = WarmGold,
                            fontSize = 12.sp,
                            fontWeight = FontWeight.Bold
                        )
                        Text(
                            text = selectedSlot.displayName,
                            color = Color.White,
                            fontSize = 18.sp,
                            fontWeight = FontWeight.Bold,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    }
                    Spacer(Modifier.width(36.dp))
                }

                Spacer(Modifier.height(14.dp))
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    val prevSlot = if (selectedSlotNumber == 1) 8 else selectedSlotNumber - 1
                    val nextSlot = if (selectedSlotNumber == 8) 1 else selectedSlotNumber + 1
                    Box(
                        modifier = Modifier
                            .offset(x = (-32).dp)
                            .size(88.dp)
                            .clip(CircleShape)
                            .background(Color(0xFFC2D4D1))
                            .clickable { selectedSlotNumber = prevSlot },
                        contentAlignment = Alignment.Center
                    ) {
                        PillArtwork(prevSlot % 2 == 0, Color.White, Modifier.size(38.dp))
                    }

                    Box(
                        modifier = Modifier
                            .size(146.dp)
                            .clip(CircleShape)
                            .background(medAccentColor(selectedSlotNumber)),
                        contentAlignment = Alignment.Center
                    ) {
                        PillArtwork(
                            isTablet = selectedSlotNumber % 2 == 0,
                            accentColor = Color(0xFFE7EAEE),
                            modifier = Modifier.size(82.dp)
                        )
                    }

                    Box(
                        modifier = Modifier
                            .offset(x = 32.dp)
                            .size(88.dp)
                            .clip(CircleShape)
                            .background(Color(0xFFB3CCC8))
                            .clickable { selectedSlotNumber = nextSlot },
                        contentAlignment = Alignment.Center
                    ) {
                        PillArtwork(nextSlot % 2 == 0, Color.White, Modifier.size(38.dp))
                    }
                }
            }

            Canvas(
                modifier = Modifier
                    .align(Alignment.BottomCenter)
                    .width(66.dp)
                    .height(20.dp)
            ) {
                val notchPath = Path().apply {
                    moveTo(0f, size.height)
                    cubicTo(
                        size.width * 0.25f, size.height,
                        size.width * 0.28f, 0f,
                        size.width * 0.5f, 0f
                    )
                    cubicTo(
                        size.width * 0.72f, 0f,
                        size.width * 0.75f, size.height,
                        size.width, size.height
                    )
                    close()
                }
                drawPath(notchPath, color = Color.White)
            }
        }

        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 22.dp, vertical = 20.dp),
            verticalArrangement = Arrangement.spacedBy(16.dp)
        ) {
            // 1. 8-Slot Compartment Selector (2 x 4 grid)
            Text("Select Slot (1–8)", color = InkDark, fontWeight = FontWeight.Bold, fontSize = 16.sp)
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                listOf(slots.take(4), slots.drop(4).take(4)).forEach { rowSlots ->
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        rowSlots.forEach { slot ->
                            val selected = selectedSlotNumber == slot.slotNumber
                            Surface(
                                shape = RoundedCornerShape(18.dp),
                                color = if (selected) ForestTeal else SoftCard,
                                modifier = Modifier
                                    .weight(1f)
                                    .clickable { selectedSlotNumber = slot.slotNumber }
                            ) {
                                Column(
                                    modifier = Modifier.padding(horizontal = 8.dp, vertical = 10.dp),
                                    verticalArrangement = Arrangement.spacedBy(2.dp),
                                    horizontalAlignment = Alignment.CenterHorizontally
                                ) {
                                    Text(
                                        text = "Slot ${slot.slotNumber}",
                                        color = if (selected) WarmGold else InkMuted,
                                        fontSize = 10.sp,
                                        fontWeight = FontWeight.Bold
                                    )
                                    Text(
                                        text = if (slot.isAssigned) slot.name else "Empty",
                                        color = if (selected) Color.White else if (slot.isAssigned) InkDark else InkMuted,
                                        fontSize = 12.sp,
                                        fontWeight = FontWeight.Bold,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis
                                    )
                                    Text(
                                        text = if (slot.filled) "Loaded" else "Unloaded",
                                        color = if (selected) Color(0xFFD0E0DD) else if (slot.filled) ForestTeal else InkMuted,
                                        fontSize = 9.sp,
                                        fontWeight = FontWeight.SemiBold
                                    )
                                }
                            }
                        }
                    }
                }
            }

            // 2. Quantity to Dispense
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(22.dp))
                    .background(SoftCard)
                    .padding(horizontal = 16.dp, vertical = 12.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Column(modifier = Modifier.weight(1f)) {
                    Text("Quantity per Alarm", color = InkDark, fontWeight = FontWeight.Bold, fontSize = 15.sp)
                    Text(
                        text = if (matchingLoadedCount > 1) "$matchingLoadedCount matching loaded slots"
                        else "Primary compartment: Slot $selectedSlotNumber",
                        color = InkMuted,
                        fontSize = 11.sp
                    )
                }
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    modifier = Modifier
                        .clip(RoundedCornerShape(16.dp))
                        .background(Color.White)
                        .padding(horizontal = 8.dp, vertical = 4.dp)
                ) {
                    Text(
                        "-",
                        fontWeight = FontWeight.Bold,
                        fontSize = 18.sp,
                        modifier = Modifier
                            .clickable { if (quantity > 1) quantity-- }
                            .padding(horizontal = 10.dp)
                    )
                    Text("$quantity / $matchingLoadedCount", fontWeight = FontWeight.Bold, fontSize = 14.sp, color = ForestTeal)
                    Text(
                        "+",
                        fontWeight = FontWeight.Bold,
                        fontSize = 18.sp,
                        modifier = Modifier
                            .clickable { if (quantity < matchingLoadedCount) quantity++ }
                            .padding(horizontal = 10.dp)
                    )
                }
            }

            // 3. Multiple Alarm Times (Clock Picker with AM/PM — no pre-assigned presets)
            Text("Alarm Times", color = InkDark, fontWeight = FontWeight.Bold, fontSize = 16.sp)
            Button(
                onClick = { showClockPicker = true },
                shape = RoundedCornerShape(22.dp),
                colors = ButtonDefaults.buttonColors(containerColor = WarmGold, contentColor = InkDark),
                modifier = Modifier
                    .fillMaxWidth()
                    .height(52.dp)
            ) {
                Icon(Icons.Rounded.Schedule, contentDescription = null, modifier = Modifier.size(20.dp))
                Spacer(Modifier.width(8.dp))
                Text("Pick Time on Clock (AM / PM)", fontWeight = FontWeight.Bold, fontSize = 14.sp)
            }

            if (selectedTimes.isEmpty()) {
                Surface(
                    shape = RoundedCornerShape(16.dp),
                    color = SoftCard,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Text(
                        text = "No time added yet. Tap the clock button above to choose AM/PM.",
                        color = InkMuted,
                        fontSize = 12.sp,
                        modifier = Modifier.padding(horizontal = 14.dp, vertical = 10.dp)
                    )
                }
            } else {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .horizontalScroll(rememberScrollState()),
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    selectedTimes.sorted().forEach { t ->
                        Surface(shape = RoundedCornerShape(14.dp), color = ForestTeal) {
                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                modifier = Modifier.padding(horizontal = 12.dp, vertical = 7.dp)
                            ) {
                                Text(format12h(t), color = Color.White, fontSize = 13.sp, fontWeight = FontWeight.Bold)
                                Spacer(Modifier.width(6.dp))
                                Icon(
                                    Icons.Rounded.Close,
                                    contentDescription = "Remove",
                                    tint = WarmGold,
                                    modifier = Modifier
                                        .size(15.dp)
                                        .clickable { selectedTimes.remove(t) }
                                )
                            }
                        }
                    }
                }
            }

            if (showClockPicker) {
                val nowCal = Calendar.getInstance()
                val pickerState = rememberTimePickerState(
                    initialHour = nowCal.get(Calendar.HOUR_OF_DAY),
                    initialMinute = nowCal.get(Calendar.MINUTE),
                    is24Hour = false
                )
                AlertDialog(
                    onDismissRequest = { showClockPicker = false },
                    title = { Text("Select Alarm Time", fontWeight = FontWeight.Bold) },
                    text = {
                        Box(
                            modifier = Modifier.fillMaxWidth(),
                            contentAlignment = Alignment.Center
                        ) {
                            TimePicker(state = pickerState)
                        }
                    },
                    confirmButton = {
                        Button(
                            onClick = {
                                val formatted = String.format(Locale.US, "%02d:%02d", pickerState.hour, pickerState.minute)
                                if (formatted !in selectedTimes) {
                                    selectedTimes.add(formatted)
                                }
                                showClockPicker = false
                            },
                            colors = ButtonDefaults.buttonColors(containerColor = ForestTeal)
                        ) {
                            Text("Add Time", color = Color.White, fontWeight = FontWeight.Bold)
                        }
                    },
                    dismissButton = {
                        TextButton(onClick = { showClockPicker = false }) {
                            Text("Cancel")
                        }
                    }
                )
            }

            // 4. Signature Notification Bell Toggle
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text("Alarm & Phone Notification", color = InkDark, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                MediKitIconSwitch(
                    checked = notifyEnabled,
                    icon = Icons.Rounded.Notifications,
                    onCheckedChange = { notifyEnabled = it }
                )
            }

            // 5. Skip Dates ("Won't Dispense") — Signature Vertical-Oval Pills!
            Row(verticalAlignment = Alignment.CenterVertically) {
                Icon(Icons.Rounded.EventBusy, contentDescription = null, tint = StatusRed, modifier = Modifier.size(18.dp))
                Spacer(Modifier.width(6.dp))
                Text("Skip Dates (Won't Dispense)", color = InkDark, fontWeight = FontWeight.Bold, fontSize = 16.sp)
            }
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .horizontalScroll(rememberScrollState()),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                nextDays.forEach { (dayNum, wkName, ymd) ->
                    val skipped = ymd in skipDates
                    Column(
                        modifier = Modifier
                            .width(58.dp)
                            .height(94.dp)
                            .clip(RoundedCornerShape(28.dp))
                            .background(if (skipped) ForestTeal else SoftCard)
                            .clickable {
                                if (skipped) skipDates.remove(ymd) else skipDates.add(ymd)
                            }
                            .padding(vertical = 10.dp),
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.SpaceBetween
                    ) {
                        Column(horizontalAlignment = Alignment.CenterHorizontally) {
                            Text(
                                text = dayNum,
                                color = if (skipped) Color.White else InkDark,
                                fontSize = 14.sp,
                                fontWeight = FontWeight.Bold
                            )
                            Text(
                                text = wkName,
                                color = if (skipped) Color(0xFFB5C7C4) else InkMuted,
                                fontSize = 11.sp
                            )
                        }
                        Box(
                            modifier = Modifier
                                .size(30.dp)
                                .clip(CircleShape)
                                .background(if (skipped) WarmGold else Color.White),
                            contentAlignment = Alignment.Center
                        ) {
                            Icon(
                                imageVector = if (skipped) Icons.Rounded.Close else Icons.Rounded.Check,
                                contentDescription = null,
                                tint = if (skipped) InkDark else Color(0xFFC2C9CE),
                                modifier = Modifier.size(16.dp)
                            )
                        }
                    }
                }
            }

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(10.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                TextField(
                    value = customSkipDate,
                    onValueChange = { customSkipDate = it },
                    label = { Text("Skip Date (YYYY-MM-DD)") },
                    placeholder = { Text("2026-12-05") },
                    shape = RoundedCornerShape(20.dp),
                    colors = TextFieldDefaults.colors(
                        focusedContainerColor = SoftCard,
                        unfocusedContainerColor = SoftCard,
                        focusedIndicatorColor = Color.Transparent,
                        unfocusedIndicatorColor = Color.Transparent
                    ),
                    modifier = Modifier.weight(1f),
                    singleLine = true
                )
                Button(
                    onClick = {
                        val d = customSkipDate.trim()
                        if (DispenserViewModel.isValidDateYmd(d) && d !in skipDates) {
                            skipDates.add(d)
                            customSkipDate = ""
                        }
                    },
                    shape = RoundedCornerShape(20.dp),
                    colors = ButtonDefaults.buttonColors(containerColor = WarmGold, contentColor = InkDark),
                    modifier = Modifier.height(52.dp)
                ) {
                    Text("Skip", fontWeight = FontWeight.Bold)
                }
            }

            Spacer(Modifier.height(4.dp))
            Button(
                onClick = {
                    onSaveAlarm(
                        selectedSlotNumber,
                        selectedTimes.toList(),
                        quantity,
                        skipDates.toList(),
                        notifyEnabled
                    )
                },
                enabled = selectedTimes.isNotEmpty(),
                shape = RoundedCornerShape(28.dp),
                colors = ButtonDefaults.buttonColors(containerColor = ForestTeal),
                modifier = Modifier
                    .fillMaxWidth()
                    .height(54.dp)
            ) {
                Text(
                    text = "Save Alarm · Slot $selectedSlotNumber",
                    color = Color.White,
                    fontWeight = FontWeight.Bold,
                    fontSize = 15.sp
                )
            }
        }
    }
}

// -----------------------------------------------------------------------------
// Screen 4 (Settings Tab): Hero Header + API Key + 8 Slots + Hardware Telemetry
// -----------------------------------------------------------------------------
@Composable
private fun SettingsHardwareScreen(
    state: DispenserUiState,
    onSignOut: () -> Unit,
    onCopyApiKey: () -> Unit,
    onRegenerateApiKey: () -> Unit,
    onSaveSlot: (Int, String, String, Boolean) -> Unit,
    onSetAllSlotsFilled: (Boolean) -> Unit,
    onUpdateDeviceId: (String) -> Unit,
    onSyncRtcClock: () -> Unit
) {
    var editingSlot by remember { mutableStateOf<DispenserSlot?>(null) }
    var deviceIdInput by remember(state.deviceId) { mutableStateOf(state.deviceId) }
    var showRawApiKey by remember { mutableStateOf(false) }
    var showRegenerateConfirm by remember { mutableStateOf(false) }
    val clipboard = LocalClipboardManager.current
    val online = state.isHardwareOnline

    LazyColumn(
        modifier = Modifier
            .fillMaxSize()
            .background(Color.White),
        contentPadding = PaddingValues(horizontal = 20.dp, vertical = 16.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp)
    ) {
        // 1. Exact Original Forest-Teal User Profile Hero Header Card with White Circular Cutout
        item {
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(ForestTeal, RoundedCornerShape(32.dp))
            ) {
                Column(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(start = 18.dp, end = 18.dp, top = 18.dp, bottom = 28.dp),
                    verticalArrangement = Arrangement.spacedBy(12.dp)
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Row(verticalAlignment = Alignment.CenterVertically, modifier = Modifier.weight(1f)) {
                            Box(
                                modifier = Modifier
                                    .size(56.dp)
                                    .clip(CircleShape)
                                    .background(Color.White),
                                contentAlignment = Alignment.Center
                            ) {
                                PortraitAvatar(modifier = Modifier.size(50.dp))
                            }
                            Spacer(Modifier.width(12.dp))
                            Column {
                                Text(
                                    text = state.userName.ifBlank { "MediKit User" },
                                    color = Color.White,
                                    fontSize = 18.sp,
                                    fontWeight = FontWeight.Bold
                                )
                                Text(
                                    text = state.userEmail.ifBlank { "Google Account Linked" },
                                    color = Color(0xFFC4D3D0),
                                    fontSize = 12.sp
                                )
                            }
                        }

                        Surface(
                            shape = RoundedCornerShape(18.dp),
                            color = WarmGold,
                            modifier = Modifier.clickable { onSignOut() }
                        ) {
                            Row(
                                verticalAlignment = Alignment.CenterVertically,
                                modifier = Modifier.padding(horizontal = 12.dp, vertical = 7.dp)
                            ) {
                                Icon(Icons.AutoMirrored.Rounded.Logout, contentDescription = null, tint = InkDark, modifier = Modifier.size(15.dp))
                                Spacer(Modifier.width(4.dp))
                                Text("Log Out", color = InkDark, fontWeight = FontWeight.Bold, fontSize = 12.sp)
                            }
                        }
                    }

                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Surface(shape = RoundedCornerShape(12.dp), color = MutedTeal) {
                            Text(
                                text = "Device: ${state.deviceId}",
                                color = Color.White,
                                fontSize = 11.sp,
                                modifier = Modifier.padding(horizontal = 10.dp, vertical = 4.dp)
                            )
                        }
                        Surface(shape = RoundedCornerShape(12.dp), color = MutedTeal) {
                            Text(
                                text = "8 Slots · Customizable",
                                color = WarmGold,
                                fontSize = 11.sp,
                                fontWeight = FontWeight.SemiBold,
                                modifier = Modifier.padding(horizontal = 10.dp, vertical = 4.dp)
                            )
                        }
                    }
                }

                Canvas(
                    modifier = Modifier
                        .align(Alignment.BottomCenter)
                        .width(56.dp)
                        .height(16.dp)
                ) {
                    val p = Path().apply {
                        moveTo(0f, size.height)
                        cubicTo(size.width * 0.25f, size.height, size.width * 0.28f, 0f, size.width * 0.5f, 0f)
                        cubicTo(size.width * 0.72f, 0f, size.width * 0.75f, size.height, size.width, size.height)
                        close()
                    }
                    drawPath(p, color = Color.White)
                }
            }
        }

        // 2. Exact Original API Key Management Section (Hardware-to-App Telemetry Link)
        item {
            Surface(
                shape = RoundedCornerShape(28.dp),
                color = SoftCard,
                modifier = Modifier.fillMaxWidth()
            ) {
                Column(
                    modifier = Modifier.padding(16.dp),
                    verticalArrangement = Arrangement.spacedBy(12.dp)
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Box(
                                modifier = Modifier
                                    .size(42.dp)
                                    .clip(CircleShape)
                                    .background(ForestTeal),
                                contentAlignment = Alignment.Center
                            ) {
                                Icon(
                                    Icons.Rounded.Key,
                                    contentDescription = null,
                                    tint = WarmGold,
                                    modifier = Modifier.size(20.dp)
                                )
                            }
                            Spacer(Modifier.width(10.dp))
                            Column {
                                Text(
                                    text = "API Key Management",
                                    color = InkDark,
                                    fontWeight = FontWeight.Bold,
                                    fontSize = 16.sp
                                )
                                Text(
                                    text = "Created ${formatTimestampMs(state.apiKeyCreatedAt)}",
                                    color = InkMuted,
                                    fontSize = 11.sp
                                )
                            }
                        }

                        val isActive = state.apiKeyStatus.equals("active", ignoreCase = true)
                        Surface(
                            shape = RoundedCornerShape(12.dp),
                            color = if (isActive) ForestTeal else Color(0xFFB91C1C)
                        ) {
                            Text(
                                text = state.apiKeyStatus.uppercase(Locale.US),
                                color = if (isActive) WarmGold else Color.White,
                                fontSize = 11.sp,
                                fontWeight = FontWeight.Bold,
                                modifier = Modifier.padding(horizontal = 10.dp, vertical = 4.dp)
                            )
                        }
                    }

                    Text(
                        text = "Paste this key into USER_API_KEY in SmartMedicineDispenser.ino — or type \"APIKEY <key>\" in 115200-baud Serial Monitor — so hardware syncs live and RTC status turns green.",
                        color = InkMuted,
                        fontSize = 11.sp,
                        lineHeight = 15.sp
                    )

                    // Masked Key Pill with Show / Hide Toggle
                    Surface(
                        shape = RoundedCornerShape(22.dp),
                        color = Color.White,
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(horizontal = 14.dp, vertical = 10.dp),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Text(
                                text = if (state.apiKey.isBlank()) {
                                    "Syncing..."
                                } else if (showRawApiKey) {
                                    state.apiKey
                                } else {
                                    maskApiKey(state.apiKey)
                                },
                                color = InkDark,
                                fontWeight = FontWeight.Bold,
                                fontSize = 14.sp,
                                modifier = Modifier.weight(1f)
                            )
                            IconButton(onClick = { showRawApiKey = !showRawApiKey }) {
                                Icon(
                                    imageVector = if (showRawApiKey) Icons.Rounded.VisibilityOff else Icons.Rounded.Visibility,
                                    contentDescription = if (showRawApiKey) "Hide API Key" else "Show API Key",
                                    tint = ForestTeal
                                )
                            }
                        }
                    }

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(10.dp)
                    ) {
                        Button(
                            onClick = {
                                if (state.apiKey.isNotBlank()) {
                                    clipboard.setText(AnnotatedString(state.apiKey))
                                    onCopyApiKey()
                                }
                            },
                            enabled = state.apiKey.isNotBlank(),
                            shape = RoundedCornerShape(20.dp),
                            colors = ButtonDefaults.buttonColors(containerColor = WarmGold, contentColor = InkDark),
                            modifier = Modifier.weight(1f)
                        ) {
                            Icon(Icons.Rounded.ContentCopy, contentDescription = null, modifier = Modifier.size(16.dp))
                            Spacer(Modifier.width(6.dp))
                            Text("Copy Key", fontWeight = FontWeight.Bold)
                        }

                        OutlinedButton(
                            onClick = { showRegenerateConfirm = true },
                            enabled = !state.isLoading && state.apiKey.isNotBlank(),
                            shape = RoundedCornerShape(20.dp),
                            modifier = Modifier.weight(1f)
                        ) {
                            Icon(Icons.Rounded.Refresh, contentDescription = null, tint = ForestTeal, modifier = Modifier.size(16.dp))
                            Spacer(Modifier.width(6.dp))
                            Text("Regenerate", color = ForestTeal, fontWeight = FontWeight.Bold)
                        }
                    }
                }
            }
        }

        // 3. My 8 Customizable Slots
        item {
            Surface(
                shape = RoundedCornerShape(28.dp),
                color = SoftCard,
                modifier = Modifier.fillMaxWidth()
            ) {
                Column(
                    modifier = Modifier.padding(16.dp),
                    verticalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    Text(
                        text = "My 8 Compartments (Customizable)",
                        color = InkDark,
                        fontWeight = FontWeight.Bold,
                        fontSize = 16.sp
                    )
                    Text(
                        text = "Assign any medicine to Slot 1–8. Hardware remembers each slot in EEPROM.",
                        color = InkMuted,
                        fontSize = 12.sp
                    )

                    state.slots.forEach { slot ->
                        Surface(
                            shape = RoundedCornerShape(20.dp),
                            color = Color.White,
                            modifier = Modifier.fillMaxWidth()
                        ) {
                            Row(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .padding(horizontal = 14.dp, vertical = 9.dp),
                                horizontalArrangement = Arrangement.SpaceBetween,
                                verticalAlignment = Alignment.CenterVertically
                            ) {
                                Column(modifier = Modifier.weight(1f)) {
                                    Text(
                                        text = "Slot ${slot.slotNumber} · ${slot.displayName}",
                                        color = if (slot.isAssigned) InkDark else InkMuted,
                                        fontWeight = FontWeight.Bold,
                                        fontSize = 13.sp,
                                        maxLines = 1,
                                        overflow = TextOverflow.Ellipsis
                                    )
                                    Text(
                                        text = buildString {
                                            if (slot.dosage.isNotBlank()) append("${slot.dosage} · ")
                                            append(if (slot.filled) "Loaded" else "Empty")
                                            append(" · ${slot.givenQty} given")
                                        },
                                        color = if (slot.filled) ForestTeal else InkMuted,
                                        fontSize = 11.sp,
                                        fontWeight = FontWeight.Medium
                                    )
                                }
                                Row(
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(4.dp)
                                ) {
                                    IconButton(onClick = { editingSlot = slot }) {
                                        Icon(Icons.Rounded.Edit, contentDescription = "Edit Slot ${slot.slotNumber}", tint = ForestTeal)
                                    }
                                    Surface(
                                        shape = RoundedCornerShape(12.dp),
                                        color = if (slot.filled) SoftCard else WarmGold,
                                        modifier = Modifier.clickable {
                                            onSaveSlot(slot.slotNumber, slot.name, slot.dosage, !slot.filled)
                                        }
                                    ) {
                                        Text(
                                            text = if (slot.filled) "Empty" else "Load",
                                            color = InkDark,
                                            fontSize = 11.sp,
                                            fontWeight = FontWeight.Bold,
                                            modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp)
                                        )
                                    }
                                }
                            }
                        }
                    }

                    Button(
                        onClick = { onSetAllSlotsFilled(true) },
                        shape = RoundedCornerShape(20.dp),
                        colors = ButtonDefaults.buttonColors(containerColor = ForestTeal),
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        Icon(Icons.Rounded.Refresh, contentDescription = null, tint = Color.White, modifier = Modifier.size(16.dp))
                        Spacer(Modifier.width(8.dp))
                        Text("Load All 8 Wheel Slots", color = Color.White, fontWeight = FontWeight.Bold)
                    }
                }
            }
        }

        // 3. Dispenser Link & DS3231 RTC Status Card
        item {
            Surface(
                shape = RoundedCornerShape(28.dp),
                color = SoftCard,
                modifier = Modifier.fillMaxWidth()
            ) {
                Column(
                    modifier = Modifier.padding(16.dp),
                    verticalArrangement = Arrangement.spacedBy(12.dp)
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically
                    ) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            Box(
                                modifier = Modifier
                                    .size(42.dp)
                                    .clip(CircleShape)
                                    .background(ForestTeal),
                                contentAlignment = Alignment.Center
                            ) {
                                Icon(Icons.Rounded.Router, contentDescription = null, tint = WarmGold, modifier = Modifier.size(20.dp))
                            }
                            Spacer(Modifier.width(10.dp))
                            Column {
                                Text("Hardware & RTC Link", color = InkDark, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                                Text(
                                    text = if (online && state.deviceStatus.rtcTime.isNotBlank())
                                        "RTC: ${state.deviceStatus.rtcTime}"
                                    else "Offline · Local alarms active",
                                    color = InkMuted,
                                    fontSize = 11.sp
                                )
                            }
                        }

                        Surface(
                            shape = RoundedCornerShape(12.dp),
                            color = if (online) StatusGreenBg else StatusRedBg
                        ) {
                            Text(
                                text = if (online) "ONLINE" else "OFFLINE",
                                color = if (online) StatusGreen else StatusRed,
                                fontSize = 11.sp,
                                fontWeight = FontWeight.Bold,
                                modifier = Modifier.padding(horizontal = 10.dp, vertical = 4.dp)
                            )
                        }
                    }

                    // Live Telemetry Readout received from ESP8266 via API Key
                    Surface(
                        shape = RoundedCornerShape(20.dp),
                        color = Color.White,
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        Column(
                            modifier = Modifier.padding(12.dp),
                            verticalArrangement = Arrangement.spacedBy(4.dp)
                        ) {
                            Text(
                                text = "Real-Time Hardware Display (360° + 180° Servos)",
                                color = ForestTeal,
                                fontWeight = FontWeight.Bold,
                                fontSize = 12.sp
                            )
                            Text(
                                text = "360° Rotor: Slot ${state.deviceStatus.currentSlot}/8 (${(state.deviceStatus.currentSlot - 1) * 45}°)  ·  180° Gate: ${state.deviceStatus.dispensingState}",
                                color = InkDark,
                                fontSize = 12.sp
                            )
                            Text(
                                text = "RTC Clock: ${state.deviceStatus.rtcTime.ifBlank { "Waiting for sync" }}",
                                color = InkDark,
                                fontSize = 11.sp
                            )
                            Text(
                                text = "Slot Map: ${if (state.isEspSlotsSynced) "Synced ✓" else "Pending"}  ·  Alarms: ${state.deviceStatus.syncedAlarmCount} saved" +
                                    if (state.deviceStatus.wifiRssi != 0) "  ·  ${state.deviceStatus.wifiRssi} dBm" else "",
                                color = if (state.isEspSlotsSynced && online) StatusGreen else InkMuted,
                                fontSize = 11.sp
                            )
                            if (!online) {
                                Text(
                                    text = "Tip: If Serial shows [ALIVE], make sure Cloud=OK (send APIKEY <key> in Serial Monitor).",
                                    color = StatusRed,
                                    fontSize = 10.sp,
                                    fontWeight = FontWeight.Medium
                                )
                            }
                            if (state.deviceStatus.pendingOfflineEvents > 0) {
                                Text(
                                    text = "Pending offline drop logs uploading: ${state.deviceStatus.pendingOfflineEvents}",
                                    color = StatusRed,
                                    fontSize = 11.sp,
                                    fontWeight = FontWeight.SemiBold
                                )
                            }
                        }
                    }

                    TextField(
                        value = deviceIdInput,
                        onValueChange = { deviceIdInput = it },
                        label = { Text("Dispenser Device ID") },
                        shape = RoundedCornerShape(20.dp),
                        colors = TextFieldDefaults.colors(
                            focusedContainerColor = Color.White,
                            unfocusedContainerColor = Color.White,
                            focusedIndicatorColor = Color.Transparent,
                            unfocusedIndicatorColor = Color.Transparent
                        ),
                        singleLine = true,
                        modifier = Modifier.fillMaxWidth()
                    )

                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        horizontalArrangement = Arrangement.spacedBy(10.dp)
                    ) {
                        Button(
                            onClick = { onUpdateDeviceId(deviceIdInput) },
                            shape = RoundedCornerShape(20.dp),
                            colors = ButtonDefaults.buttonColors(containerColor = WarmGold, contentColor = InkDark),
                            modifier = Modifier.weight(1f)
                        ) {
                            Text("Save Device ID", fontWeight = FontWeight.Bold)
                        }

                        OutlinedButton(
                            onClick = onSyncRtcClock,
                            shape = RoundedCornerShape(20.dp),
                            modifier = Modifier.weight(1f)
                        ) {
                            Icon(Icons.Rounded.Schedule, contentDescription = null, tint = ForestTeal, modifier = Modifier.size(16.dp))
                            Spacer(Modifier.width(4.dp))
                            Text("Sync RTC", color = ForestTeal, fontWeight = FontWeight.Bold)
                        }
                    }
                }
            }
        }

        // 4. Exact Original Full-Width Log Out Button
        item {
            Button(
                onClick = onSignOut,
                shape = RoundedCornerShape(26.dp),
                colors = ButtonDefaults.buttonColors(
                    containerColor = StatusRedBg,
                    contentColor = Color(0xFFB91C1C)
                ),
                modifier = Modifier
                    .fillMaxWidth()
                    .height(54.dp)
            ) {
                Icon(Icons.AutoMirrored.Rounded.Logout, contentDescription = null, modifier = Modifier.size(20.dp))
                Spacer(Modifier.width(8.dp))
                Text("Log Out", fontWeight = FontWeight.Bold, fontSize = 15.sp)
            }
        }
    }

    editingSlot?.let { target ->
        EditSlotDialog(
            slot = target,
            onDismiss = { editingSlot = null },
            onSave = { name, dosage, filled ->
                onSaveSlot(target.slotNumber, name, dosage, filled)
                editingSlot = null
            }
        )
    }

    if (showRegenerateConfirm) {
        AlertDialog(
            onDismissRequest = { showRegenerateConfirm = false },
            title = { Text("Regenerate API Key?") },
            text = {
                Text(
                    "Regenerating your API key will migrate your dispenser data to a new key and revoke ${maskApiKey(state.apiKey)}. Update USER_API_KEY in SmartMedicineDispenser.ino or via Serial (APIKEY <new_key>)."
                )
            },
            confirmButton = {
                Button(
                    onClick = {
                        showRegenerateConfirm = false
                        showRawApiKey = false
                        onRegenerateApiKey()
                    },
                    colors = ButtonDefaults.buttonColors(containerColor = Color(0xFFB91C1C))
                ) {
                    Text("Regenerate", color = Color.White)
                }
            },
            dismissButton = {
                TextButton(onClick = { showRegenerateConfirm = false }) {
                    Text("Cancel")
                }
            }
        )
    }
}

@Composable
private fun EditSlotDialog(
    slot: DispenserSlot,
    onDismiss: () -> Unit,
    onSave: (String, String, Boolean) -> Unit
) {
    var name by remember(slot.slotNumber) { mutableStateOf(slot.name) }
    var dosage by remember(slot.slotNumber) { mutableStateOf(slot.dosage) }
    var filled by remember(slot.slotNumber) { mutableStateOf(slot.filled) }

    AlertDialog(
        onDismissRequest = onDismiss,
        title = {
            Text(
                text = "Customize Slot ${slot.slotNumber}",
                fontWeight = FontWeight.Bold
            )
        },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                OutlinedTextField(
                    value = name,
                    onValueChange = { name = it },
                    label = { Text("Medicine Name (blank = Empty)") },
                    placeholder = { Text("e.g. Paracetamol") },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth()
                )
                OutlinedTextField(
                    value = dosage,
                    onValueChange = { dosage = it },
                    label = { Text("Dosage (optional, e.g. 500mg)") },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth()
                )
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Column {
                        Text("Slot Loaded?", fontWeight = FontWeight.SemiBold, color = InkDark)
                        Text(
                            text = if (filled) "Pill is inside Slot ${slot.slotNumber}" else "Compartment is empty",
                            color = InkMuted,
                            fontSize = 11.sp
                        )
                    }
                    MediKitIconSwitch(
                        checked = filled,
                        icon = Icons.Rounded.Check,
                        onCheckedChange = { filled = it }
                    )
                }
            }
        },
        confirmButton = {
            Button(
                onClick = { onSave(name, dosage, filled) },
                colors = ButtonDefaults.buttonColors(containerColor = ForestTeal)
            ) {
                Text("Save Slot", color = Color.White)
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) { Text("Cancel") }
        }
    )
}

@Composable
private fun MediKitIconSwitch(
    checked: Boolean,
    icon: ImageVector,
    onCheckedChange: (Boolean) -> Unit
) {
    Box(
        modifier = Modifier
            .width(56.dp)
            .height(32.dp)
            .clip(RoundedCornerShape(16.dp))
            .background(if (checked) ForestTeal else Color(0xFFD5DCE0))
            .clickable { onCheckedChange(!checked) }
            .padding(3.dp),
        contentAlignment = if (checked) Alignment.CenterEnd else Alignment.CenterStart
    ) {
        Box(
            modifier = Modifier
                .size(26.dp)
                .clip(CircleShape)
                .background(Color.White),
            contentAlignment = Alignment.Center
        ) {
            Icon(
                imageVector = icon,
                contentDescription = null,
                tint = if (checked) ForestTeal else InkMuted,
                modifier = Modifier.size(15.dp)
            )
        }
    }
}

private fun buildWeekDates(): List<Triple<String, String, String>> {
    val cal = Calendar.getInstance()
    cal.add(Calendar.DAY_OF_MONTH, -1)
    val dayFmt = SimpleDateFormat("dd", Locale.getDefault())
    val wkFmt = SimpleDateFormat("EEE", Locale.getDefault())
    val ymdFmt = SimpleDateFormat("yyyy-MM-dd", Locale.US)
    return (0 until 7).map {
        val triple = Triple(dayFmt.format(cal.time), wkFmt.format(cal.time), ymdFmt.format(cal.time))
        cal.add(Calendar.DAY_OF_MONTH, 1)
        triple
    }
}

private fun buildNextSevenDates(): List<Triple<String, String, String>> {
    val cal = Calendar.getInstance()
    val dayFmt = SimpleDateFormat("dd", Locale.getDefault())
    val wkFmt = SimpleDateFormat("EEE", Locale.getDefault())
    val ymdFmt = SimpleDateFormat("yyyy-MM-dd", Locale.US)
    return (0 until 7).map {
        val triple = Triple(dayFmt.format(cal.time), wkFmt.format(cal.time), ymdFmt.format(cal.time))
        cal.add(Calendar.DAY_OF_MONTH, 1)
        triple
    }
}

private fun format12h(hhMm: String): String {
    val parts = hhMm.split(":")
    val h = parts.getOrNull(0)?.toIntOrNull() ?: return hhMm
    val m = parts.getOrNull(1)?.toIntOrNull() ?: 0
    val amPm = if (h < 12) "am" else "pm"
    val h12 = when {
        h == 0 -> 12
        h > 12 -> h - 12
        else -> h
    }
    return String.format(Locale.US, "%02d:%02d %s", h12, m, amPm)
}

private fun maskApiKey(key: String): String {
    if (key.length <= 8) return "••••••••"
    val prefix = if (key.startsWith("SMD-")) "SMD-" else key.take(4)
    val tail = key.takeLast(4)
    return "$prefix••••••••••••$tail"
}

private fun formatTimestampMs(tsMs: Long): String {
    if (tsMs <= 0L) return "Just now"
    return SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.getDefault()).format(Date(tsMs))
}

private fun formatAlarmCountdown(alarm: MedicineAlarm, nowMs: Long): String {
    if (!alarm.enabled) return "Paused"
    if (alarm.times.isEmpty()) return "No time set"

    val ymdFmt = SimpleDateFormat("yyyy-MM-dd", Locale.US)
    var bestDiffMs = Long.MAX_VALUE

    for (timeStr in alarm.times) {
        val parts = timeStr.split(":")
        val hour = parts.getOrNull(0)?.toIntOrNull() ?: continue
        val minute = parts.getOrNull(1)?.toIntOrNull() ?: continue
        if (hour !in 0..23 || minute !in 0..59) continue

        val cal = Calendar.getInstance().apply {
            timeInMillis = nowMs
            set(Calendar.HOUR_OF_DAY, hour)
            set(Calendar.MINUTE, minute)
            set(Calendar.SECOND, 0)
            set(Calendar.MILLISECOND, 0)
        }

        // Advance up to 14 days to skip past times and configured skipDates
        for (dayOff in 0..14) {
            if (cal.timeInMillis > nowMs && ymdFmt.format(cal.time) !in alarm.skipDates) {
                val diff = cal.timeInMillis - nowMs
                if (diff < bestDiffMs) bestDiffMs = diff
                break
            }
            cal.add(Calendar.DAY_OF_MONTH, 1)
        }
    }

    if (bestDiffMs == Long.MAX_VALUE) return "No upcoming date"
    val totalSeconds = (bestDiffMs + 999L) / 1_000L
    val days = totalSeconds / 86_400L
    val hours = (totalSeconds % 86_400L) / 3_600L
    val mins = (totalSeconds % 3_600L) / 60L
    val secs = totalSeconds % 60L

    return when {
        days > 0 -> "Triggers in ${days}d ${hours}h ${mins}m"
        hours > 0 -> "Triggers in ${hours}h ${mins}m"
        mins > 0 -> "Triggers in ${mins}m ${String.format(Locale.US, "%02d", secs)}s"
        secs > 0 -> "Triggers in ${secs}s"
        else -> "Triggering now..."
    }
}
