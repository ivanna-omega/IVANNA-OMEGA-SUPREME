package com.ivanna.omega.ui.boceto518

import android.content.Context
import android.net.ConnectivityManager
import android.net.NetworkCapabilities
import android.os.BatteryManager
import android.telephony.TelephonyManager
import android.widget.Toast
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.BatteryStd
import androidx.compose.material.icons.filled.GpsFixed
import androidx.compose.material.icons.filled.Hub
import androidx.compose.material.icons.filled.KeyboardArrowRight
import androidx.compose.material.icons.filled.Menu
import androidx.compose.material.icons.filled.MoreVert
import androidx.compose.material.icons.filled.PowerSettingsNew
import androidx.compose.material.icons.filled.Public
import androidx.compose.material.icons.filled.SignalCellularAlt
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Icon
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.runtime.MutableState
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.ivanna.omega.R
import com.ivanna.omega.audio.FusedControls
import com.ivanna.omega.audio.FusedControlsBridge
import com.ivanna.omega.audio.FusedSpatialMode
import com.ivanna.omega.audio.ProfilesLoader
import com.ivanna.omega.audio.MetricFreshness
import com.ivanna.omega.audio.OmegaMetrics
import com.ivanna.omega.core.ParameterStore
import com.ivanna.omega.dsp.DSPState
import com.ivanna.omega.ui.FusionSection
import com.ivanna.omega.ui.IvannaRoute
import com.ivanna.omega.ui.magistral517.Accent517
import com.ivanna.omega.ui.magistral517.Outline517
import com.ivanna.omega.ui.magistral517.ShapeCard517
import com.ivanna.omega.ui.magistral517.ShapePill517
import com.ivanna.omega.ui.magistral517.Surface517
import com.ivanna.omega.ui.magistral517.TextMuted517
import com.ivanna.omega.ui.theme.MagistralGold
import com.ivanna.omega.ui.theme.MagistralVoid
import com.ivanna.omega.ui.theme.PhosphorGreen
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary
import com.ivanna.omega.ui.theme.magistralGoldBrush
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlin.math.abs
import kotlin.math.sin

/**
 * Escucha518Screen — la pantalla ESCUCHA (Home) del boceto 518 de Esse.
 *
 * REORG 524: la antigua CONSOLA pasa a llamarse ESCUCHA y es la única
 * Home: lo diario y a la mano — buscador de controles, estado del motor,
 * tarjeta "AHORA ESTOY ESCUCHANDO" (salida + sala + perfil), botón
 * MEDIR, A/B global, tarjetas de ORBE·Ω y HOLOS·Ω (lectura + salto al
 * operador) y el EQ como espejo de ARMONÍA al final. Los controles
 * diarios ya no viven en dos sitios: aquí solo se LEE o se salta al
 * dueño; el único ajuste que se mueve aquí es la salida (espejo del
 * modo espacial de ORBE, mismo estado) y la EQ (espejo de ARMONÍA).
 *
 * Es la primera pantalla al abrir la app: fondo casi negro, barra superior
 * (menú · avatar · más), buscador, tarjeta principal con isla/notch,
 * medidor de espectro dorado, niveles IN/OUT, tres estadísticas, botón
 * maestro IVANNA ACTIVA + A/B + centrar ORBE, y las tarjetas de ORBE·Ω
 * y HOLOS·Ω.
 *
 * Cableado real (nada fingido):
 * - Hora, batería y red de la tarjeta: valores VIVOS del teléfono (reloj,
 *   BatteryManager, ConnectivityManager/TelephonyManager). Si no hay dato,
 *   se muestra "—", nunca un valor inventado.
 * - Espectro: barras doradas cuya altura sigue el nivel vivo (peakLevel
 *   de OmegaMetrics cuando levelsFreshness != UNAVAILABLE); sin señal
 *   viva, respiran bajo. NO es un FFT: no hay fuente de espectro por
 *   banda cableada a esta pantalla (ver PENDIENTES en Scaffold518.kt).
 * - IN = RMS vivo, OUT = pico vivo (misma convención que Home517Screen);
 *   sin fuente viva muestran "—".
 * - THD+N: telemetría viva (FusedControlsBridge.safeGetFusedThdDb,
 *   sondeo 500 ms como en FusedOperatorsScreen); sin lectura, el piso
 *   MEDIDO −180.8 dB (veredicto del consejo, piso medido de la cadena).
 * - RT60: FusedControls.field.roomRt60 vivo (default 0.34 s, ATREVIDA).
 * - Operadores: conteo vivo de operadores no neutros (N / 7).
 * - IVANNA ACTIVA: interruptor maestro real = DSPState.bypass (con
 *   pushToNative). Activo = procesa; en pausa = bypass bit-exacto.
 * - Botón objetivo: centra ORBE (azimut 0°, distancia 1.0 m) en los
 *   FusedControls vivos, con empuje + persistencia.
 * - Tarjetas ORBE/HOLOS (REORG 524, DUP-03/04): SIN slider. Eran el
 *   segundo escritor de las cantidades: el mismo amount vivía aquí y en
 *   OPERADORES. Aquí solo se LEE el valor vivo y tocar la tarjeta abre
 *   la ficha del operador en OPERADORES, donde se mueve de verdad.
 * - Buscador de controles (P8): filtra destinos reales (operadores,
 *   medir cabeza/sala, HRTF, perfiles, sistema, laboratorio) y salta
 *   al dueño de cada uno. Nunca inventa destinos.
 * - "AHORA ESTOY ESCUCHANDO" (P11): salida (3 chips: Audífonos /
 *   Bocinas · Genezi / Fusión · Genezi — espejo del modo espacial de
 *   ORBE, mismo estado y mismo puente), línea de sala (medida con N
 *   bandas o "sin medir — MEDIR") y línea de perfil (nombre vivo +
 *   CAMBIAR PERFIL → pestaña PERFILES).
 * - A/B global: guarda los FusedControls actuales (A), empuja el
 *   neutro (B) y al tocar de nuevo restaura A. Sin stash no restaura.
 * - EQ al final: Eq518Screen, espejo de ARMONÍA (DUP-01), mismo estado.
 * - Menús (hamburguesa y ···): destinos reales montados en el NavHost
 *   de MainActivity. El punto azul de la hamburguesa es un aviso real:
 *   aparece cuando el daemon NO está alcanzable (Ruta B sin daemon).
 *
 * Avatar: el círculo central usa el logo de IVANNA
 * (R.drawable.ic_ivanna_logo). La foto de su esposa fue para el avatar
 * del asistente, no para la app: nada aquí queda pendiente de ella.
 */
