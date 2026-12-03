package com.ivanna.omega.ui.magistral517

import androidx.compose.foundation.background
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
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.GraphicEq
import androidx.compose.material.icons.filled.Headphones
import androidx.compose.material.icons.filled.Hearing
import androidx.compose.material.icons.filled.Hub
import androidx.compose.material.icons.filled.Mic
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.School
import androidx.compose.material.icons.filled.Speaker
import androidx.compose.material.icons.filled.VolumeUp
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import com.ivanna.omega.audio.OmegaMetrics
import com.ivanna.omega.audio.ProfilesLoader
import com.ivanna.omega.audio.RouteLifecycle
import com.ivanna.omega.audio.RouteSelection
import com.ivanna.omega.core.ParameterStore
import com.ivanna.omega.dsp.DSPState
import com.ivanna.omega.organism.OrganismController
import com.ivanna.omega.ui.IvannaRoute
import com.ivanna.omega.ui.theme.MagistralVoid
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary
import com.ivanna.omega.ui.theme.magistralGoldBrush

/**
 * ESCUCHA — la pantalla héroe de la 517.
 *
 * Qué se ve al abrir la app (de arriba a abajo, una sola lectura):
 * 1. Wordmark IVANNA dorado + «Escucha» (sabes dónde estás sin leer nada).
 * 2. HÉROE: el volumen maestro en número grande + su slider. Es lo que más
 *    se toca: es lo más grande de la pantalla (M3E: el elemento clave es el
 *    más grande, el más redondo y el más animado).
 * 3. Datos vivos: RMS · Pico · Latencia · Frecuencia. Si la música suena,
 *    estos números se mueven; si marcan 0 con música, es un defecto real
 *    (regla de Esse) y se ve aquí, no escondido en un diagnóstico.
 * 4. Interruptor maestro del Organismo (activar/desactivar el cerebro que
 *    escucha y ajusta solo) + su estado real.
 * 5. Ruta de audio (AUTO / Ruta A / Ruta B) como grupo de botones: una
 *    decisión, tres opciones, la activa se ve por su forma.
 * 6. Accesos directos: Fusión · Mi sala · Mi equipo · Escucha magistral ·
 *    Aprende. Nada más: lo demás vive en su pestaña.
 *
 * Motion con porqué: el número del volumen crece con muelle expresivo al
 * mover el slider (el oído ve lo que escucha); las tarjetas aparecen con
 * fade+scale al entrar (sabes que llegaste a una pantalla nueva); el color
 * del estado del Organismo cambia amortiguado (el color nunca rebota).
 */
