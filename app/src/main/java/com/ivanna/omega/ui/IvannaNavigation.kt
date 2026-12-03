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
import com.ivanna.omega.ui.boceto518.Scaffold518

/**
 * MainScaffold — v2.5.518: delega en [Scaffold518] (boceto de Esse).
 *
 * La firma NO cambia (MainActivity la llama igual), pero la cáscara es la
 * del boceto: 5 pestañas (CONSOLA · OPERADORES · EQ · SALA · SISTEMA),
 * consola con tarjeta/isla/espectro dorado, IVANNA ACTIVA y tarjetas
 * ORBE·Ω / HOLOS·Ω con CANTIDAD viva.
 *
 * LEGACY (518, sin borrar): [Magistral517Scaffold] (5 pestañas
 * ESCUCHA · CONTROLES · FUSIÓN · MÚSICA · SISTEMA) queda como cáscara
 * anterior, marcada @Deprecated en su archivo. No se borra nada: si el
 * boceto se revierte, el delegado vuelve a ser Magistral517Scaffold con
 * un cambio de una línea aquí.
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
    Scaffold518(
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
