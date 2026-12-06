package com.ivanna.omega.ui.magistral517

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Assessment
import androidx.compose.material.icons.filled.AutoAwesome
import androidx.compose.material.icons.filled.BarChart
import androidx.compose.material.icons.filled.Chat
import androidx.compose.material.icons.filled.Dashboard
import androidx.compose.material.icons.filled.Folder
import androidx.compose.material.icons.filled.GraphicEq
import androidx.compose.material.icons.filled.Headphones
import androidx.compose.material.icons.filled.Hearing
import androidx.compose.material.icons.filled.HighQuality
import androidx.compose.material.icons.filled.Hub
import androidx.compose.material.icons.filled.LibraryMusic
import androidx.compose.material.icons.filled.Memory
import androidx.compose.material.icons.filled.MusicVideo
import androidx.compose.material.icons.filled.Person
import androidx.compose.material.icons.filled.Psychology
import androidx.compose.material.icons.filled.School
import androidx.compose.material.icons.filled.Science
import androidx.compose.material.icons.filled.Security
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.Speaker
import androidx.compose.material.icons.filled.Visibility
import androidx.compose.material.icons.filled.VpnKey
import androidx.compose.material.icons.filled.Wifi
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import com.ivanna.omega.BuildConfig
import com.ivanna.omega.audio.FusedControls
import com.ivanna.omega.core.ParameterStore
import com.ivanna.omega.ui.DevMode
import com.ivanna.omega.ui.IvannaRoute
import com.ivanna.omega.ui.theme.MagistralVoid
import com.ivanna.omega.ui.theme.TextSecondary

/**
 * SISTEMA 517 — el hub reorganizado.
 *
 * Antes: una lista plana de ~30 tarjetas indistinguibles (el mismo punto de
 * color como «icono», títulos en mayúsculas sin orden). Ahora: 4 grupos con
 * un porqué cada uno, icono real por tarjeta, y lo de diagnóstico detrás del
 * Modo desarrollador (7 toques en la versión), como siempre.
 *
 * Grupos (en orden de uso, no alfabético):
 * 1. ESCUCHA DIARIA — lo que se abre cada día.
 * 2. MI EQUIPO Y MI SALA — lo que se configura una vez y se revisa a veces.
 * 3. SISTEMA Y SALUD — el estado de la máquina.
 * 4. MODO DESARROLLADOR — diagnóstico interno, solo si se activa.
 *
 * Regla: cada destino del NavHost tiene su tarjeta aquí o en el dock. Si
 * una ruta no aparece ni aquí ni en el dock, es huérfana y el script de
 * verificación la caza (ver `scripts/verify_ui_517.py`, A4).
 */