@Deprecated(
    "LEGACY 518: la pantalla de inicio es Consola518Screen (ui/boceto518). " +
        "Se conserva sin borrar; la usa solo Magistral517Scaffold (legacy)."
)
@Composable
fun Home517Screen(
    dsp: MutableState<DSPState>,
    metrics: OmegaMetrics,
    routeSelection: RouteSelection,
    routeLifecycle: RouteLifecycle,
    routeDetail: String,
    captureActive: Boolean,
    onToggleCapture: () -> Unit,
    onSelectRoute: (RouteSelection) -> Unit,
    onOpenFusionTab: () -> Unit,
    onOpenOuter: (String) -> Unit,
    modifier: Modifier = Modifier
) {
    val context = LocalContext.current
    val organismState by OrganismController.state.collectAsState()
    val paramStore = remember { ParameterStore(context) }
    val profileName = remember {
        val id = paramStore.getCurrentAudioProfileId() ?: "rock_70s"
        runCatching { ProfilesLoader.load(context).firstOrNull { it.id == id }?.name }.getOrNull() ?: id
    }
    val masterDb = dsp.value.master
    val masterAnimated by animateFloat517(masterDb)

    Column(
        modifier = modifier
            .fillMaxSize()
            .background(MagistralVoid)
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 16.dp, vertical = 20.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp)
    ) {
        // ── 1 · Wordmark ────────────────────────────────────────────────
        Column(verticalArrangement = Arrangement.spacedBy(4.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                Box(Modifier.size(7.dp).background(Accent517.gold, androidx.compose.foundation.shape.CircleShape))
                Text(
                    "IVANNA  /  OMEGA SYSTEMS",
                    color = TextMuted517,
                    style = MaterialTheme.typography.labelSmall
                )
            }
            // Wordmark con degradado dorado: el brush va en el ESTILO del
            // texto, no en el fondo (un fondo con degradado pintaría un
            // rectángulo detrás de las letras).
            Text(
                "IVANNA",
                style = Emphasized517.wordmark.copy(brush = magistralGoldBrush())
            )
            Text(
                "Escucha. Todo lo demás es ajuste.",
                color = TextSecondary,
                style = MaterialTheme.typography.bodyMedium
            )
        }

        // ── 2 · Héroe: volumen maestro ──────────────────────────────────
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .clip(ShapeHero517)
                .background(
                    Brush.linearGradient(
                        listOf(Accent517.panel, Accent517.panel3)
                    )
                )
                .padding(horizontal = 20.dp, vertical = 20.dp)
        ) {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    androidx.compose.material3.Icon(
                        Icons.Filled.VolumeUp,
                        contentDescription = null,
                        tint = Accent517.gold,
                        modifier = Modifier.size(24.dp)
                    )
                    Text(
                        "VOLUMEN MAESTRO",
                        color = TextPrimary,
                        style = Emphasized517.titleEmphasized
                    )
                    Spacer(Modifier.weight(1f))
                    Text(
                        profileName,
                        color = Accent517.gold,
                        style = MaterialTheme.typography.labelMedium,
                        maxLines = 1
                    )
                }
                // El número héroe: lo que suena, en grande, con muelle.
                Text(
                    "%.1f dB".format(masterAnimated),
                    color = TextPrimary,
                    style = Emphasized517.displayEmphasized
                )
                IvannaSlider517(
                    label = "Volumen",
                    value = masterDb,
                    range = -24f..12f,
                    unit = "dB",
                    paraQue = "Qué tan fuerte suena todo. Es el único volumen que manda.",
                    cuando = "Siempre que quieras subir o bajar el volumen sin tocar el Genezi.",
                    level = ControlLevel517.BASICO,
                    recommendedRange = -12f..0f,
                    displayValue = { "%.1f dB".format(it) },
                    onValueChange = { v ->
                        dsp.value = dsp.value.copy(master = v)
                        dsp.value.pushToNative()
                    }
                )
                Text(
                    "Zona recomendada en verde: entre −12 y 0 dB el sonido está fuerte sin saturar.",
                    color = TextSecondary,
                    style = MaterialTheme.typography.bodySmall
                )
            }
        }

        // ── 3 · Datos vivos ─────────────────────────────────────────────
        SectionHeader517(
            kicker = "IVANNA  /  EN VIVO",
            title = "Lo que suena ahora",
            subtitle = "Si la música suena y un número marca 0, es un defecto real.",
            accent = Accent517.cyan
        )
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            StatusPill517(
                label = "Nivel (RMS)",
                value = if (metrics.rmsLevel > 0f) "%.1f dB".format(metrics.rmsLevel) else "—",
                accent = Accent517.cyan,
                modifier = Modifier.weight(1f)
            )
            StatusPill517(
                label = "Pico",
                value = if (metrics.peakLevel > 0f) "%.1f dB".format(metrics.peakLevel) else "—",
                accent = Accent517.amber,
                modifier = Modifier.weight(1f)
            )
            StatusPill517(
                label = "Latencia",
                value = if (metrics.latencyMs > 0f) "%.0f ms".format(metrics.latencyMs) else "—",
                accent = Accent517.green,
                modifier = Modifier.weight(1f)
            )
        }
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            StatusPill517(
                label = "Frecuencia",
                value = "${metrics.sampleRate / 1000} kHz",
                accent = Accent517.cyan,
                modifier = Modifier.weight(1f)
            )
            StatusPill517(
                label = "Motor DSP",
                value = if (metrics.dspActive) "Activo" else "En espera",
                accent = if (metrics.dspActive) Accent517.green else TextMuted517,
                modifier = Modifier.weight(1f)
            )
            StatusPill517(
                label = "Captura",
                value = if (captureActive) "Grabando" else "Apagada",
                accent = if (captureActive) Accent517.magenta else TextMuted517,
                modifier = Modifier.weight(1f)
            )
        }

        // ── 4 · Organismo (interruptor maestro) ─────────────────────────
        MasterSwitch517(
            title = "Organismo · Cerebro que escucha",
            subtitle = "Mide tu sala y tu oído y ajusta el sonido solo. Estado: ${organismState.status}",
            checked = organismState.enabled,
            onCheckedChange = { en -> OrganismController.setEnabled(context, en) },
            accent = Accent517.green
        )

        // ── 5 · Ruta de audio ───────────────────────────────────────────
        ControlCard517(
            title = "Ruta de audio",
            subtitle = "Por dónde sale el sonido: automático o a mano",
            icon = Icons.Filled.Hub,
            accent = Accent517.cyan,
            level = ControlLevel517.INTERMEDIO
        ) {
            ToggleGroup517(
                options = listOf("AUTO", "Ruta A", "Ruta B"),
                selectedIndex = when (routeSelection) {
                    RouteSelection.AUTO -> 0
                    RouteSelection.ROUTE_A -> 1
                    RouteSelection.ROUTE_B -> 2
                },
                onSelect = { index ->
                    onSelectRoute(
                        when (index) {
                            1 -> RouteSelection.ROUTE_A
                            2 -> RouteSelection.ROUTE_B
                            else -> RouteSelection.AUTO
                        }
                    )
                }
            )
            Text(
                "Ruta: ${routeLifecycle.name}${if (routeDetail.isNotEmpty()) " · $routeDetail" else ""}",
                color = TextSecondary,
                style = MaterialTheme.typography.bodySmall
            )
            HelpLine517(
                paraQue = "Elegir si IVANNA decide sola la ruta (AUTO) o si la fijas tú.",
                cuando = "AUTO casi siempre. Ruta B solo con el módulo Magisk activo; Ruta A para el camino clásico.",
                level = ControlLevel517.INTERMEDIO
            )
        }

        // ── Captura del sistema ─────────────────────────────────────────
        MasterSwitch517(
            title = "Captura del sistema",
            subtitle = "Escuchar lo que suena en otras apps (Spotify, YouTube) y pasarlo por IVANNA.",
            checked = captureActive,
            onCheckedChange = { onToggleCapture() },
            accent = Accent517.magenta
        )

        // ── 6 · Accesos directos ────────────────────────────────────────
        SectionHeader517(
            kicker = "IVANNA  /  IR A",
            title = "Ajustar el sonido",
            subtitle = "Cada puerta lleva a una sola cosa. Nada duplicado.",
            accent = Accent517.gold
        )
        QuickLinkCard517(
            title = "FUSIÓN · Los 7 operadores",
            subtitle = "ORBE · HOLOS · Φ · SALA VIVA · VOLTERRA · ARMONÍA · PULSO · NEURO",
            icon = Icons.Filled.Hub,
            accent = Accent517.cyan,
            onClick = onOpenFusionTab
        )
        QuickLinkCard517(
            title = "Mi sala",
            subtitle = "Medición · Corrección · Barrido Genezi · RIR",
            icon = Icons.Filled.Speaker,
            accent = Accent517.cyan,
            onClick = { onOpenOuter(IvannaRoute.MI_SALA) }
        )
        QuickLinkCard517(
            title = "Mi equipo",
            subtitle = "Salida · Bocinas · Perfil Genezi · Hi-Res",
            icon = Icons.Filled.Headphones,
            accent = Accent517.cyan,
            onClick = { onOpenOuter(IvannaRoute.MI_EQUIPO) }
        )
        QuickLinkCard517(
            title = "Escucha magistral",
            subtitle = "Orbe vivo · Archivo IVANNA",
            icon = Icons.Filled.GraphicEq,
            accent = Accent517.gold,
            onClick = { onOpenOuter(IvannaRoute.ESCUCHA_MAGISTRAL) }
        )
        QuickLinkCard517(
            title = "Aprende",
            subtitle = "La guía en español · Glosario · Qué es cada control",
            icon = Icons.Filled.School,
            accent = Accent517.green,
            onClick = { onOpenOuter(IvannaRoute.APRENDE) }
        )
        QuickLinkCard517(
            title = "Medir mi cabeza (Ψ)",
            subtitle = "Foto + tarjeta: el radio de ORBE hecho a tu medida",
            icon = Icons.Filled.Hearing,
            accent = Accent517.violet,
            onClick = { onOpenOuter(IvannaRoute.HEAD_MEASURE) }
        )
        QuickLinkCard517(
            title = "Música local",
            subtitle = "Tus archivos, por la cadena magistral al 100%",
            icon = Icons.Filled.MusicNote,
            accent = Accent517.amber,
            onClick = { onOpenOuter(IvannaRoute.MUSICA_LOCAL) }
        )
        // Micrófono: recordatorio honesto de por qué existe el permiso.
        Row(
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp),
            modifier = Modifier.padding(top = 4.dp)
        ) {
            androidx.compose.material3.Icon(
                Icons.Filled.Mic,
                contentDescription = null,
                tint = TextMuted517,
                modifier = Modifier.size(16.dp)
            )
            Text(
                "El micrófono solo se usa para medir tu sala y tu cabeza. Nada se graba sin que tú lo pidas.",
                color = TextMuted517,
                style = MaterialTheme.typography.bodySmall,
                modifier = Modifier.weight(1f)
            )
        }
        Spacer(Modifier.height(8.dp))
    }
}
