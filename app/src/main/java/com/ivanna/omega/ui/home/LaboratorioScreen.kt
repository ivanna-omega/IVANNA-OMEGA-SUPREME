package com.ivanna.omega.ui.home

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.navigation.NavHostController
import com.ivanna.omega.audio.AdaptiveBackend
import com.ivanna.omega.audio.toSnapshot
import com.ivanna.omega.ui.AdaptiveEngineStatusCard
import com.ivanna.omega.ui.DevMode
import com.ivanna.omega.ui.FftOscilloscopePanel
import com.ivanna.omega.ui.IvannaLabScreen
import com.ivanna.omega.ui.NeuroLoopPanel
import com.ivanna.omega.ui.OmegaControlCard
import com.ivanna.omega.ui.SpatialAudioPanel
import com.ivanna.omega.ui.SpatialControlPanel
import com.ivanna.omega.ui.TinyMlClassifierPanel
import com.ivanna.omega.ui.ToggleSwitch
import com.ivanna.omega.ui.theme.AuroraCyan
import com.ivanna.omega.ui.theme.MagistralGold
import com.ivanna.omega.ui.theme.ObsidianVoid
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary

/**
 * LaboratorioScreen — OCULTO PERO ENCONTRABLE, con nombre (informe §5).
 *
 * Resuelve la auditoría visual A10: 17 entradas escondidas tras 7 toques
 * secretos en la versión. Ahora la entrada es visible y nombrada en SISTEMA
 * ("LABORATORIO · DIAGNÓSTICO INTERNO") y aquí cada destino tiene su grupo
 * nombrado (Motores, OEM++, 5 Ejes, Validación, Inteligencia, Espacial,
 * Sala/HRTF, Entretenimiento). La activación del modo desarrollador es un
 * interruptor explícito arriba, no un ritual: cada destino sigue detrás de
 * DevGate en MainActivity (defensa en profundidad, sin tocar).
 *
 * PANELES CLÁSICOS (legacy): la ruta se eliminó en la 518 (D9);
 * los paneles que alojaba viven aquí (PanelOrfano) o se eliminaron (D8).
 *
 * T5 (2026-11-30, Frente 5): sección «PANELES MONTADOS · T5» con los 7
 * paneles huérfanos rescatados (Spatial ×2, Ω, Neuro, TinyML,
 * FFT, Adaptive-telemetría). Se montan inline con estado local (sin rutas
 * nuevas: el NavHost vive en MainActivity, fuera del alcance de T5) y tras
 * el mismo interruptor de modo desarrollador que los 26 destinos (sin él,
 * solo se muestra el aviso). `AdaptiveControlsCard` se eliminó en la 518
 * (D11): era duplicado exacto de AdaptiveEngineScreen.
 */
/**
 * Panel huérfano rescatado por T5 (Frente 5): qué se monta y en qué grupo.
 * El hogar canónico de Ω / Neuro es su grupo Nivel 2 en FUSIÓN
 * (Física Nueva / Inteligencia / Dinámica); mientras el frente que posee
 * FusedOperatorsScreen no los reubique, viven aquí, alcanzables y
 * nombrados, en vez de invisibles.
 */
private enum class PanelOrfano(
    val titulo: String,
    val subtitulo: String,
    val grupo: String,
) {
    SPATIAL_AUDIO(
        "SPATIAL AUDIO · PINN + FOTOHOLO",
        "HRTF · RIR · SAF · híbrido · Cochlear · FotoHolo · 5 Ejes",
        "Espacial",
    ),
    SPATIAL_CONTROL(
        "CONTROL ESPACIAL · HRTF/RIR/SAF",
        "Salas RIR medidas · datasets · upmixer 4-stems 3D",
        "Espacial",
    ),
    OMEGA(
        "Ω · UNIVERSAL",
        "Equipo · firma Harman · pre-compensación ILD",
        "Física Nueva",
    ),
    NEURO_LOOP(
        "NEURO-ACÚSTICA · BUCLE CERRADO",
        "Micrófono del teléfono o sensor UDP externo",
        "Inteligencia",
    ),
    TINYML(
        "CLASIFICADOR DE ESCENA · TINYML",
        "Voz/Música/Bajos/Silencio + Fatigue Index",
        "Inteligencia",
    ),
    FFT(
        "GENERADOR + OSCILOSCOPIO + FFT",
        "Señal de prueba · osciloscopio 1024 · espectro 64 bandas",
        "Validación",
    ),
    ADAPTIVE_STATUS(
        "ADAPTIVE ENGINE · TELEMETRÍA",
        "RMS/Peak/GR/ganancia/compresión/exciter/espacial/voz/margen",
        "Motores",
    ),
    // P1-8 (v2.5.522): la medición (THD/IMD/LUFS/SNR/Peak/True Peak)
    // vivía en la ruta paralela "lab" (IvannaLabScreen), huérfana desde
    // la 520 (nadie navegaba a ella). Ahora es un panel del laboratorio
    // unificado, no una ruta aparte. No se borra contenido.
    MEDICION(
        "MEDICIÓN · THD / IMD / LUFS",
        "THD · IMD · LUFS · SNR · Peak · True Peak (IvannaLabMonitor)",
        "Validación",
    ),
}