@Composable
fun System517Screen(
    voiceProtectionEnabled: Boolean,
    onVoiceProtectionChange: (Boolean) -> Unit,
    onOpenOuter: (String) -> Unit,
    modifier: Modifier = Modifier
) {
    val context = LocalContext.current
    var showSettings by remember { mutableStateOf(false) }
    var devEnabled by remember { mutableStateOf(DevMode.isEnabled(context)) }
    var versionTaps by remember { mutableStateOf(0) }
    var resetMessage by remember { mutableStateOf("") }
    val versionName = runCatching { BuildConfig.VERSION_NAME }.getOrDefault("?")
    val versionCode = runCatching { BuildConfig.VERSION_CODE }.getOrDefault(0)

    Column(
        modifier = modifier
            .fillMaxSize()
            .background(MagistralVoid)
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 16.dp, vertical = 20.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        // ── 1 · Escucha diaria ────────────────────────────────────────────
        SectionHeader517(
            kicker = "IVANNA  /  SISTEMA",
            title = "Sistema",
            subtitle = "Todo lo que no es escuchar, ordenado por cuánto se usa.",
            accent = Accent517.amber
        )
        SectionHeader517(
            kicker = "IVANNA  /  CADA DÍA",
            title = "Escucha diaria",
            subtitle = "Lo que se abre cada día. Sin Modo desarrollador.",
            accent = Accent517.green
        )
        QuickLinkCard517("Escucha magistral", "Orbe vivo · Archivo IVANNA", Icons.Filled.GraphicEq, Accent517.cyan) { onOpenOuter(IvannaRoute.ESCUCHA_MAGISTRAL) }
        QuickLinkCard517("Física nueva", "Ω · Σ · LGN · GENEZI por secciones", Icons.Filled.Science, Accent517.green) { onOpenOuter(IvannaRoute.FISICA_NUEVA) }
        QuickLinkCard517("Mi sala", "Medición · Corrección · Barrido Genezi · RIR", Icons.Filled.Speaker, Accent517.cyan) { onOpenOuter(IvannaRoute.MI_SALA) }
        QuickLinkCard517("Mi equipo", "Salida · Bocinas · Perfil Genezi · Hi-Res", Icons.Filled.Headphones, Accent517.cyan) { onOpenOuter(IvannaRoute.MI_EQUIPO) }
        QuickLinkCard517("Salud del sistema", "Magisk · Ruta B · Térmica · Latencia", Icons.Filled.Assessment, Accent517.amber) { onOpenOuter(IvannaRoute.SALUD_SISTEMA) }
        QuickLinkCard517("Aprende", "La guía en español · Glosario · Qué es cada control", Icons.Filled.School, Accent517.green) { onOpenOuter(IvannaRoute.APRENDE) }
        // LICENCIA (v2.5.529): en AMBOS sabores. Quien compra el código
        // en demo lo activa aquí, sin reinstalar; la full lee la misma
        // clave guardada (mismo applicationId).
        QuickLinkCard517("Mi licencia", "Código de activación · Plan · Caducidad", Icons.Filled.VpnKey, Accent517.gold) { onOpenOuter(IvannaRoute.LICENSE) }

        // ── 2 · Equipo y sala ─────────────────────────────────────────────
        SectionHeader517(
            kicker = "IVANNA  /  EQUIPO",
            title = "Mi equipo y mi sala",
            subtitle = "Se configura una vez, se revisa de vez en cuando.",
            accent = Accent517.cyan
        )
        QuickLinkCard517("Perfiles de usuario", "Bandas auditivas · EQ precalibrado · Perfil activo", Icons.Filled.Person, Accent517.amber) { onOpenOuter("profiles") }
        QuickLinkCard517("Audio Hi-Res", "Selector de frecuencia 16..384 kHz y profundidad de bits", Icons.Filled.HighQuality, Accent517.cyan) { onOpenOuter("hires") }
        QuickLinkCard517("Medir mi cabeza (Ψ)", "Foto + tarjeta: el radio de ORBE hecho a tu medida", Icons.Filled.Hearing, Accent517.violet) { onOpenOuter(IvannaRoute.HEAD_MEASURE) }
        QuickLinkCard517("SOFA · AF · RIR · SAF", "Panel de motores avanzados", Icons.Filled.Folder, Accent517.cyan) { onOpenOuter(IvannaRoute.AUDIO_CONTROL_HUB) }

        // ── 3 · Sistema y salud ───────────────────────────────────────────
        SectionHeader517(
            kicker = "IVANNA  /  SALUD",
            title = "Sistema y salud",
            subtitle = "El estado de la máquina, sin rodeos.",
            accent = Accent517.amber
        )
        QuickLinkCard517("Magisk Module Status", "Daemon RT · Ruta B · Sesión", Icons.Filled.Security, Accent517.amber) { onOpenOuter("magisk") }
        QuickLinkCard517("Vista de Dios · Flota", "Ciclos del consejo · Rondas · Veredictos", Icons.Filled.Visibility, Accent517.cyan) { onOpenOuter(IvannaRoute.FLEET_VIEW) }
        QuickLinkCard517("Estado de red / Telemetría", "Latencia · Socket IPC · Puertos", Icons.Filled.Wifi, Accent517.cyan) { onOpenOuter(IvannaRoute.NETWORK) }

        // Acerca de / versión: 7 toques activan o desactivan el Modo desarrollador.
        QuickLinkCard517(
            "Acerca de · IVANNA v$versionName ($versionCode)",
            if (devEnabled) "Modo desarrollador: ACTIVADO · toca 7 veces para apagarlo"
            else "Toca 7 veces para activar el Modo desarrollador",
            Icons.Filled.Dashboard,
            Accent517.cyan
        ) {
            versionTaps++
            if (versionTaps >= DevMode.TAPS_TO_TOGGLE) {
                versionTaps = 0
                val next = !DevMode.isEnabled(context)
                DevMode.setEnabled(context, next)
                devEnabled = next
            }
        }

        // ── Ajustes (colapsados) ──────────────────────────────────────────
        ControlCard517(
            title = if (showSettings) "Ajustes · abiertos" else "Ajustes",
            subtitle = "Sensor acústico · VoiceProtection · Restablecer valores",
            icon = Icons.Filled.Settings,
            accent = Accent517.gold,
            onHelp = { showSettings = !showSettings }
        ) {
            if (!showSettings) {
                Text(
                    "Toca el icono ⓘ para abrir los ajustes.",
                    color = TextSecondary,
                    style = MaterialTheme.typography.bodySmall
                )
            } else {
                Text(
                    "Sensor acústico: se activa con el permiso de micrófono al medir la sala " +
                        "(CONTROL → Sala) o desde el ajuste del sensor. Sin permiso, Φ corre " +
                        "en APROXIMADO fail-closed.",
                    color = TextSecondary, style = MaterialTheme.typography.bodySmall
                )
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween
                ) {
                    Text(
                        "VoiceProtection: protege la voz al cambiar de app.",
                        color = TextSecondary, style = MaterialTheme.typography.bodySmall,
                        modifier = Modifier.weight(1f)
                    )
                    androidx.compose.material3.Switch(
                        checked = voiceProtectionEnabled,
                        onCheckedChange = { onVoiceProtectionChange(it) }
                    )
                }
                OutlinedButton(onClick = {
                    runCatching {
                        val store = ParameterStore(context)
                        store.saveFusedControls(FusedControls())
                        store.setCurrentAudioProfileId(null)
                        // REORG 524 (DUP-17): el safeSetFusedNeutral() salió
                        // de aquí. Era el segundo "restablecer": empujaba el
                        // NEUTRO (todo a 0) al motor, no los valores de
                        // fábrica, y duplicaba el botón de OPERADORES
                        // ("VALORES DE FÁBRICA", que sí empuja la fábrica en
                        // vivo). Este botón solo restaura la fábrica
                        // persistida y borra el perfil; el motor la toma al
                        // aplicar el próximo perfil o al reabrir.
                    }
                    resetMessage = "Fusión restablecida a valores de fábrica y perfil borrado (al abrir, vuelve Rock 70s)."
                }) { Text("RESTABLECER Y BORRAR PERFIL") }
                if (resetMessage.isNotEmpty()) {
                    Text(resetMessage, color = TextSecondary, style = MaterialTheme.typography.bodySmall)
                }
            }
        }

        // ── 4 · Modo desarrollador: diagnósticos internos ─────────────────
        if (devEnabled) {
            SectionHeader517(
                kicker = "IVANNA  /  DESARROLLO",
                title = "Modo desarrollador",
                subtitle = "Diagnóstico interno · no es escucha diaria.",
                accent = Accent517.green
            )
            // 520 ítem 8 (P1): UNA sola entrada de laboratorio. Antes
            // esta tarjeta abría "lab" (IvannaLabScreen, sin FotoHolo)
            // mientras CONSOLA ··· → LABORATORIO abría "laboratorio"
            // (LaboratorioScreen, con FotoHolo). Ahora ambas apuntan a
            // la misma ruta laboratorio.
            QuickLinkCard517("Laboratorio", "Diagnóstico interno · FotoHolo · Spatial", Icons.Filled.Science, Accent517.green) { onOpenOuter(IvannaRoute.LABORATORIO) }
            QuickLinkCard517("Estado de motores", "RouteDspCalibrator · USB Pro · HRTF · Backend · Daemon", Icons.Filled.Memory, Accent517.cyan) { onOpenOuter("engines_status") }
            QuickLinkCard517("Centro de control OEM++", "Dashboard · HRTF · SAF/RIR · IA · Térmico · Telemetría", Icons.Filled.Dashboard, Accent517.cyan) { onOpenOuter("oem_dashboard") }
            QuickLinkCard517("✦ 5 Ejes de Supremacía", "Celosía · CVNN · SNN-HOA · Pinna INR · Farrow", Icons.Filled.Hub, Accent517.green) { onOpenOuter(IvannaRoute.SUPREME_AXES_HUB) }
            QuickLinkCard517("Ivanna Assistant", "Inteligencia acústica conversacional", Icons.Filled.Chat, Accent517.cyan) { onOpenOuter(IvannaRoute.IVANNA_ASSISTANT) }
            QuickLinkCard517("Prueba ABX", "Validación perceptual", Icons.Filled.Science, Accent517.magenta) { onOpenOuter(IvannaRoute.ABX_TEST) }
            QuickLinkCard517("Benchmark & Evidence", "Telemetría y validación acústica", Icons.Filled.Assessment, Accent517.magenta) { onOpenOuter("benchmark") }
            QuickLinkCard517("Fase 7: Hegemonía", "Computer Vision & AutoEQ", Icons.Filled.AutoAwesome, Accent517.magenta) { onOpenOuter("phase7") }
            QuickLinkCard517("WFS · Calibración de sala", "Posición X/Y/Z · Preset 7ch", Icons.Filled.Speaker, Accent517.magenta) { onOpenOuter("wfs_calibration") }
            QuickLinkCard517("Visualizador de espectro", "FFT 64-Band · Bark Perceptual", Icons.Filled.BarChart, Accent517.cyan) { onOpenOuter("visualizer") }
            QuickLinkCard517("Music Intelligence", "Análisis musical en tiempo real", Icons.Filled.LibraryMusic, Accent517.green) { onOpenOuter("music_intelligence") }
            QuickLinkCard517("Conciertos legendarios", "Los 30 mejores conciertos de rock", Icons.Filled.MusicVideo, Accent517.amber) { onOpenOuter(IvannaRoute.ROCK_CONCERTS) }
            QuickLinkCard517("Adaptativo (motor)", "AdaptiveEngineScreen · motor adaptativo", Icons.Filled.Psychology, Accent517.cyan) { onOpenOuter("adaptive") }
            QuickLinkCard517("Cognitivo (Activity)", "Dashboard cognitivo en Activity separada", Icons.Filled.Psychology, Accent517.cyan) { onOpenOuter("cognitive_dash") }
        }
        Spacer(Modifier.height(8.dp))
    }
}
