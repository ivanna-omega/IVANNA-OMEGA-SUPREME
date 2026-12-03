package com.ivanna.omega.ui.magistral517

import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleIn
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Home
import androidx.compose.material.icons.filled.Hub
import androidx.compose.material.icons.filled.MusicNote
import androidx.compose.material.icons.filled.Settings
import androidx.compose.material.icons.filled.Tune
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
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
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
import com.ivanna.omega.audio.VoiceProtectionManager
import com.ivanna.omega.dsp.DSPState
import com.ivanna.omega.ui.ControlTabScreen
import com.ivanna.omega.ui.FusedOperatorsScreen
import com.ivanna.omega.ui.IvannaRoute
import com.ivanna.omega.ui.LocalMusicScreen
import com.ivanna.omega.ui.theme.MagistralVoid
import com.ivanna.omega.ui.theme.ObsidianSoft

/**
 * Magistral517Scaffold — la cáscara nueva de la app.
 *
 * LEGACY 518 (2026-12-03, boceto de Esse): la entrada de la app es ahora
 * Scaffold518 (ui/boceto518, 5 pestañas CONSOLA · OPERADORES · EQ · SALA ·
 * SISTEMA). Esta cáscara 517 (ESCUCHA · CONTROLES · FUSIÓN · MÚSICA ·
 * SISTEMA) SE CONSERVA SIN BORRAR: si el boceto se revierte, MainScaffold
 * vuelve a delegar aquí con un cambio de una línea.
 *
 * 5 pestañas, en orden de uso (no alfabético, no histórico):
 * 1. ESCUCHA — el héroe: volumen, datos vivos, organismo, ruta.
 * 2. CONTROLES — todos los ajustes de sonido, en secciones con ayuda.
 * 3. FUSIÓN — los 7 operadores.
 * 4. MÚSICA — la música local por la cadena magistral.
 * 5. SISTEMA — todo lo demás, agrupado, con el diagnóstico detrás del
 *    Modo desarrollador.
 *
 * Cambios frente al dock viejo (4 tabs: CONTROL/MÚSICA/FUSIÓN/SYSTEM):
 * - ESCUCHA es pestaña propia: antes abrir la app era caer en una pared de
 *   controles; ahora es caer en lo que suena.
 * - CONTROLES se llama así (no «CONTROL»): es donde se CONTROLA el sonido,
 *   y su encabezado dice qué sección es y por qué.
 * - El dock sigue flotante (cristal, 23 dp), pero el indicador del tab
 *   activo crece con muelle expresivo y el icono se agranda: la forma dice
 *   dónde estás sin leer la etiqueta (M3E: la forma es señal).
 * - El cambio de tab usa fade + scale con muelle expresivo (PORQUÉ: el
 *   usuario debe sentir que CAMBIÓ de habitación, no que la pantalla
 *   parpadeó).
 *
 * Misma firma que el MainScaffold viejo: MainActivity no cambia.
 */
private data class NavTab517(val route: String, val label: String, val icon: ImageVector)

private val TABS517 = listOf(
    NavTab517("tab_escucha", "ESCUCHA", Icons.Filled.Home),
    NavTab517("tab_controles", "CONTROLES", Icons.Filled.Tune),
    NavTab517("tab_fusion", "FUSIÓN", Icons.Filled.Hub),
    NavTab517("tab_musica", "MÚSICA", Icons.Filled.MusicNote),
    NavTab517("tab_sistema", "SISTEMA", Icons.Filled.Settings)
)