/** Host inline de las tarjetas huérfanas (las pantallas completas Spatial* se renderizan directas). */
@Composable
private fun PanelOrfanoHost(panel: PanelOrfano, onBack: () -> Unit) {
    Column(
        modifier = Modifier.fillMaxSize().background(ObsidianVoid)
            .verticalScroll(rememberScrollState())
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            IconButton(onClick = onBack) {
                Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Atrás", tint = AuroraCyan)
            }
            Text(
                panel.titulo, color = TextPrimary,
                style = MaterialTheme.typography.headlineMedium, fontWeight = FontWeight.Bold,
                modifier = Modifier.weight(1f)
            )
        }
        Text(
            "${panel.grupo} · ${panel.subtitulo}",
            color = TextSecondary, style = MaterialTheme.typography.bodyMedium
        )
        when (panel) {
            PanelOrfano.OMEGA -> OmegaControlCard()
            PanelOrfano.NEURO_LOOP -> NeuroLoopPanel()
            PanelOrfano.TINYML -> TinyMlClassifierPanel()
            PanelOrfano.FFT -> FftOscilloscopePanel()
            PanelOrfano.ADAPTIVE_STATUS -> AdaptiveStatusHost()
            // P1-8 (v2.5.522): SPATIAL_AUDIO/SPATIAL_CONTROL se
            // renderizan directos en LaboratorioScreen (when de
            // panelAbierto, arriba) y nunca llegan a este host; el
            // `Unit` anterior era una entrada muerta. Se montan aquí
            // también para que el host sea correcto si se le llama
            // directo (defensa, mismo destino que arriba).
            PanelOrfano.SPATIAL_AUDIO -> SpatialAudioPanel(onBack = onBack)
            PanelOrfano.SPATIAL_CONTROL -> SpatialControlPanel(onBack = onBack)
            // P1-8 (v2.5.522): la medición vive aquí (antes ruta "lab").
            PanelOrfano.MEDICION -> IvannaLabScreen()
        }
    }
}

/** Telemetría adaptativa en vivo para AdaptiveEngineStatusCard. */
@Composable
private fun AdaptiveStatusHost() {
    val context = LocalContext.current
    val backend = remember { AdaptiveBackend(context) }
    val telemetry by backend.telemetry.collectAsState()
    DisposableEffect(Unit) {
        backend.startTelemetry()
        onDispose { backend.stopTelemetry() }
    }
    AdaptiveEngineStatusCard(telemetry = telemetry.toSnapshot())
}

@Composable
fun LaboratorioScreen(outerNav: NavHostController, onBack: () -> Unit) {
    val context = LocalContext.current
    var devEnabled by remember { mutableStateOf(DevMode.isEnabled(context)) }
    var panelAbierto by remember { mutableStateOf<PanelOrfano?>(null) }
    // Panel T5 abierto: se renderiza en lugar de la lista (su propio onBack
    // vuelve aquí). Sin rutas nuevas: el NavHost es de MainActivity.
    when (panelAbierto) {
        PanelOrfano.SPATIAL_AUDIO -> {
            SpatialAudioPanel(onBack = { panelAbierto = null })
            return
        }
        PanelOrfano.SPATIAL_CONTROL -> {
            SpatialControlPanel(onBack = { panelAbierto = null })
            return
        }
        null -> Unit
        else -> {
            PanelOrfanoHost(panel = panelAbierto!!, onBack = { panelAbierto = null })
            return
        }
    }
    Column(
        modifier = Modifier.fillMaxSize().background(ObsidianVoid)
            .verticalScroll(rememberScrollState())
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        IconButton(onClick = onBack) {
            Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Atrás", tint = AuroraCyan)
        }
        Text("LABORATORIO", color = TextPrimary, style = MaterialTheme.typography.headlineMedium, fontWeight = FontWeight.Bold)
        Text(
            "Diagnóstico interno, no escucha diaria. Activa el modo desarrollador para abrir estos destinos; sin él, cada uno muestra su aviso.",
            color = TextSecondary, style = MaterialTheme.typography.bodyMedium
        )
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            ToggleSwitch(
                checked = devEnabled,
                onCheckedChange = {
                    DevMode.setEnabled(context, it)
                    devEnabled = it
                },
                accent = AuroraCyan
            )
            Text(
                if (devEnabled) "Modo desarrollador: ACTIVADO" else "Modo desarrollador: APAGADO",
                color = TextPrimary, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f)
            )
        }
        for ((grupo, destinos) in LAB_GROUPS) {
            Text(grupo, color = MagistralGold, style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.Bold)
            for (dest in destinos) {
                OutlinedButton(
                    onClick = { outerNav.navigate(dest.route) },
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                        Text(dest.titulo, style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.Bold)
                        Text(dest.subtitulo, color = TextSecondary, style = MaterialTheme.typography.bodySmall)
                    }
                }
            }
        }
        Text(
            "PANELES MONTADOS · T5 (HUÉRFANOS RESCATADOS)",
            color = MagistralGold, style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.Bold
        )
        if (devEnabled) {
            for (panel in PanelOrfano.entries) {
                OutlinedButton(
                    onClick = { panelAbierto = panel },
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                        Text(panel.titulo, style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.Bold)
                        Text(
                            "${panel.grupo} · ${panel.subtitulo}",
                            color = TextSecondary, style = MaterialTheme.typography.bodySmall
                        )
                    }
                }
            }
        } else {
            Text(
                "8 paneles con controles reales (Spatial ×2, Ω, Neuro, TinyML, FFT, Adaptive, Medición) viven aquí. Activa el modo desarrollador para abrirlos.",
                color = TextSecondary, style = MaterialTheme.typography.bodySmall
            )
        }
    }
}