@Composable
fun Escucha518Screen(
    dsp: MutableState<DSPState>,
    metrics: OmegaMetrics,
    onOpenOperadores: (FusionSection?) -> Unit,
    onOpenOuter: (String) -> Unit,
    onOpenTab: (String) -> Unit,
    modifier: Modifier = Modifier
) {
    val context = LocalContext.current
    val appContext = context.applicationContext
    val fusedStore = remember { ParameterStore(appContext) }
    var controls by remember { mutableStateOf(fusedStore.loadFusedControls()) }
    val scope = rememberCoroutineScope()
    var pushJob by remember { mutableStateOf<Job?>(null) }
    var pushPending by remember { mutableStateOf(false) }

    fun pushSoon(next: FusedControls) {
        pushJob?.cancel()
        pushPending = true
        pushJob = scope.launch {
            delay(120L)
            FusedControlsBridge.safeSetFusedControls(next)
            fusedStore.saveFusedControls(next)
            pushPending = false
        }
    }

    fun pushNow(next: FusedControls) {
        pushJob?.cancel()
        pushPending = false
        FusedControlsBridge.safeSetFusedControls(next)
        fusedStore.saveFusedControls(next)
    }

    fun updateControls(next: FusedControls) {
        controls = next.clamp()
        pushSoon(controls)
    }

    // ── Reloj + espectro + relectura de controles ───────────────────────
    // Un solo bucle: cada 200 ms avanza el espectro; cada segundo, el
    // reloj; cada segundo (si no hay empuje pendiente) se re-leen los
    // FusedControls persistidos, para que la consola no se quede con
    // cantidades viejas si el usuario las movió en OPERADORES.
    var tick by remember { mutableStateOf(0) }
    var nowMs by remember { mutableStateOf(System.currentTimeMillis()) }
    LaunchedEffect(Unit) {
        while (true) {
            delay(200L)
            tick++
            if (tick % 5 == 0) {
                nowMs = System.currentTimeMillis()
                if (!pushPending) {
                    val fresh = fusedStore.loadFusedControls()
                    if (fresh != controls) controls = fresh
                }
            }
        }
    }

    // ── THD+N vivo (sondeo 500 ms, como FusedOperatorsScreen) ───────────
    var thdDb by remember { mutableStateOf(Float.NaN) }
    LaunchedEffect(Unit) {
        while (true) {
            thdDb = runCatching { FusedControlsBridge.safeGetFusedThdDb() }
                .getOrDefault(Float.NaN)
            delay(500L)
        }
    }

    val levelsLive = metrics.levelsFreshness != MetricFreshness.UNAVAILABLE
    val daemonOk = metrics.daemonReachable || metrics.routeBConfirmed
    val ivannaActiva = !dsp.value.bypass
    val activeOperatorCount = listOf(
        !controls.spatial.isNeutral(),
        !controls.field.isNeutral(),
        !controls.listenerRoom.isNeutral(),
        !controls.transducer.isNeutral(),
        !controls.tonal.isNeutral(),
        !controls.dynamics.isNeutral(),
        !controls.brain.isNeutral()
    ).count { it }

    var showMenu by remember { mutableStateOf(false) }
    var showMore by remember { mutableStateOf(false) }

    // REORG 524: buscador de controles (P8) + A/B global.
    var query by remember { mutableStateOf("") }
    var abStash by remember { mutableStateOf<FusedControls?>(null) }
    var abIsB by remember { mutableStateOf(false) }
    val profiles = remember { ProfilesLoader.load(context) }

    // Índice de búsqueda: (etiqueta, palabras de búsqueda, destino).
    // Solo destinos reales montados: operadores, rutas outer y pestañas.
    val searchHits = remember {
        listOf(
            Triple("ORBE · cantidad", "orbe espacial binaural cantidad", { onOpenOperadores(FusionSection.ORBE) }),
            Triple("HOLOS · cantidad", "holos campo cantidad", { onOpenOperadores(FusionSection.HOLOS) }),
            Triple("Volterra · transductor", "volterra transductor", { onOpenOperadores(FusionSection.VOLTERRA) }),
            Triple("ARMONÍA · EQ tonal", "armonia eq ecualizador tonal graves medios agudos presencia", { onOpenOperadores(FusionSection.ARMONIA) }),
            Triple("EQ · ecualizador", "eq ecualizador curva magistral plano", { onOpenOperadores(FusionSection.ARMONIA) }),
            Triple("PULSO · compresor", "pulso compresor dinamica", { onOpenOperadores(FusionSection.PULSO) }),
            Triple("NEURO · cerebro", "neuro cerebro", { onOpenOperadores(FusionSection.NEURO) }),
            Triple("SALA VIVA · RT60 / Wet RIR", "sala viva rt60 wet rir reverberacion", { onOpenOperadores(FusionSection.SALA) }),
            Triple("FotoHolo · foto 3D", "fotoholo foto 3d", { onOpenOperadores(null) }),
            Triple("WFS · frente de onda", "wfs frente onda", { onOpenOperadores(FusionSection.ORBE) }),
            Triple("HRTF · cabeza", "hrtf cabeza sofa", { onOpenOuter(IvannaRoute.AUDIO_CONTROL_HUB) }),
            Triple("MEDIR CABEZA · radio de cabeza", "medir cabeza radio kemar", { onOpenOuter(IvannaRoute.HEAD_MEASURE) }),
            Triple("MEDIR SALA · barrido Genezi", "medir sala barrido genezi", { onOpenOuter(IvannaRoute.CONTROL_CLASICO) }),
            Triple("Corrección de sala · HCR", "correccion sala hcr medicion", { onOpenOuter(IvannaRoute.CONTROL_CLASICO) }),
            Triple("Perfiles de sonido", "perfiles sonido perfil", { onOpenTab("tab518_perfiles") }),
            Triple("Sala y medición", "sala medicion", { onOpenTab("tab518_sala") }),
            Triple("Sistema", "sistema ajustes", { onOpenTab("tab518_sistema") }),
            Triple("Laboratorio", "laboratorio", { onOpenOuter(IvannaRoute.LABORATORIO) })
        )
    }
    val filteredHits = if (query.isBlank()) emptyList() else searchHits.filter {
        query.lowercase().split(" ").all { word -> word.isBlank() || it.second.contains(word) }
    }.take(8)

    Column(
        modifier = modifier
            .fillMaxSize()
            .background(MagistralVoid)
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 16.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp)
    ) {
        // ── Barra superior: menú · avatar · más ─────────────────────────
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Box {
                Surface(
                    shape = CircleShape,
                    color = Surface517,
                    border = androidx.compose.foundation.BorderStroke(1.dp, Outline517.copy(alpha = 0.55f)),
                    modifier = Modifier.size(46.dp)
                ) {
                    IconButton(onClick = { showMenu = true }) {
                        Icon(
                            Icons.Filled.Menu,
                            contentDescription = "Menú",
                            tint = TextPrimary,
                            modifier = Modifier.size(22.dp)
                        )
                    }
                }
                // Punto azul = aviso real: el daemon no está alcanzable.
                if (!daemonOk) {
                    Box(
                        modifier = Modifier
                            .align(Alignment.TopEnd)
                            .size(11.dp)
                            .background(Color(0xFF2E7CF6), CircleShape)
                            .border(2.dp, MagistralVoid, CircleShape)
                    )
                }
                DropdownMenu(expanded = showMenu, onDismissRequest = { showMenu = false }) {
                    DropdownMenuItem(
                        text = { Text("Música local") },
                        onClick = { showMenu = false; onOpenOuter(IvannaRoute.MUSICA_LOCAL) }
                    )
                    DropdownMenuItem(
                        text = { Text("Escucha magistral") },
                        onClick = { showMenu = false; onOpenOuter(IvannaRoute.ESCUCHA_MAGISTRAL) }
                    )
                    DropdownMenuItem(
                        text = { Text("Mi equipo") },
                        onClick = { showMenu = false; onOpenOuter(IvannaRoute.MI_EQUIPO) }
                    )
                    DropdownMenuItem(
                        text = { Text("Operadores") },
                        onClick = { showMenu = false; onOpenOperadores(null) }
                    )
                    DropdownMenuItem(
                        text = { Text("Aprende") },
                        onClick = { showMenu = false; onOpenOuter(IvannaRoute.APRENDE) }
                    )
                }
            }
            Spacer(Modifier.weight(1f))
            // Avatar circular (logo IVANNA hasta tener la foto; ver KDoc).
            Image(
                painter = painterResource(R.drawable.ic_ivanna_logo),
                contentDescription = "Avatar de IVANNA",
                contentScale = ContentScale.Crop,
                modifier = Modifier
                    .size(48.dp)
                    .clip(CircleShape)
                    .border(2.dp, MagistralGold, CircleShape)
            )
            Spacer(Modifier.weight(1f))
            Box {
                Surface(
                    shape = CircleShape,
                    color = Surface517,
                    border = androidx.compose.foundation.BorderStroke(1.dp, Outline517.copy(alpha = 0.55f)),
                    modifier = Modifier.size(46.dp)
                ) {
                    IconButton(onClick = { showMore = true }) {
                        Icon(
                            Icons.Filled.MoreVert,
                            contentDescription = "Más opciones",
                            tint = TextPrimary,
                            modifier = Modifier.size(22.dp)
                        )
                    }
                }
                DropdownMenu(expanded = showMore, onDismissRequest = { showMore = false }) {
                    DropdownMenuItem(
                        text = { Text("Perfiles de sonido") },
                        onClick = { showMore = false; onOpenOuter(IvannaRoute.PROFILES) }
                    )
                    DropdownMenuItem(
                        text = { Text("Medir mi cabeza (Ψ)") },
                        onClick = { showMore = false; onOpenOuter(IvannaRoute.HEAD_MEASURE) }
                    )
                    DropdownMenuItem(
                        text = { Text("Mi sala") },
                        onClick = { showMore = false; onOpenOuter(IvannaRoute.MI_SALA) }
                    )
                    DropdownMenuItem(
                        text = { Text("Salud del sistema") },
                        onClick = { showMore = false; onOpenOuter(IvannaRoute.SALUD_SISTEMA) }
                    )
                    DropdownMenuItem(
                        text = { Text("Laboratorio") },
                        onClick = { showMore = false; onOpenOuter(IvannaRoute.LABORATORIO) }
                    )
                }
            }
        }

        // ── Buscador de controles (REORG 524, P8) ───────────────────────
        Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
            OutlinedTextField(
                value = query,
                onValueChange = { query = it },
                modifier = Modifier.fillMaxWidth(),
                placeholder = { Text("Buscar control…  (ORBE, EQ, medir sala, HRTF…)", color = TextMuted517) },
                singleLine = true,
                textStyle = MaterialTheme.typography.bodyMedium.copy(color = TextPrimary)
            )
            if (query.isNotBlank()) {
                if (filteredHits.isEmpty()) {
                    Text(
                        "Sin destino para “$query”. Prueba ORBE, EQ, PULSO, medir sala o HRTF.",
                        color = TextSecondary,
                        style = MaterialTheme.typography.bodySmall
                    )
                } else {
                    filteredHits.forEach { hit ->
                        Surface(
                            shape = RoundedCornerShape(12.dp),
                            color = Surface517,
                            border = androidx.compose.foundation.BorderStroke(1.dp, Outline517.copy(alpha = 0.55f)),
                            modifier = Modifier.fillMaxWidth()
                        ) {
                            Text(
                                hit.first,
                                color = TextPrimary,
                                style = MaterialTheme.typography.bodyMedium,
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .clickable { query = ""; hit.third() }
                                    .padding(horizontal = 14.dp, vertical = 11.dp)
                            )
                        }
                    }
                }
            }
        }

        // ── Tarjeta principal: isla + estado + espectro + IN/OUT ────────
        Surface(
            modifier = Modifier.fillMaxWidth(),
            color = Color(0xFF0D1524),
            shape = RoundedCornerShape(28.dp),
            border = androidx.compose.foundation.BorderStroke(1.dp, Outline517.copy(alpha = 0.55f)),
            shadowElevation = 4.dp
        ) {
            Column(
                modifier = Modifier.padding(horizontal = 16.dp, vertical = 14.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                // Isla / notch central superior.
                Box(
                    modifier = Modifier
                        .align(Alignment.CenterHorizontally)
                        .width(96.dp)
                        .height(20.dp)
                        .clip(ShapePill517)
                        .background(Color.Black)
                        .border(1.dp, Outline517.copy(alpha = 0.4f), ShapePill517)
                )
                // Fila de estado viva: hora | red · señal · batería.
                val status = remember(nowMs) { readPhoneStatus(appContext, nowMs) }
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        status.time,
                        color = TextPrimary,
                        style = MaterialTheme.typography.titleMedium,
                        fontWeight = FontWeight.Bold
                    )
                    Spacer(Modifier.weight(1f))
                    Text(
                        status.network,
                        color = TextSecondary,
                        style = MaterialTheme.typography.labelMedium
                    )
                    Spacer(Modifier.width(6.dp))
                    Icon(
                        Icons.Filled.SignalCellularAlt,
                        contentDescription = null,
                        tint = TextSecondary,
                        modifier = Modifier.size(16.dp)
                    )
                    Spacer(Modifier.width(6.dp))
                    Text(
                        status.battery,
                        color = TextSecondary,
                        style = MaterialTheme.typography.labelMedium
                    )
                    Spacer(Modifier.width(4.dp))
                    Icon(
                        Icons.Filled.BatteryStd,
                        contentDescription = null,
                        tint = TextSecondary,
                        modifier = Modifier.size(18.dp)
                    )
                }
                // 520 ítem 6 (P1): chip "Float 64-bit" ELIMINADO. Era
                // una etiqueta estática sin lectura del motor: no existe
                // fuente JNI/telemetría fiable del modo float/double del
                // motor en el frente Kotlin. Queda solo el chip vivo.
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    StatusChip518(
                        label = "Daemon Ω",
                        dotColor = if (daemonOk) PhosphorGreen else TextMuted517
                    )
                }
                // Medidor de espectro dorado (sigue el nivel vivo).
                val levelNorm = if (levelsLive && metrics.peakLevel.isFinite()) {
                    ((metrics.peakLevel + 60f) / 60f).coerceIn(0.05f, 1f)
                } else {
                    0.12f
                }
                Spectrum518(levelNorm = levelNorm, tick = tick)
                // Niveles IN / OUT.
                Row(modifier = Modifier.fillMaxWidth()) {
                    Text(
                        if (levelsLive && metrics.rmsLevel.isFinite()) {
                            "IN %.1f dBFS".format(metrics.rmsLevel)
                        } else {
                            "IN —"
                        },
                        color = TextSecondary,
                        style = MaterialTheme.typography.labelMedium
                    )
                    Spacer(Modifier.weight(1f))
                    Text(
                        if (levelsLive && metrics.peakLevel.isFinite()) {
                            "OUT %.1f dBFS".format(metrics.peakLevel)
                        } else {
                            "OUT —"
                        },
                        color = TextSecondary,
                        style = MaterialTheme.typography.labelMedium
                    )
                }
            }
        }

        // ── Tres estadísticas ────────────────────────────────────────────
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            StatCard518(
                // v2.5.522 (auditoría 521 §5, ítem 14): SIN fallback
                // inventado. Antes, sin lectura, mostraba "-180.8" con
                // pinta de medido. Ahora muestra la lectura real o "—"
                // (neutro, sin lectura): nunca un número sin medir.
                value = if (thdDb.isFinite()) "%.1f".format(thdDb) else "—",
                label = "PISO THD+N · MOTOR 64-BIT",
                modifier = Modifier.weight(1f)
            )
            StatCard518(
                value = "%.2f s".format(controls.field.roomRt60),
                label = "RT60 · SALA",
                modifier = Modifier.weight(1f)
            )
            StatCard518(
                value = "$activeOperatorCount / 7",
                label = "OPERADORES",
                modifier = Modifier.weight(1f)
            )
        }

        // ── AHORA ESTOY ESCUCHANDO (REORG 524, P11) ─────────────────────
        Surface(
            modifier = Modifier.fillMaxWidth(),
            color = Surface517,
            shape = ShapeCard517,
            border = androidx.compose.foundation.BorderStroke(1.dp, Outline517.copy(alpha = 0.55f)),
            shadowElevation = 2.dp
        ) {
            Column(
                modifier = Modifier.padding(horizontal = 16.dp, vertical = 14.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                Text(
                    "AHORA ESTOY ESCUCHANDO",
                    color = TextPrimary,
                    style = MaterialTheme.typography.titleMedium,
                    fontWeight = FontWeight.Bold
                )
                // Salida: espejo del modo espacial de ORBE (mismo estado,
                // mismo puente; el dueño es OPERADORES → ORBE · Modo).
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    FusedSpatialMode.entries.forEach { mode ->
                        val selected = controls.spatial.mode == mode
                        Surface(
                            shape = RoundedCornerShape(12.dp),
                            color = if (selected) MagistralGold else Color.Transparent,
                            border = androidx.compose.foundation.BorderStroke(
                                1.dp,
                                if (selected) MagistralGold else Outline517
                            ),
                            modifier = Modifier.weight(1f)
                        ) {
                            Text(
                                mode.label,
                                color = if (selected) Color(0xFF241A05) else TextPrimary,
                                style = MaterialTheme.typography.labelMedium,
                                fontWeight = FontWeight.SemiBold,
                                maxLines = 2,
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .clickable {
                                        updateControls(controls.copy(spatial = controls.spatial.copy(mode = mode)))
                                    }
                                    .padding(horizontal = 8.dp, vertical = 9.dp)
                            )
                        }
                    }
                }
                // Sala: corrección medida (N bandas) o sin medir.
                val roomEnabled = fusedStore.isRoomCorrectionEnabled()
                val roomBands = fusedStore.getRoomCorrectionGains()?.size ?: 0
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clickable { if (!roomEnabled) onOpenOuter(IvannaRoute.CONTROL_CLASICO) },
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        if (roomEnabled) "Sala: medida · $roomBands bandas" else "Sala: sin medir — MEDIR",
                        color = if (roomEnabled) TextPrimary else MagistralGold,
                        style = MaterialTheme.typography.bodyMedium,
                        fontWeight = FontWeight.SemiBold,
                        modifier = Modifier.weight(1f)
                    )
                    if (!roomEnabled) {
                        Icon(
                            Icons.Filled.KeyboardArrowRight,
                            contentDescription = "Medir sala",
                            tint = MagistralGold,
                            modifier = Modifier.size(20.dp)
                        )
                    }
                }
                // Perfil: nombre vivo + cambiar.
                val profileId = fusedStore.getCurrentAudioProfileId()
                val profileName = profiles.find { it.id == profileId }?.name ?: "Sin perfil"
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        "Perfil: $profileName",
                        color = TextPrimary,
                        style = MaterialTheme.typography.bodyMedium,
                        modifier = Modifier.weight(1f)
                    )
                    Text(
                        "CAMBIAR PERFIL",
                        color = MagistralGold,
                        style = MaterialTheme.typography.labelMedium,
                        fontWeight = FontWeight.SemiBold,
                        modifier = Modifier.clickable { onOpenTab("tab518_perfiles") }
                    )
                }
                // Botón MEDIR (barrido Genezi / sala).
                OutlinedButton(
                    onClick = { onOpenOuter(IvannaRoute.CONTROL_CLASICO) },
                    modifier = Modifier.fillMaxWidth(),
                    colors = ButtonDefaults.outlinedButtonColors(contentColor = MagistralGold)
                ) {
                    Text("MEDIR · Barrido Genezi / sala", fontWeight = FontWeight.SemiBold)
                }
            }
        }

        // ── IVANNA ACTIVA + A/B + centrar ORBE ────────────────────────────
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            Box(
                modifier = Modifier
                    .weight(1f)
                    .height(60.dp)
                    .clip(RoundedCornerShape(18.dp))
                    .then(
                        if (ivannaActiva) Modifier.background(magistralGoldBrush())
                        else Modifier.background(Surface517)
                    )
                    .border(
                        1.dp,
                        if (ivannaActiva) MagistralGold else Outline517,
                        RoundedCornerShape(18.dp)
                    )
                    .clickable {
                        dsp.value = dsp.value.copy(bypass = !dsp.value.bypass)
                        dsp.value.pushToNative()
                    },
                contentAlignment = Alignment.Center
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    Icon(
                        Icons.Filled.PowerSettingsNew,
                        contentDescription = null,
                        tint = if (ivannaActiva) Color(0xFF241A05) else TextMuted517,
                        modifier = Modifier.size(24.dp)
                    )
                    Text(
                        if (ivannaActiva) "IVANNA ACTIVA" else "IVANNA EN PAUSA",
                        color = if (ivannaActiva) Color(0xFF241A05) else TextSecondary,
                        style = MaterialTheme.typography.titleMedium,
                        fontWeight = FontWeight.Bold
                    )
                }
            }
            // A/B global (REORG 524): A = sonido actual guardado,
            // B = neutro. Tocar de nuevo restaura A.
            Surface(
                shape = CircleShape,
                color = if (abIsB) MagistralGold else Surface517,
                border = androidx.compose.foundation.BorderStroke(1.dp, MagistralGold.copy(alpha = 0.6f)),
                modifier = Modifier.size(60.dp)
            ) {
                IconButton(onClick = {
                    if (abIsB) {
                        val stash = abStash
                        if (stash != null) {
                            controls = stash.clamp()
                            pushNow(controls)
                        }
                        abStash = null
                        abIsB = false
                        Toast.makeText(context, "A/B: de vuelta a A", Toast.LENGTH_SHORT).show()
                    } else {
                        abStash = controls
                        val neutral = controls.setNeutral()
                        controls = neutral
                        pushNow(controls)
                        abIsB = true
                        Toast.makeText(context, "A/B: neutro (B)", Toast.LENGTH_SHORT).show()
                    }
                }) {
                    Text(
                        if (abIsB) "B" else "A",
                        color = if (abIsB) Color(0xFF241A05) else MagistralGold,
                        style = MaterialTheme.typography.titleLarge,
                        fontWeight = FontWeight.Bold
                    )
                }
            }
            Surface(
                shape = CircleShape,
                color = Surface517,
                border = androidx.compose.foundation.BorderStroke(1.dp, MagistralGold.copy(alpha = 0.6f)),
                modifier = Modifier.size(60.dp)
            ) {
                IconButton(onClick = {
                    val centered = controls.copy(
                        spatial = controls.spatial.copy(azimuthDeg = 0f, distanceM = 1.0f)
                    )
                    controls = centered.clamp()
                    pushNow(controls)
                    Toast.makeText(
                        context,
                        "ORBE centrado: azimut 0° · 1.0 m",
                        Toast.LENGTH_SHORT
                    ).show()
                }) {
                    Icon(
                        Icons.Filled.GpsFixed,
                        contentDescription = "Centrar ORBE",
                        tint = MagistralGold,
                        modifier = Modifier.size(26.dp)
                    )
                }
            }
        }

        // ── OPERADORES ───────────────────────────────────────────────────
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(
                "OPERADORES",
                color = TextPrimary,
                style = MaterialTheme.typography.titleMedium,
                fontWeight = FontWeight.Bold
            )
            Spacer(Modifier.weight(1f))
            Text(
                "Ver todos",
                color = MagistralGold,
                style = MaterialTheme.typography.labelMedium,
                fontWeight = FontWeight.SemiBold,
                modifier = Modifier.clickable { onOpenOperadores(null) }
            )
        }
        // REORG 524 (DUP-03/04): tarjetas de lectura + salto al dueño.
        // Sin slider: la cantidad se mueve en OPERADORES.
        OperatorCard518(
            title = "ORBE·Ω",
            subtitle = "Binaural esférico de campo cercano",
            amountText = "%.2f".format(controls.spatial.amount),
            amountHint = "Se mueve en OPERADORES → ORBE·Ω",
            onOpenDetail = { onOpenOperadores(FusionSection.ORBE) }
        )
        OperatorCard518(
            title = "HOLOS·Ω",
            subtitle = "Operador único de campo acústico",
            amountText = "%.2f".format(controls.field.amount),
            amountHint = "Se mueve en OPERADORES → HOLOS·Ω",
            onOpenDetail = { onOpenOperadores(FusionSection.HOLOS) }
        )
        // EQ espejo de ARMONÍA (REORG 524, DUP-01) al final de ESCUCHA.
        Eq518Screen(dsp = dsp)
        Spacer(Modifier.height(4.dp))
    }
}