@Deprecated(
    "LEGACY 518: la entrada es Scaffold518 (ui/boceto518). Se conserva sin borrar; " +
        "para revertir, MainScaffold vuelve a delegar aquí."
)
@Composable
fun Magistral517Scaffold(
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
    routeSelection: com.ivanna.omega.audio.RouteSelection = com.ivanna.omega.audio.RouteSelection.AUTO,
    routeLifecycle: com.ivanna.omega.audio.RouteLifecycle = com.ivanna.omega.audio.RouteLifecycle.OFF,
    routeDetail: String = "",
    onSelectRoute: (com.ivanna.omega.audio.RouteSelection) -> Unit = {}
) {
    val tabNav = rememberNavController()
    val entry by tabNav.currentBackStackEntryAsState()
    val current = entry?.destination?.route
    val voiceActive by voiceMgr.voiceProtectionActive.observeAsState(false)

    Ivanna517Theme {
        Scaffold(
            containerColor = MagistralVoid,
            bottomBar = {
                // Dock flotante de cristal: separa la navegación del
                // contenido, conserva contraste OLED y evita la banda plana
                // típica de Material.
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
                        TABS517.forEach { tab ->
                            val selected = current == tab.route
                            val iconSize by animateDp517(if (selected) 24.dp else 21.dp)
                            NavigationBarItem(
                                selected = selected,
                                onClick = {
                                    if (current != tab.route) {
                                        tabNav.navigate(tab.route) {
                                            popUpTo(tabNav.graph.findStartDestination().id) { saveState = true }
                                            launchSingleTop = true
                                            restoreState = true
                                        }
                                    }
                                },
                                icon = {
                                    Icon(
                                        tab.icon,
                                        contentDescription = tab.label,
                                        modifier = Modifier.size(iconSize)
                                    )
                                },
                                label = { Text(tab.label, style = MaterialTheme.typography.labelSmall, maxLines = 1) },
                                colors = NavigationBarItemDefaults.colors(
                                    selectedIconColor = Accent517.ice,
                                    selectedTextColor = Accent517.cyan,
                                    indicatorColor = Accent517.cyan.copy(alpha = 0.16f),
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
                startDestination = TABS517[0].route,
                modifier = Modifier.padding(padding),
                // Transición de tab 517 (PORQUÉ: el usuario debe sentir que
                // CAMBIÓ de habitación, no que la pantalla parpadeó): fade
                // calmado + scale con muelle expresivo al entrar, fade
                // rápido al salir.
                enterTransition = {
                    fadeIn(animationSpec = Motion517.fadeDefault()) +
                        scaleIn(initialScale = 0.98f, animationSpec = Motion517.defaultSpatial())
                },
                exitTransition = { fadeOut(animationSpec = Motion517.fadeFast()) }
            ) {
                // ── ESCUCHA (héroe 517) ──────────────────────────────────
                composable(TABS517[0].route) {
                    Home517Screen(
                        dsp = dsp,
                        metrics = metrics,
                        routeSelection = routeSelection,
                        routeLifecycle = routeLifecycle,
                        routeDetail = routeDetail,
                        captureActive = captureActive,
                        onToggleCapture = onToggleCapture,
                        onSelectRoute = onSelectRoute,
                        onOpenFusionTab = {
                            tabNav.navigate(TABS517[2].route) { launchSingleTop = true }
                        },
                        onOpenOuter = { route -> outerNav.navigate(route) }
                    )
                }

                // ── CONTROLES (panel existente, con encabezado 517) ──────
                // El panel conserva TODA su funcionalidad (mismo cableado de
                // ControlTabScreen: DSPState + FusedControls + sala +
                // barrido + archivo .ivanna). La 517 le pone encima el
                // encabezado que dice qué es esta pantalla y reordena su
                // lectura: primero la ficha del entorno (ScreenSpecCard),
                // luego el héroe y las secciones. Los controles en sí no se
                // mueven: moverlos rompería el cableado verificado de la 515.
                composable(TABS517[1].route) {
                    Column(
                        modifier = Modifier.fillMaxSize().background(MagistralVoid)
                    ) {
                        SectionHeader517(
                            kicker = "IVANNA  /  CONTROLES",
                            title = "Controles",
                            subtitle = "Todo el sonido, en orden: salida, tono, dinámica, sala. Un control por efecto.",
                            accent = Accent517.gold,
                            modifier = Modifier.padding(horizontal = 16.dp, vertical = 16.dp)
                        )
                        ControlTabScreen(
                            outerNav = outerNav,
                            dsp = dsp,
                            adaptiveBack = adaptiveBack,
                            voiceMgr = voiceMgr,
                            metrics = metrics,
                            onOpenAdaptiveTab = { tabNav.navigate(TABS517[2].route) { launchSingleTop = true } },
                            captureActive = captureActive,
                            onToggleCapture = onToggleCapture,
                            onPausePlayback = onPausePlayback,
                            routeSelection = routeSelection,
                            routeLifecycle = routeLifecycle,
                            routeDetail = routeDetail,
                            onSelectRoute = onSelectRoute,
                            modifier = Modifier.weight(1f)
                        )
                    }
                }

                // ── MÚSICA LOCAL ──────────────────────────────────────────
                composable(TABS517[3].route) {
                    LocalMusicScreen(
                        player = player,
                        onBack = { tabNav.navigate(TABS517[0].route) { launchSingleTop = true } }
                    )
                }

                // ── FUSIÓN MAGISTRAL · 7 OPERADORES ───────────────────────
                composable(TABS517[2].route) {
                    FusedOperatorsScreen(
                        onBack = { tabNav.navigate(TABS517[0].route) { launchSingleTop = true } },
                        onOpenHeadMeasure = { outerNav.navigate(IvannaRoute.HEAD_MEASURE) },
                        onOpenFisicaNueva = { outerNav.navigate(IvannaRoute.FISICA_NUEVA) },
                        onOpenAprende = { outerNav.navigate(IvannaRoute.APRENDE) }
                    )
                }

                // ── SISTEMA (hub 517) ─────────────────────────────────────
                composable(TABS517[4].route) {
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
