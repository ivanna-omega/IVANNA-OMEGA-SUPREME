package com.ivanna.omega.ui

import androidx.compose.runtime.Composable
import androidx.compose.runtime.MutableState
import androidx.navigation.NavHostController
import com.ivanna.omega.audio.AdaptiveBackend
import com.ivanna.omega.audio.AdaptiveMode
import com.ivanna.omega.audio.IvannaBridgePlayer
import com.ivanna.omega.audio.OmegaMetrics
import com.ivanna.omega.audio.PipelineState
import com.ivanna.omega.audio.RouteLifecycle
import com.ivanna.omega.audio.RouteSelection
import com.ivanna.omega.audio.VoiceProtectionManager
import com.ivanna.omega.dsp.DSPState
import com.ivanna.omega.ui.magistral517.Magistral517Scaffold

/**
 * MainScaffold — v2.5.517: delega en [Magistral517Scaffold].
 *
 * La firma NO cambia (MainActivity la llama igual), pero la cáscara es la
 * nueva: 5 pestañas (ESCUCHA · CONTROLES · FUSIÓN · MÚSICA · SISTEMA), dock
 * expresivo y transiciones con muelle. El hub SYSTEM viejo (lista plana de
 * ~30 tarjetas con el mismo punto de color como icono) se retiró: su
 * reemplazo es `System517Screen` (mismo paquete 517), con 4 grupos
 * ordenados por uso y el diagnóstico detrás del Modo desarrollador.
 *
 * No se borra funcionalidad: todas las rutas del NavHost de MainActivity
 * siguen montadas y alcanzables desde el dock o desde SISTEMA 517.
 */
@Composable
fun MainScaffold(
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
    Magistral517Scaffold(
        outerNav = outerNav,
        dsp = dsp,
        adaptiveBack = adaptiveBack,
        voiceMgr = voiceMgr,
        metrics = metrics,
        adaptiveMode = adaptiveMode,
        onAdaptiveModeChange = onAdaptiveModeChange,
        adaptiveIntensity = adaptiveIntensity,
        onAdaptiveIntensityChange = onAdaptiveIntensityChange,
        routeState = routeState,
        player = player,
        captureActive = captureActive,
        onToggleCapture = onToggleCapture,
        onPausePlayback = onPausePlayback,
        routeSelection = routeSelection,
        routeLifecycle = routeLifecycle,
        routeDetail = routeDetail,
        onSelectRoute = onSelectRoute
    )
}