/** Estado vivo del teléfono para la fila de estado de la tarjeta. */
private data class PhoneStatus518(val time: String, val network: String, val battery: String)

private fun readPhoneStatus(appContext: Context, nowMs: Long): PhoneStatus518 {
    val time = SimpleDateFormat("HH:mm", Locale.getDefault()).format(Date(nowMs))
    val batteryManager = appContext.getSystemService(Context.BATTERY_SERVICE) as? BatteryManager
    val capacity = batteryManager?.getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY) ?: -1
    val battery = if (capacity in 0..100) "$capacity%" else "—"
    val network = runCatching {
        val cm = appContext.getSystemService(Context.CONNECTIVITY_SERVICE) as? ConnectivityManager
        val caps = cm?.getNetworkCapabilities(cm.activeNetwork)
        when {
            caps == null -> "—"
            caps.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) -> "WiFi"
            caps.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR) -> {
                val tm = appContext.getSystemService(Context.TELEPHONY_SERVICE) as? TelephonyManager
                if (tm?.dataNetworkType == TelephonyManager.NETWORK_TYPE_NR) "5G" else "4G"
            }
            else -> "—"
        }
    }.getOrDefault("—")
    return PhoneStatus518(time = time, network = network, battery = battery)
}

/** Chip tipo píldora con punto de estado (Daemon Ω). */
@Composable
private fun StatusChip518(label: String, dotColor: Color, modifier: Modifier = Modifier) {
    Row(
        modifier = modifier
            .clip(ShapePill517)
            .background(Surface517)
            .border(1.dp, Outline517.copy(alpha = 0.55f), ShapePill517)
            .padding(horizontal = 12.dp, vertical = 7.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(7.dp)
    ) {
        Box(Modifier.size(8.dp).background(dotColor, CircleShape))
        Text(
            label,
            color = TextPrimary,
            style = MaterialTheme.typography.labelMedium,
            fontWeight = FontWeight.SemiBold
        )
    }
}

/** Tarjeta de estadística (valor grande + etiqueta pequeña). */
@Composable
private fun StatCard518(value: String, label: String, modifier: Modifier = Modifier) {
    Column(
        modifier = modifier
            .clip(ShapeCard517)
            .background(Surface517)
            .border(1.dp, Outline517.copy(alpha = 0.55f), ShapeCard517)
            .padding(horizontal = 12.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(4.dp)
    ) {
        Text(
            value,
            color = Accent517.gold,
            style = MaterialTheme.typography.titleLarge,
            fontWeight = FontWeight.Bold,
            maxLines = 1
        )
        Text(
            label,
            color = TextMuted517,
            style = MaterialTheme.typography.labelSmall,
            maxLines = 2
        )
    }
}

/** Medidor de espectro dorado: dos grupos de barras (izquierdo más grande). */
@Composable
private fun Spectrum518(levelNorm: Float, tick: Int, modifier: Modifier = Modifier) {
    Row(
        modifier = modifier.fillMaxWidth(),
        verticalAlignment = Alignment.Bottom,
        horizontalArrangement = Arrangement.spacedBy(3.dp)
    ) {
        // Grupo izquierdo: 16 barras, más altas.
        for (i in 0 until 16) {
            SpectrumBar518(index = i, tick = tick, levelNorm = levelNorm, maxH = 56f)
        }
        Spacer(Modifier.width(6.dp))
        // Grupo derecho: 12 barras, más bajas.
        for (i in 0 until 12) {
            SpectrumBar518(index = 100 + i, tick = tick, levelNorm = levelNorm, maxH = 34f)
        }
    }
}

@Composable
private fun SpectrumBar518(index: Int, tick: Int, levelNorm: Float, maxH: Float) {
    // Patrón determinista por barra y tick (sin azar): la altura sigue el
    // nivel vivo y respira con el tiempo. Sin señal viva, levelNorm es
    // bajo y las barras quedan en reposo.
    val pattern = 0.35f + 0.65f * abs(sin(tick * 0.55f + index * 1.31f))
    val frac = (0.25f + 0.75f * levelNorm) * pattern
    Box(
        modifier = Modifier
            .width(4.dp)
            .height((6f + maxH * frac).dp)
            .clip(RoundedCornerShape(2.dp))
            .background(MagistralGold.copy(alpha = 0.55f + 0.45f * frac))
    )
}

/**
 * Tarjeta de operador de lectura (REORG 524, DUP-03/04).
 *
 * Muestra el valor vivo de CANTIDAD y salta a la ficha del operador en
 * OPERADORES, donde se mueve de verdad. Sin slider: el segundo escritor
 * de ORBE/HOLOS que vivía en la consola quedó retirado.
 */
@Composable
private fun OperatorCard518(
    title: String,
    subtitle: String,
    amountText: String,
    amountHint: String,
    onOpenDetail: () -> Unit,
    modifier: Modifier = Modifier
) {
    Surface(
        modifier = modifier.fillMaxWidth(),
        color = Surface517,
        shape = ShapeCard517,
        border = androidx.compose.foundation.BorderStroke(1.dp, Outline517.copy(alpha = 0.55f)),
        shadowElevation = 2.dp
    ) {
        Column(
            modifier = Modifier.padding(horizontal = 16.dp, vertical = 14.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(12.dp),
                modifier = Modifier
                    .fillMaxWidth()
                    .clickable(onClick = onOpenDetail)
            ) {
                Box(
                    modifier = Modifier
                        .size(44.dp)
                        .background(Accent517.gold.copy(alpha = 0.16f), CircleShape),
                    contentAlignment = Alignment.Center
                ) {
                    Icon(
                        if (title.startsWith("ORBE")) Icons.Filled.Public else Icons.Filled.Hub,
                        contentDescription = null,
                        tint = Accent517.gold,
                        modifier = Modifier.size(24.dp)
                    )
                }
                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                    Text(
                        title,
                        color = TextPrimary,
                        style = MaterialTheme.typography.titleMedium,
                        fontWeight = FontWeight.Bold
                    )
                    Text(
                        subtitle,
                        color = TextSecondary,
                        style = MaterialTheme.typography.bodySmall
                    )
                }
                Icon(
                    Icons.Filled.KeyboardArrowRight,
                    contentDescription = "Abrir $title",
                    tint = Accent517.gold,
                    modifier = Modifier.size(24.dp)
                )
            }
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                Text(
                    "CANTIDAD",
                    color = TextMuted517,
                    style = MaterialTheme.typography.labelSmall
                )
                Spacer(Modifier.weight(1f))
                Text(
                    amountText,
                    color = Accent517.gold,
                    style = MaterialTheme.typography.labelMedium,
                    fontWeight = FontWeight.Bold
                )
            }
            Text(
                amountHint,
                color = TextSecondary,
                style = MaterialTheme.typography.bodySmall
            )
        }
    }
}
