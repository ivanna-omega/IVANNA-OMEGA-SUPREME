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
import androidx.compose.material.icons.filled.GridView
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.LibraryMusic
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
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.livedata.observeAsState
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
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
import com.ivanna.omega.audio.ProfilesLoader
import com.ivanna.omega.audio.AdaptiveMode
import com.ivanna.omega.audio.IvannaBridgePlayer
import com.ivanna.omega.audio.OmegaMetrics
import com.ivanna.omega.audio.PipelineState
import com.ivanna.omega.audio.RouteLifecycle
import com.ivanna.omega.audio.RouteSelection
import com.ivanna.omega.audio.VoiceProtectionManager
import com.ivanna.omega.dsp.DSPState
import com.ivanna.omega.core.ParameterStore
import com.ivanna.omega.ui.FusedOperatorsScreen
import com.ivanna.omega.ui.FusionSection
import com.ivanna.omega.ui.IvannaRoute
import com.ivanna.omega.ui.MiSalaScreen
import com.ivanna.omega.ui.ProfileSelectorScreen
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
 * REORG 524: 5 pestañas, en el orden de la investigación (ESCUCHA →
 * OPERADORES → SALA Y MEDICIÓN → PERFILES → SISTEMA):
 * 1. ESCUCHA (casa, dorada cuando está activa) — Escucha518Screen: lo
 *    diario (buscador, estado del motor, "AHORA ESTOY ESCUCHANDO",
 *    MEDIR, A/B, tarjetas ORBE·Ω / HOLOS·Ω de lectura y el EQ como
 *    espejo de ARMONÍA). La antigua CONSOLA, renombrada.
 * 2. OPERADORES (Ω) — FusedOperatorsScreen, los 7 operadores fusionados
 *    en orden de cadena de señal.
 * 3. SALA (rejilla) — MiSalaScreen (la pantalla existente, sin copiar),
 *    con la línea de calibración de cabeza + MEDIR CABEZA.
 * 4. PERFILES (música) — ProfileSelectorScreen con el mismo cableado
 *    que el composable "profiles" de MainActivity (dos niveles: los
 *    siete Hard Rock 70s destacados + el resto).
 * 5. SISTEMA (engranaje) — System517Screen (el hub existente, sin copiar).
 *
 * La pestaña EQ salió del dock (REORG 524, DUP-01): el EQ vive como
 * espejo de ARMONÍA al final de ESCUCHA; no hay dos EQs.
 *
 * Misma firma que Magistral517Scaffold (LEGACY 518, ver Navigation517.kt):
 * MainActivity no cambia; solo cambia el delegado en MainScaffold.
 *
 * PENDIENTES / LÍMITES HONESTOS (no se fingen):
 * - El espectro de ESCUCHA sigue el nivel vivo (RMS/pico), NO es un
 *   FFT por banda: no hay fuente de espectro por banda cableada a esta
 *   pantalla. Si se quiere espectro real por banda, hay que alimentar
 *   ESCUCHA desde el visualizador Bark64 / FftOscilloscopePanel.
 * - El avatar central es el logo de IVANNA: la foto de la esposa de Esse
 *   no está en el repo como drawable (ver KDoc de Escucha518Screen).
 * - El EQ es el tonal fusionado (ARMONÍA); Eq518Screen es su espejo en
 *   ESCUCHA. La corrección de sala de 10 bandas vive en
 *   FusedControls.listenerRoom y se ajusta en OPERADORES / MI SALA.
 * - THD+N muestra telemetría viva cuando la hay; sin lectura muestra
 *   "—" (auditoría 521 §5, ítem 14: nunca un número sin medir).
 */
private data class NavTab518(val route: String, val label: String, val icon: ImageVector?)

// Rutas de pestaña 518 (las usan también Escucha518Screen para saltar
// de pestaña desde el buscador y desde "AHORA ESTOY ESCUCHANDO").
private val TABS518 = listOf(
    NavTab518("tab518_escucha", "Escucha", Icons.Filled.Home),
    NavTab518("tab518_operadores", "Operadores", null), // Ω: texto, no hay icono Ω en Material.
    NavTab518("tab518_sala", "Sala", Icons.Filled.GridView),
    NavTab518("tab518_perfiles", "Perfiles", Icons.Filled.LibraryMusic),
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
                // ── ESCUCHA (Home; antigua CONSOLA, REORG 524) ──────────
                composable(TABS518[0].route) {
                    Escucha518Screen(
                        dsp = dsp,
                        metrics = metrics,
                        onOpenOperadores = { section ->
                            fusionSection = section
                            goTab(TABS518[1].route)
                        },
                        onOpenOuter = { route -> outerNav.navigate(route) },
                        onOpenTab = ::goTab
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

                // ── SALA Y MEDICIÓN (pantalla existente, sin copiar) ────
                composable(TABS518[2].route) {
                    MiSalaScreen(
                        onBack = { goTab(TABS518[0].route) },
                        onOpenRirSaf = { outerNav.navigate(IvannaRoute.AUDIO_CONTROL_HUB) },
                        // 520 ítem 3 (P0): el barrido Genezi vive en
                        // CONTROL_CLASICO (ControlTabScreen /
                        // GeneziSweepRecorder); antes volvía a la pestaña
                        // ESCUCHA. Esta es además la entrada visible a
                        // CONTROL_CLASICO desde la UI 518 (era huérfana).
                        onOpenControl = { outerNav.navigate(IvannaRoute.CONTROL_CLASICO) },
                        onOpenHeadMeasure = { outerNav.navigate(IvannaRoute.HEAD_MEASURE) }
                    )
                }

                // ── PERFILES (mismo cableado que MainActivity "profiles") ─
                // REORG 524: los perfiles salen del menú enterrado y
                // tienen pestaña propia (dos niveles: siete Hard Rock
                // 70s destacados + el resto, como en ProfileSelectorScreen).
                composable(TABS518[3].route) {
                    val context = LocalContext.current
                    val profiles = remember { ProfilesLoader.load(context) }
                    val metadata = remember { ProfilesLoader.loadMetadata(context) }
                    val profileBridge = remember { com.ivanna.omega.ProfileManagerBridge(context) }
                    val profileStore = remember { ParameterStore(context) }
                    var activeProfileId by remember {
                        mutableStateOf(profileStore.getCurrentAudioProfileId())
                    }
                    LaunchedEffect(Unit) {
                        val saved = profileStore.getCurrentAudioProfileId() ?: return@LaunchedEffect
                        val profile = profiles.find { it.id == saved } ?: return@LaunchedEffect
                        profileBridge.applyProfile(profile.id, dsp.value) { updatedDsp ->
                            dsp.value = updatedDsp
                        }
                    }
                    ProfileSelectorScreen(
                        profiles = profiles,
                        metadata = metadata,
                        currentId = activeProfileId,
                        onApply = { profile ->
                            profileBridge.applyProfile(profile.id, dsp.value) { updatedDsp ->
                                dsp.value = updatedDsp
                            }
                            activeProfileId = profile.id
                            profileStore.setCurrentAudioProfileId(profile.id)
                        },
                        onClose = { goTab(TABS518[0].route) }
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
