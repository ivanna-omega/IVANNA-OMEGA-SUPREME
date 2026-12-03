package com.ivanna.omega.ui.boceto518

import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleIn
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.GraphicEq
import androidx.compose.material.icons.filled.GridView
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.NavigationBarItemDefaults
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.livedata.observeAsState
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.navigation.NavGraph.Companion.findStartDestination
import androidx.navigation.NavHostController
import androidx.navigation.compose.NavHost
import androidx.navigation.compose.composable
import androidx.navigation.compose.currentBackStackEntryAsState
import androidx.navigation.compose.rememberNavController
import com.ivanna.omega.audio.AdaptiveBackend
import com.ivanna.omega.audio.AdaptiveMode
import com.ivanna.omega.audio.IvannaBridgePlayer
import com.ivanna.omega.audio.OmegaMetrics
import com.ivanna.omega.audio.PipelineState
import com.ivanna.omega.audio.RouteLifecycle
import com.ivanna.omega.audio.RouteSelection
import com.ivanna.omega.audio.VoiceProtectionManager
import com.ivanna.omega.dsp.DSPState
import com.ivanna.omega.ui.FusedOperatorsScreen
import com.ivanna.omega.ui.FusionSection
import com.ivanna.omega.ui.IvannaRoute
import com.ivanna.omega.ui.MiSalaScreen
import com.ivanna.omega.ui.magistral517.Accent517
import com.ivanna.omega.ui.magistral517.Ivanna517Theme
import com.ivanna.omega.ui.magistral517.Motion517
import com.ivanna.omega.ui.magistral517.Outline517
import com.ivanna.omega.ui.magistral517.System517Screen
import com.ivanna.omega.ui.magistral517.TextMuted517
import com.ivanna.omega.ui.theme.MagistralVoid
import com.ivanna.omega.ui.theme.ObsidianSoft

/**
 * Scaffold518 — la cáscara de la app según el boceto 518 de Esse.
 *
 * 5 pestañas, en el orden del boceto:
 * 1. CONSOLA (casa, dorada cuando está activa) — la pantalla del boceto:
 *    tarjeta con isla, espectro, IN/OUT, estadísticas, IVANNA ACTIVA y
 *    las tarjetas ORBE·Ω / HOLOS·Ω.
 * 2. OPERADORES (Ω) — FusedOperatorsScreen, los 7 operadores fusionados.
 * 3. EQ (onda) — Eq518Screen, las 4 bandas del DSP vivo + maestro.
 * 4. SALA (rejilla) — MiSalaScreen (la pantalla existente, sin copiar).
 * 5. SISTEMA (engranaje) — System517Screen (el hub existente, sin copiar).
 *
 * Misma firma que Magistral517Scaffold (LEGACY 518, ver Navigation517.kt):
 * MainActivity no cambia; solo cambia el delegado en MainScaffold.
 *
 * PENDIENTES / LÍMITES HONESTOS (no se fingen):
 * - El espectro de la consola sigue el nivel vivo (RMS/pico), NO es un
 *   FFT por banda: no hay fuente de espectro por banda cableada a esta
 *   pantalla. Si se quiere espectro real por banda, hay que alimentar la
 *   consola desde el visualizador Bark64 / FftOscilloscopePanel.
 * - El avatar central es el logo de IVANNA: la foto de la esposa de Esse
 *   no está en el repo como drawable (ver KDoc de Consola518Screen).
 * - El EQ son las 4 bandas de DSPState (low/mid/high/presence). La
 *   corrección de sala de 10 bandas vive en FusedControls.listenerRoom
 *   y se ajusta en OPERADORES / MI SALA, no aquí.
 * - THD+N muestra telemetría viva cuando la hay; sin lectura muestra el
 *   piso MEDIDO −180.8 dB (no un 0 ni un valor inventado al vuelo).
 */
private data class NavTab518(val route: String, val label: String, val icon: ImageVector?)

private val TABS518 = listOf(
    NavTab518("tab518_consola", "Consola", Icons.Filled.Home),
    NavTab518("tab518_operadores", "Operadores", null), // Ω: texto, no hay icono Ω en Material.
    NavTab518("tab518_eq", "EQ", Icons.Filled.GraphicEq),
    NavTab518("tab518_sala", "Sala", Icons.Filled.GridView),
    NavTab518("tab518_sistema", "Sistema", Icons.Filled.Settings)
)

@Composable
fun Scaffold518(
    outerNav: NavHostController,
    dsp: MutableState<DSPState>,
    adaptiveBack: AdaptiveBackend,
    voiceMgr: VoiceProtectionManager,
    metrics: OmegaMetrics = OmegaMetrics(),
    adaptiveMode: AdaptiveMode = AdaptiveMode.NATURAL,
    onAdaptiveModeChange: (AdaptiveMode) -> Unit = {},
    adaptiveIntensity: Float = 50f,
    onAdaptiveIntensityChange: (Float) -> Unit = {},
    routeState: PipelineState = PipelineState(),
    player: IvannaBridgePlayer,
    captureActive: Boolean = false,
    onToggleCapture: () -> Unit = {},
    onPausePlayback: () -> Unit = {},
    routeSelection: RouteSelection = RouteSelection.AUTO,
    routeLifecycle: RouteLifecycle = RouteLifecycle.OFF,
    routeDetail: String = "",
    onSelectRoute: (RouteSelection) -> Unit = {}
) {
    val tabNav = rememberNavController()
    val entry by tabNav.currentBackStackEntryAsState()
    val current = entry?.destination?.route
    val voiceActive by voiceMgr.voiceProtectionActive.observeAsState(false)
    // Ancla de sección de FUSIÓN: la consola abre OPERADORES en la ficha
    // de ORBE u HOLOS; el dock abre OPERADORES sin ancla (todo abierto).
    var fusionSection by remember { mutableStateOf<FusionSection?>(null) }

    fun goTab(route: String) {
        if (current != route) {
            tabNav.navigate(route) {
                popUpTo(tabNav.graph.findStartDestination().id) { saveState = true }
                launchSingleTop = true
                restoreState = true
            }
        }
    }

    Ivanna517Theme {
        Scaffold(
            containerColor = MagistralVoid,
            bottomBar = {
                // Dock flotante dorado (boceto 518): la pestaña activa es
                // dorada; las demás, gris apagado. Igual cáscara que la 517.
                Surface(
                    modifier = Modifier.fillMaxWidth().padding(start = 10.dp, end = 10.dp, top = 4.dp, bottom = 7.dp),
                    shape = RoundedCornerShape(23.dp),
                    color = ObsidianSoft.copy(alpha = 0.98f),
                    border = BorderStroke(1.dp, Outline517.copy(alpha = 0.55f)),
                    shadowElevation = 12.dp
                ) {
                    NavigationBar(
                        modifier = Modifier.fillMaxWidth(),
                        containerColor = Color.Transparent,
                        tonalElevation = 0.dp,
                        windowInsets = WindowInsets(0.dp)
                    ) {
                        TABS518.forEach { tab ->
                            val selected = current == tab.route
                            NavigationBarItem(
                                selected = selected,
                                onClick = {
                                    if (tab.route == TABS518[1].route) fusionSection = null
                                    goTab(tab.route)
                                },
                                icon = {
                                    if (tab.icon != null) {
                                        Icon(
                                            tab.icon,
                                            contentDescription = tab.label,
                                            modifier = Modifier.size(if (selected) 24.dp else 21.dp)
                                        )
                                    } else {
                                        Text(
                                            "Ω",
                                            style = MaterialTheme.typography.titleLarge,
                                            fontWeight = FontWeight.Bold,
                                            color = if (selected) Accent517.gold else TextMuted517
                                        )
                                    }
                                },
                                label = { Text(tab.label, style = MaterialTheme.typography.labelSmall, maxLines = 1) },
                                colors = NavigationBarItemDefaults.colors(
                                    selectedIconColor = Accent517.gold,
                                    selectedTextColor = Accent517.gold,
                                    indicatorColor = Accent517.gold.copy(alpha = 0.16f),
                                    unselectedIconColor = TextMuted517,
                                    unselectedTextColor = TextMuted517
                                )
                            )
                        }
                    }
                }
            }
        ) { padding ->
            NavHost(
                navController = tabNav,
                startDestination = TABS518[0].route,
                modifier = Modifier.padding(padding),
                enterTransition = {
                    fadeIn(animationSpec = Motion517.fadeDefault()) +
                        scaleIn(initialScale = 0.98f, animationSpec = Motion517.defaultSpatial())
                },
                exitTransition = { fadeOut(animationSpec = Motion517.fadeFast()) }
            ) {
                // ── CONSOLA (pantalla del boceto 518) ────────────────────
                composable(TABS518[0].route) {
                    Consola518Screen(
                        dsp = dsp,
                        metrics = metrics,
                        onOpenOperadores = { section ->
                            fusionSection = section
                            goTab(TABS518[1].route)
                        },
                        onOpenOuter = { route -> outerNav.navigate(route) }
                    )
                }

                // ── OPERADORES (pantalla existente, sin copiar) ──────────
                composable(TABS518[1].route) {
                    FusedOperatorsScreen(
                        onBack = { goTab(TABS518[0].route) },
                        onOpenHeadMeasure = { outerNav.navigate(IvannaRoute.HEAD_MEASURE) },
                        onOpenFisicaNueva = { outerNav.navigate(IvannaRoute.FISICA_NUEVA) },
                        onOpenAprende = { outerNav.navigate(IvannaRoute.APRENDE) },
                        section = fusionSection
                    )
                }

                // ── EQ (bandas del DSP vivo) ─────────────────────────────
                composable(TABS518[2].route) {
                    Eq518Screen(dsp = dsp)
                }

                // ── SALA (pantalla existente, sin copiar) ────────────────
                composable(TABS518[3].route) {
                    MiSalaScreen(
                        onBack = { goTab(TABS518[0].route) },
                        onOpenRirSaf = { outerNav.navigate(IvannaRoute.AUDIO_CONTROL_HUB) },
                        // 520 ítem 3 (P0): el barrido Genezi vive en
                        // CONTROL_CLASICO (ControlTabScreen /
                        // GeneziSweepRecorder); antes volvía a la pestaña
                        // CONSOLA. Esta es además la entrada visible a
                        // CONTROL_CLASICO desde la UI 518 (era huérfana).
                        onOpenControl = { outerNav.navigate(IvannaRoute.CONTROL_CLASICO) }
                    )
                }

                // ── SISTEMA (hub existente, sin copiar) ──────────────────
                composable(TABS518[4].route) {
                    System517Screen(
                        voiceProtectionEnabled = voiceActive,
                        onVoiceProtectionChange = { voiceMgr.toggle() },
                        onOpenOuter = { route -> outerNav.navigate(route) }
                    )
                }
            }
        }
    }
}
