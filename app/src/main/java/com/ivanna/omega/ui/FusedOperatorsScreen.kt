package com.ivanna.omega.ui

import android.content.Context
import android.media.AudioManager
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.systemBars
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material.icons.filled.ExpandLess
import androidx.compose.material.icons.filled.ExpandMore
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.expandVertically
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.shrinkVertically
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.LocalIndication
import androidx.compose.foundation.interaction.MutableInteractionSource
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.platform.LocalHapticFeedback
import com.ivanna.omega.ui.theme.IvannaComponents
import com.ivanna.omega.ui.theme.IvannaDesignSystem
import com.ivanna.omega.ui.theme.IvannaMotion
import com.ivanna.omega.ui.theme.IvannaType
import com.ivanna.omega.ai.BrainAppliedState
import com.ivanna.omega.audio.AntiDolbyTelemetry
import com.ivanna.omega.audio.FusedBrainMode
import com.ivanna.omega.audio.RouteBDeviceGate
import com.ivanna.omega.audio.FusedControls
import com.ivanna.omega.audio.FusedControlsBridge
import com.ivanna.omega.audio.FusedHearingProfile
import com.ivanna.omega.audio.FusedPhiPreset
import com.ivanna.omega.audio.FusedSpatialMode
import com.ivanna.omega.audio.FusedTonalCurve
import com.ivanna.omega.audio.SignatureRooms
import com.ivanna.omega.core.IvannaNativeLib
import com.ivanna.omega.core.ParameterStore
import com.ivanna.omega.fotoholo.FotoHoloCaller
import com.ivanna.omega.ui.theme.AmberSignal
import com.ivanna.omega.ui.theme.ObsidianEdge
import com.ivanna.omega.ui.theme.ObsidianSoft
import com.ivanna.omega.ui.theme.ObsidianVoid
import com.ivanna.omega.ui.theme.PhosphorGreen
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

/**
 * FusedOperatorsScreen — cuadrante magistral de los 7 operadores fusionados
 * (FUSIÓN MAGISTRAL, 2026-11-18).
 *
 * Un cuadrante por operador, en cuadrícula de 2 columnas; NEURO·Ω a lo ancho
 * abajo. Cada cuadrante muestra SOLO los controles de
 * fused_controls.hpp (nada de los efectos fusionados, que quedan legacy):
 * sliders/toggles con valor actual y rango, y una mini-lectura de estado
 * (ACTIVO / NEUTRO, según isNeutral() del C++).
 *
 * Estilo copiado de EnginesStatusScreen (header, tarjetas Surface con borde
 * y expansibles) y de MagiskStatusPanel (botones de acción con borde).
 * Estado con remember + mutableStateOf (el repo no tiene un ViewModel para
 * estos controles). Cada cambio actualiza el FusedControls y empuja al
 * nativo con debounce de 120 ms — el repo ya usa debounce para empujar
 * parámetros (ParameterStore.saveParametersDebounced, LearningBias
 * PERSIST_DEBOUNCE_MS); sin él, arrastrar un slider dispararía un JNI por
 * cada frame. Los botones (Todo neutro / Restablecer) empujan de inmediato.
 *
 * El JNI fusionado SÍ está implementado en C++ (F-8, matriz root/sin-root,
 * 2026-11-30): `nativeSetFusedControlsRamped` está definida en
 * `app/src/main/cpp/jni/ivanna_omega_jni.cpp:3562` y llama a
 * `FusedChain::setControlsRamped` (`:3662`). Los envoltorios safe* de
 * FusedControlsBridge absorben el UnsatisfiedLinkError (log + no-op) solo
 * si la lib no cargó; la telemetría muestra "—" solo sin nativo.
 */

/**
 * Ancla de sección de FUSIÓN (T1, frente 5): la tira Signal Path de Home
 * (HomeSonidoScreen) abre FUSIÓN tocando una etapa; cada etapa tiene su
 * clave (SIGNAL_PATH_STAGES, HomeNav.kt). El parámetro `section` de
 * [FusedOperatorsScreen] recibe esa clave: la tarjeta anclada queda
 * abierta y las demás colapsadas; null = todas abiertas (histórico).
 *
 * Cableado que FALTA (no es de este archivo): la ruta
 * `fused_operators/{section}` en MainActivity.kt / IvannaNavigation.kt y
 * que SignalPathStrip pase `stage.clave` (hoy su onOpenFusion no lleva
 * sección). Hasta entonces el llamador pasa la sección directamente.
 */
enum class FusionSection(val clave: String) {
    ORBE("orbe"),
    HOLOS("holos"),
    SALA("sala"),
    VOLTERRA("volterra"),
    ARMONIA("armonia"),
    PULSO("pulso"),
    NEURO("neuro");

    companion object {
        fun fromClave(clave: String?): FusionSection? =
            entries.firstOrNull { it.clave == clave }
    }
}

/**
 * Estado local del operador CUERPO RESONANTE (v2.5.532). Sí tiene slot en
 * [FusedControls] (ResonatorControls, commit de cableado C++): el estado
 * vive en ParameterStore (claves "resonator_*") y se empuja por su propio
 * JNI ([IvannaNativeLib.nativeSetResonatorParams]); IvannaFusionCore lo
 * lee cada bloque y lo mete en FusedControls (patrón HOLOS). Defaults del
 * contrato: amount 0 (apagado), material 1 membrana, resonance 0.5,
 * brightness 0.5, bodyHz 120, mix 0.5.
 */
private data class ResonatorState(
    val amount: Float = 0f,
    val material: Int = 1,
    val resonance: Float = 0.5f,
    val brightness: Float = 0.5f,
    val bodyHz: Float = 120f,
    val mix: Float = 0.5f,
)
@Composable
fun FusedOperatorsScreen(
    onBack: () -> Unit,
    onOpenHeadMeasure: () -> Unit = {},
    onOpenFisicaNueva: () -> Unit = {},
    onOpenAprende: () -> Unit = {},
    // Ancla de sección (T1, Signal Path): null = todas abiertas.
    section: FusionSection? = null,
) {
    // Colores del sistema magistral: textSecondary es Neutral400 #ADA096
    // (7.62:1 PASS); el gris apagado legacy NO se usa para texto en este archivo.
    val ivannaColors = IvannaDesignSystem.colors
    // 470: los controles FUSIÓN se persisten (ParameterStore, claves
    // "fused_*") y se cargan al abrir la pantalla; antes vivían solo en
    // memoria (remember) y un reinicio los revertía a los legacy.
    val context = LocalContext.current
    val fusedStore = remember { ParameterStore(context.applicationContext) }
    var controls by remember { mutableStateOf(fusedStore.loadFusedControls()) }
    var thdDb by remember { mutableStateOf(Float.NaN) }
    var antiDolby by remember { mutableStateOf(AntiDolbyTelemetry()) }
    // FUSIÓN (botón Fusión · Genezi, §3.5.1): el botón solo se habilita
    // con DAC USB presente (RouteBDeviceGate.hasUsbDac); sin DAC, solo
    // con override manual explícito persistido (fusionOverride). Sin
    // ambos, fail-closed a SPEAKERS, nunca a FUSIÓN. La presencia del
    // DAC se re-muestrea en el poll de telemetría (500 ms): al
    // desenchufar el DAC con FUSIÓN activa, el modo cae a SPEAKERS.
    var usbDacPresent by remember { mutableStateOf(false) }
    var fusionOverride by remember {
        mutableStateOf(SpatialAudioPrefs.load(context).fusionOverride)
    }
    fun refreshUsbDac() {
        usbDacPresent = runCatching {
            val am = context.getSystemService(Context.AUDIO_SERVICE) as? AudioManager
            val types = am?.getDevices(AudioManager.GET_DEVICES_OUTPUTS)
                ?.map { it.type }?.toIntArray()
            types?.let { RouteBDeviceGate.hasUsbDac(it) } ?: false
        }.getOrDefault(false)
    }
    // v2.5.473 §2.3: último barrido Genezi (prefs "genezi_sweep", las
    // escribe GeneziSweepRecorder; sin barrido, "Sin barrido registrado").
    val sweepSummary = remember {
        val sp = context.getSharedPreferences("genezi_sweep", android.content.Context.MODE_PRIVATE)
        val date = sp.getString("date", null)
        val files = sp.getString("files", null)
        val peak = sp.getFloat("peak_db", Float.NaN)
        if (date == null) "Sin barrido registrado"
        else "Último barrido: $date · ${files ?: "—"}" +
            if (peak.isFinite()) " · pico ${"%.1f".format(peak)} dBFS" else ""
    }
    // v2.5.473 §2.4: valores neuro del perfil activo, solo lectura (P1–P6).
    val neuroProfile = remember {
        val id = fusedStore.getCurrentAudioProfileId() ?: "steve_miller"
        runCatching { com.ivanna.omega.audio.ProfilesLoader.load(context).firstOrNull { it.id == id } }.getOrNull()
    }
    val scope = rememberCoroutineScope()
    var pushJob by remember { mutableStateOf<Job?>(null) }

    // F3b (v2.5.512) — Últimos 7 campos del cerebro EFECTIVAMENTE
    // aplicados (BrainAppliedState: solo se publica tras un SEND aceptado
    // por el daemon). En AUTO los 3 sliders solapados muestran ESTOS
    // valores en solo-lectura; null = el cerebro aún no ha despachado
    // (se muestra "—", nunca un valor inventado). En MANUAL el bloque
    // NEURO muestra el último aplicado con su etiqueta de "observa".
    val brainApplied by BrainAppliedState.fields.collectAsState()
    // El modo es la ÚNICA fuente de autoridad (FusedControls.brain.mode,
    // persistido en ParameterStore): AUTO = manda el cerebro, MANUAL =
    // manda el panel. ORBE/HOLOS no se tocan en este lote (siguen siendo
    // del panel en ambos modos).
    val isBrainAuto = controls.brain.mode == FusedBrainMode.AUTO
    // HÉROE DE FUSIÓN (T1): nº de operadores activos, vivo del estado.
    val activeOperatorCount = listOf(
        !controls.spatial.isNeutral(),
        !controls.field.isNeutral(),
        !controls.listenerRoom.isNeutral(),
        !controls.transducer.isNeutral(),
        !controls.tonal.isNeutral(),
        !controls.dynamics.isNeutral(),
        !controls.brain.isNeutral(),
    ).count { it }
    var heroVisible by remember { mutableStateOf(false) }
    LaunchedEffect(Unit) { heroVisible = true }
    // 520 ítem 1 (P0): poblar el read-back GET_FOTOHOLO_STATUS de la
    // tarjeta FotoHolo al abrir OPERADORES (si no, muestra "sin lectura"
    // hasta pulsar VERIFICAR RUTA B).
    LaunchedEffect(Unit) { FotoHoloCaller.refreshDaemonStatus(context) }
    val heroScale by animateFloatAsState(
        targetValue = if (heroVisible) 1f else 0.96f,
        animationSpec = IvannaMotion.Spring.hero(), label = "fusion-hero-in",
    )
    val heroAlpha by animateFloatAsState(
        targetValue = if (heroVisible) 1f else 0f,
        animationSpec = IvannaMotion.Tween.medium(), label = "fusion-hero-alpha",
    )

    // Empuje al nativo con debounce: el arrastre de un slider no dispara un
    // JNI por frame; el último valor gana a los 120 ms.
    fun pushSoon(next: FusedControls) {
        pushJob?.cancel()
        pushJob = scope.launch {
            delay(120L)
            FusedControlsBridge.safeSetFusedControls(next)
            // 470: persistir con el mismo debounce que el empuje (el
            // último valor gana); así el reinicio no revierte a legacy.
            fusedStore.saveFusedControls(next)
        }
    }

    // F3b — Empuje INMEDIATO (sin debounce) para el cambio de modo: el
    // cambio AUTO↔MANUAL es un traspaso de autoridad, no un arrastre de
    // slider. El writer previo debe detenerse ANTES de activar el nuevo:
    // el panel empuja el modo nuevo + sus valores en el acto (en MANUAL
    // el mapa ya incluye las 3 keys del panel; en AUTO ya las omite), y
    // el cerebro lo lee en su próximo tick (≤500 ms) y deja de despachar.
    // Sin este fast path, un cambio rápido de modo dejaría hasta 120 ms
    // de debounce + 500 ms de poll con el writer viejo aún activo.
    fun pushNow(next: FusedControls) {
        pushJob?.cancel()
        FusedControlsBridge.safeSetFusedControls(next)
        fusedStore.saveFusedControls(next)
    }

    // A/B por operador (Fase 2): B = ese operador en neutro (los mismos
    // campos que FusedControls.setNeutral() toca para su sección); A = los
    // valores que tenía al pulsar B. Los demás operadores no se tocan.
    // La B guarda solo la sección (no toda la cadena): si mientras tanto se
    // mueve otro operador, al volver a A no se pierde ese cambio.
    var abNeutralOps by remember { mutableStateOf(setOf<String>()) }
    var abStash by remember { mutableStateOf<Map<String, FusedControls>>(emptyMap()) }

    fun update(next: FusedControls, keepAb: Boolean = false) {
        if (!keepAb) {
            // Tocar un slider de un operador en B vuelve a A con el valor
            // nuevo (la B guardada queda obsoleta y se descarta).
            val changed = buildSet {
                if (next.spatial != controls.spatial) add("orbe")
                if (next.field != controls.field) add("holos")
                if (next.listenerRoom != controls.listenerRoom) add("sala")
                if (next.transducer != controls.transducer) add("volterra")
                if (next.tonal != controls.tonal) add("armonia")
                if (next.dynamics != controls.dynamics) add("pulso")
                if (next.brain != controls.brain) add("neuro")
            }
            if (changed.isNotEmpty()) {
                abNeutralOps = abNeutralOps - changed
                abStash = abStash - changed
            }
        }
        // F3b: el cambio de MODO es un traspaso de autoridad — el modo
        // previo se guarda ANTES de asignar para detectarlo.
        val modeChanged = next.brain.mode != controls.brain.mode
        controls = next.clamp()
        if (modeChanged) {
            // Sin debounce (pushNow): el writer previo se detiene ANTES
            // de activar el nuevo; el cerebro lo lee en su próximo tick
            // (≤500 ms) y deja de despachar. El resto de cambios sigue
            // con debounce (pushSoon).
            pushNow(controls)
        } else {
            pushSoon(controls)
        }
    }

    // ── CUERPO RESONANTE (v2.5.532) ─────────────────────────────────────
    // Estado local con el mismo debounce de 120 ms que pushSoon: persistir
    // en ParameterStore + empujar al nativo por su propio JNI (IvannaFusionCore
    // lo lee cada bloque y lo mete en FusedControls). El A/B es local (misma
    // idea que toggleOperatorAb): B = amount 0, A = valores guardados.
    var resonator by remember {
        mutableStateOf(
            ResonatorState(
                amount = fusedStore.getResonatorAmount(),
                material = fusedStore.getResonatorMaterial(),
                resonance = fusedStore.getResonatorResonance(),
                brightness = fusedStore.getResonatorBrightness(),
                bodyHz = fusedStore.getResonatorBodyHz(),
                mix = fusedStore.getResonatorMix(),
            )
        )
    }
    var resonatorPushJob by remember { mutableStateOf<Job?>(null) }
    var resonatorAbActive by remember { mutableStateOf(false) }
    var resonatorAbStash by remember { mutableStateOf<ResonatorState?>(null) }

    fun pushResonatorSoon(next: ResonatorState) {
        resonatorPushJob?.cancel()
        resonatorPushJob = scope.launch {
            delay(120L)
            fusedStore.setResonatorParams(
                next.amount, next.material, next.resonance,
                next.brightness, next.bodyHz, next.mix
            )
            runCatching {
                IvannaNativeLib.nativeSetResonatorParams(
                    next.amount, next.material, next.resonance,
                    next.brightness, next.bodyHz, next.mix
                )
            }
        }
    }

    fun updateResonator(next: ResonatorState, keepAb: Boolean = false) {
        if (!keepAb) {
            // Tocar un control del resonador en B vuelve a A con el
            // valor nuevo (la B guardada queda obsoleta y se descarta).
            resonatorAbActive = false
            resonatorAbStash = null
        }
        resonator = next
        pushResonatorSoon(next)
    }

    fun toggleOperatorAb(key: String, toNeutral: (FusedControls) -> FusedControls) {
        if (key in abNeutralOps) {
            val stashed = abStash[key] ?: return
            val restored = when (key) {
                "orbe" -> controls.copy(spatial = stashed.spatial)
                "holos" -> controls.copy(field = stashed.field)
                "sala" -> controls.copy(listenerRoom = stashed.listenerRoom)
                "volterra" -> controls.copy(transducer = stashed.transducer)
                "armonia" -> controls.copy(tonal = stashed.tonal)
                "pulso" -> controls.copy(dynamics = stashed.dynamics)
                "neuro" -> controls.copy(brain = stashed.brain)
                else -> controls
            }
            abNeutralOps = abNeutralOps - key
            abStash = abStash - key
            update(restored, keepAb = true)
        } else {
            abStash = abStash + (key to controls)
            abNeutralOps = abNeutralOps + key
            update(toNeutral(controls), keepAb = true)
        }
    }

    // ── Telemetría en vivo (poll 500 ms, como EnginesStatusScreen) ───────
    LaunchedEffect(Unit) {
        refreshUsbDac()
        while (true) {
            thdDb = runCatching { FusedControlsBridge.safeGetFusedThdDb() }.getOrDefault(Float.NaN)
            antiDolby = runCatching { FusedControlsBridge.safeGetAntiDolbyTelemetry() }
                .getOrDefault(AntiDolbyTelemetry())
            // FUSIÓN §3.5.1: re-muestrear el DAC y, si FUSIÓN quedó sin
            // DAC y sin override (desenchufado en caliente), caer a
            // SPEAKERS por el fundido de modo existente.
            refreshUsbDac()
            if (controls.spatial.mode == FusedSpatialMode.GENEZI &&
                !RouteBDeviceGate.fusionAllowed(usbDacPresent, fusionOverride)
            ) {
                update(controls.copy(spatial = controls.spatial.copy(mode = FusedSpatialMode.SPEAKERS)))
            }
            delay(500L)
        }
    }

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(ObsidianVoid)
            .windowInsetsPadding(WindowInsets.systemBars)
    ) {
        // Header (patrón EnginesStatusScreen)
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .background(ObsidianSoft)
                .padding(horizontal = 16.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            IconButton(onClick = onBack, modifier = Modifier.size(36.dp)) {
                Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Atrás", tint = ivannaColors.accentGold)
            }
            Column(Modifier.weight(1f)) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                SpecInfoButtonSmall(spec = FusedControlSpecs.thd)
                    Text(
                        "OPERADORES FUSIONADOS", color = ivannaColors.accentGold,
                        fontWeight = FontWeight.ExtraBold, style = IvannaType.SectionTitle, letterSpacing = 1.5.sp
                    )
                    Text(
                        "Cuadrante magistral · 7 operadores · Fusión Magistral",
                        color = ivannaColors.textSecondary, style = IvannaType.BodySmall
                    )
                }
                Box(
                    Modifier.size(10.dp).clip(CircleShape)
                        .background(if (controls.isNeutral()) AmberSignal else PhosphorGreen)
                )
            }
        }
    
            Column(
                modifier = Modifier
                    .fillMaxSize()
                    .verticalScroll(rememberScrollState())
                    .padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                // ── HÉROE DE FUSIÓN (T1) ─────────────────────────────────
                // Título + numeral vivo + emblema. El numeral es el nº de
                // operadores activos (0..7, calculado del estado, nunca
                // inventado); el estado neutra/activa vive aquí (antes era
                // la línea suelta bajo el THD+N). Entrada con spring héroe
                // (IvannaMotion.Spring.hero(), ζ=0.72) + fade medio: solo
                // transform/opacity (graphicsLayer).
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .graphicsLayer {
                            scaleX = heroScale
                            scaleY = heroScale
                            alpha = heroAlpha
                        },
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(16.dp)
                ) {
                    IvannaEmblem(size = 76.dp)
                    Column(verticalArrangement = Arrangement.spacedBy(2.dp)) {
                        Text(
                            "CADENA · FUSIÓN MAGISTRAL",
                            style = IvannaType.MicroLabel,
                            color = ivannaColors.accentGoldMuted
                        )
                        Text(
                            "FUSIÓN",
                            style = IvannaType.Display,
                            color = ivannaColors.accentGold
                        )
                        Row(
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(8.dp)
                        ) {
                            Text(
                                "$activeOperatorCount",
                                style = IvannaType.HeroNumeral,
                                color = ivannaColors.textPrimary
                            )
                            Text(
                                "/7 OPERADORES ACTIVOS",
                                style = IvannaType.MicroLabel,
                                color = ivannaColors.textSecondary
                            )
                        }
                    }
                }
                Text(
                    text = if (controls.isNeutral()) "Cadena neutra · bit-transparente (ganancia 1.0 exacta)"
                        else "Cadena activa · Matched-LUFS (ganancia neta 0.0 dB)",
                    style = IvannaType.BodySmall,
                    color = ivannaColors.textSecondary
                )
                // THD+N de la cadena (telemetría; "—" sin lectura)
                Text(
                    text = "THD+N cadena: " +
                        if (thdDb.isFinite()) "${"%.1f".format(thdDb)} dB" else "— dB",
                    color = ivannaColors.live, style = IvannaType.Telemetry,
                    fontWeight = FontWeight.Bold
                )
            // (T1) La línea de estado neutra/activa vive ahora en el héroe
            // de FUSIÓN (mismo texto, BodySmall): no se borra, se mueve.

            // Acciones globales
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                FusedActionButton(
                    label = "NEUTRO (todo a 0)",
                    enabled = true,
                    modifier = Modifier.weight(1f)
                ) {
                    pushJob?.cancel()
                    abNeutralOps = emptySet()
                    abStash = emptyMap()
                    val neutral = controls.setNeutral()
                    controls = neutral
                    FusedControlsBridge.safeSetFusedNeutral()
                    fusedStore.saveFusedControls(neutral)
                }
                // REORG 524 (DUP-17 / P10): "RESTABLECER" era ambiguo
                // (parecía el neutro de al lado y el de SISTEMA, que
                // además borra el perfil). Este botón restaura los
                // VALORES DE FÁBRICA (FusedControls() con amounts en
                // 1.0/ATREVIDA), no el neutro. El borrado de perfil
                // vive solo en SISTEMA → "RESTABLECER Y BORRAR PERFIL".
                FusedActionButton(
                    label = "VALORES DE FÁBRICA",
                    enabled = true,
                    modifier = Modifier.weight(1f)
                ) {
                    pushJob?.cancel()
                    abNeutralOps = emptySet()
                    abStash = emptyMap()
                    controls = FusedControls()
                    FusedControlsBridge.safeSetFusedControls(controls)
                    fusedStore.saveFusedControls(controls)
                }
                SpecInfoButtonSmall(spec = FusedControlSpecs.neutralReset)
            }
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                FusedActionButton(
                    label = "FÍSICA NUEVA",
                    enabled = true,
                    modifier = Modifier.weight(1f)
                ) { onOpenFisicaNueva() }
                FusedActionButton(
                    label = "APRENDE · GUÍA",
                    enabled = true,
                    modifier = Modifier.weight(1f)
                ) { onOpenAprende() }
            }

            // REORG 524: OPERADORES en orden de cadena de señal —
            // VOLTERRA (transductor) → ORBE (cabeza/espacial) → HOLOS
            // (campo) → ARMONÍA (tono) → PULSO (dinámica) → SALA VIVA
            // (sala) → NEURO (cerebro) → FotoHolo. Cada operador: 1
            // slider principal + detalle al tocar la tarjeta.

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                OperatorCard(
                    title = "VOLTERRA·Ω",
                    subtitle = "Corrector de transductor",
                    neutral = controls.transducer.isNeutral(),
                    modifier = Modifier.weight(1f),
                    abActive = "volterra" in abNeutralOps,
                    onAbToggle = {
                        toggleOperatorAb("volterra") { c ->
                            c.copy(transducer = c.transducer.copy(correction = 0.0f, temporalAmount = 0.0f))
                        }
                    }
                ) {
                    val t = controls.transducer
                    FusedSliderRow(
                        label = "Corrección", value = t.correction, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Corrección 0..1",
                        spec = FusedControlSpecs.volterraCorrection,
                    ) { update(controls.copy(transducer = t.copy(correction = it))) }
                    FusedSliderRow(
                        label = "Dinámica temporal", value = t.temporalAmount, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Dinámica espacial temporal 0..1",
                        spec = FusedControlSpecs.volterraTemporal,
                    ) { update(controls.copy(transducer = t.copy(temporalAmount = it))) }
                    FusedSwitchRow(
                        label = "Sensado Back-EMF", checked = t.emfEnabled,
                        spec = FusedControlSpecs.volterraEmf,
                    ) { update(controls.copy(transducer = t.copy(emfEnabled = it))) }
                }
            }

                        // ── SECCIÓN AUDÍFONOS ──────────────────────────────────────────
            // Solo audífonos: HRTF, seguimiento de cabeza, parallax. Con
            // bocinas estos controles no hacen nada útil (ver cabecera).
            RouteSectionHeader(RouteSection.AUDIFONOS)
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                OperatorCard(
                    title = "ORBE·Ω — AUDÍFONOS",
                    subtitle = "Espacial · solo audífonos",
                    neutral = controls.spatial.isNeutral(),
                    modifier = Modifier.weight(1f),
                    abActive = "orbe" in abNeutralOps,
                    onAbToggle = {
                        toggleOperatorAb("orbe") { c ->
                            c.copy(spatial = c.spatial.copy(
                                amount = 0.0f, wfsSpread = 0.0f, width = 1.0f,
                                hrtfWet = 0.0f, xtcEnabled = false, upmixEnabled = false,
                                upmixImmersivity = 0.0f,
                            ))
                        }
                    }
                ) {
                    val s = controls.spatial
                    FusedSliderRow(
                        label = "Azimut ORBE (°)", value = s.azimuthDeg, range = -180f..180f,
                        format = { "%.0f°".format(it) },
                        hint = "Azimut −180..180°",
                        spec = FusedControlSpecs.orbeAzimuth,
                    ) { update(controls.copy(spatial = s.copy(azimuthDeg = it))) }
                    FusedSliderRow(
                        label = "Wet HRTF", value = s.hrtfWet, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Wet HRTF 0..1",
                        spec = FusedControlSpecs.orbeHrtfWet,
                    ) { update(controls.copy(spatial = s.copy(hrtfWet = it))) }
                    FusedSwitchRow(
                        label = "Seguimiento de cabeza (SO(3))", checked = s.headTracking,
                        spec = FusedControlSpecs.orbeHeadTracking,
                    ) { update(controls.copy(spatial = s.copy(headTracking = it))) }
                    FusedSliderRow(
                        label = "Parallax (head-tracking)", value = s.parallaxAmount, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Parallax 0..1 (1 = el tracker mueve el sonido)",
                        spec = FusedControlSpecs.orbeParallax,
                    ) { update(controls.copy(spatial = s.copy(parallaxAmount = it))) }
                    Text(
                        "Radio de cabeza: ${"%.4f".format(s.headRadiusM)} m (foto medida · default KEMAR 0.0875 m)",
                        color = ivannaColors.textSecondary, style = IvannaType.Telemetry
                    )
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        SpecInfoButtonSmall(spec = FusedControlSpecs.orbeMeasureHead)
                        FusedActionButton(label = "MEDIR CABEZA", enabled = true, modifier = Modifier.weight(1f)) {
                            onOpenHeadMeasure()
                        }
                    }
                }
            }

            // ── SECCIÓN SISTEMAS 2.0 EN ADELANTE ───────────────────────────
            // Bocinas 2.0 en adelante (Genezi): XTC y corrector
            // del altavoz. Es la escucha principal de IVANNA.
            RouteSectionHeader(RouteSection.SISTEMAS_2_0)
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                OperatorCard(
                    title = "ORBE·Ω — BOCINAS",
                    subtitle = "Espacial · sistemas 2.0+",
                    neutral = controls.spatial.isNeutral(),
                    modifier = Modifier.weight(1f),
                    abActive = "orbe" in abNeutralOps,
                    onAbToggle = {
                        toggleOperatorAb("orbe") { c ->
                            c.copy(spatial = c.spatial.copy(
                                amount = 0.0f, wfsSpread = 0.0f, width = 1.0f,
                                hrtfWet = 0.0f, xtcEnabled = false, upmixEnabled = false,
                                upmixImmersivity = 0.0f,
                            ))
                        }
                    }
                ) {
                    val s = controls.spatial
                    FusedSliderRow(
                        label = "Apertura WFS", value = s.wfsSpread, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Apertura WFS 0..1 (0 = apagado)",
                        spec = FusedControlSpecs.orbeWfs,
                    ) { update(controls.copy(spatial = s.copy(wfsSpread = it))) }
                    FusedSwitchRow(
                        label = "Cancelación de diafonía (altavoces)", checked = s.xtcEnabled,
                        spec = FusedControlSpecs.orbeXtc,
                    ) { update(controls.copy(spatial = s.copy(xtcEnabled = it))) }
                    // v2.5.523 (slot TΩ, orden de Esse 2026-12-04): interruptor
                    // de la matriz XTC 2×2. Default ON (sonido 522). OFF solo
                    // para renders de archivo (la matriz cuesta ~4 dB de aire
                    // medida, Fase A). En audífonos es no-op (la puerta exige
                    // modo altavoz); el cambio pasa por el fundido de modo.
                    FusedSwitchRow(
                        label = "TΩ · matriz XTC 2×2", checked = controls.tOmegaEnabled,
                        spec = FusedControlSpecs.tOmega,
                    ) { update(controls.copy(tOmegaEnabled = it)) }
                }
            }
            // REORG 524: SALA VIVA sale de la fila de bocinas y baja a
            // su sitio en la cadena (tras PULSO, antes de NEURO). La fila
            // SISTEMAS 2.0 queda solo con ORBE·Ω — BOCINAS.

            // ── SECCIÓN COMPARTIDO ─────────────────────────────────────────
            // Cadena fusionada, EQ, dinámica y cerebro: suena igual con
            // audífonos que con bocinas.
            RouteSectionHeader(RouteSection.COMPARTIDO)
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                OperatorCard(
                    title = "ORBE·Ω — COMPARTIDO",
                    subtitle = "Espacial · cadena común",
                    neutral = controls.spatial.isNeutral(),
                    modifier = Modifier.weight(1f),
                    enterIndex = 0,
                    initiallyExpanded = section == null || section == FusionSection.ORBE,
                    abActive = "orbe" in abNeutralOps,
                    onAbToggle = {
                        toggleOperatorAb("orbe") { c ->
                            c.copy(spatial = c.spatial.copy(
                                amount = 0.0f, wfsSpread = 0.0f, width = 1.0f,
                                hrtfWet = 0.0f, xtcEnabled = false, upmixEnabled = false,
                                upmixImmersivity = 0.0f,
                            ))
                        }
                    }
                ) {
                    val s = controls.spatial
                    FusedSliderRow(
                        label = "Cantidad", value = s.amount, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "ORBE 0..1 (0 = bypass)",
                        spec = FusedControlSpecs.orbeAmount,
                    ) { update(controls.copy(spatial = s.copy(amount = it))) }
                    FusedSliderRow(
                        label = "Distancia (m)", value = s.distanceM, range = 0.15f..2.0f,
                        format = { "%.2f m".format(it) },
                        hint = "Distancia 0.15..2.0 m",
                        spec = FusedControlSpecs.orbeDistance,
                    ) { update(controls.copy(spatial = s.copy(distanceM = it))) }
                    FusedSliderRow(
                        label = "Ancho ORBE", value = s.width, range = 0f..2f,
                        format = { "%.2f".format(it) },
                        hint = "Ancho ORBE 0..2 (1 = neutro) · no es el Ancho M/S de PULSO",
                        spec = FusedControlSpecs.orbeWidth,
                    ) { update(controls.copy(spatial = s.copy(width = it))) }
                    // FUSIÓN (botón Fusión · Genezi, §3.5.1): la opción
                    // existe siempre junto a Audífonos/Bocinas; elegirla
                    // sin DAC USB y sin override manual explícito cae a
                    // SPEAKERS (fail-closed, nunca a FUSIÓN). La Fase 2
                    // reubicará este selector a la sección "Sistemas 2.0+".
                    FusedOptionRow(
                        label = "Modo",
                        options = FusedSpatialMode.entries.map { it.label },
                        selected = s.mode.ordinal,
                        spec = FusedControlSpecs.outputMode,
                    ) {
                        val requested = FusedSpatialMode.entries[it]
                        val resolved = RouteBDeviceGate.resolveFusionMode(
                            requested, usbDacPresent, fusionOverride)
                        update(controls.copy(spatial = s.copy(mode = resolved)))
                    }
                    if (!RouteBDeviceGate.fusionAllowed(usbDacPresent, fusionOverride)) {
                        Text(
                            "FUSIÓN requiere DAC USB conectado (o el override manual de abajo).",
                            color = ivannaColors.textSecondary, style = IvannaType.BodySmall,
                        )
                    }
                    // Override manual explícito de FUSIÓN (§3.5.1): solo
                    // visible sin DAC USB. Persistido en SpatialAudioPrefs;
                    // al apagarlo con FUSIÓN activa, el modo cae a SPEAKERS.
                    if (!usbDacPresent) {
                        FusedSwitchRow(
                            label = "FUSIÓN sin DAC USB (override manual)",
                            checked = fusionOverride,
                        ) { checked ->
                            fusionOverride = checked
                            SpatialAudioPrefs.save(
                                context,
                                SpatialAudioPrefs.load(context)
                                    .copy(fusionOverride = checked)
                            )
                            if (!checked && controls.spatial.mode == FusedSpatialMode.GENEZI) {
                                update(controls.copy(spatial = controls.spatial.copy(mode = FusedSpatialMode.SPEAKERS)))
                            }
                        }
                    }
                    FusedSwitchRow(
                        label = "Upmixer HOA", checked = s.upmixEnabled,
                        spec = FusedControlSpecs.orbeUpmix,
                    ) { update(controls.copy(spatial = s.copy(upmixEnabled = it))) }
                    FusedSliderRow(
                        label = "Inmersividad upmix", value = s.upmixImmersivity, range = 0f..2f,
                        format = { "%.2f".format(it) },
                        hint = "Inmersividad 0..2",
                        spec = FusedControlSpecs.orbeUpmixImmersivity,
                    ) { update(controls.copy(spatial = s.copy(upmixImmersivity = it))) }
                }
                OperatorCard(
                    title = "HOLOS·Ω",
                    subtitle = "Campo unificado",
                    neutral = controls.field.isNeutral(),
                    modifier = Modifier.weight(1f),
                    enterIndex = 1,
                    initiallyExpanded = section == null || section == FusionSection.HOLOS,
                    abActive = "holos" in abNeutralOps,
                    onAbToggle = {
                        // Fase 2 UI: el neutro de HOLOS incluye omniAmount
                        // (isNeutral() de FieldControls lo exige); diffuse
                        // no forma parte del neutro y no se toca.
                        toggleOperatorAb("holos") { c ->
                            c.copy(field = c.field.copy(amount = 0.0f, phiAmount = 0.0f, omniAmount = 0.0f))
                        }
                    }
                ) {
                    val f = controls.field
                    FusedSliderRow(
                        label = "Cantidad", value = f.amount, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "HOLOS 0..1",
                        spec = FusedControlSpecs.holosAmount,
                    ) { update(controls.copy(field = f.copy(amount = it))) }
                    FusedSliderRow(
                        label = "Cantidad Φ", value = f.phiAmount, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Phi 0..1",
                        spec = FusedControlSpecs.phiAmount,
                    ) { update(controls.copy(field = f.copy(phiAmount = it))) }
                    FusedOptionRow(
                        label = "Preset Φ",
                        options = FusedPhiPreset.entries.map { it.label },
                        selected = f.phiPreset.ordinal,
                        spec = FusedControlSpecs.phiPreset,
                    ) {
                        update(controls.copy(field = f.copy(phiPreset = FusedPhiPreset.entries[it])))
                    }
                    FusedSliderRow(
                        label = "Bombeo (0 = cero)", value = f.pumping, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Bombeo 0..1 · objetivo 0.0",
                        spec = FusedControlSpecs.holosPumping,
                    ) { update(controls.copy(field = f.copy(pumping = it))) }
                    FusedSliderRow(
                        label = "Coherencia", value = f.coherence, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Coherencia 0..1",
                        spec = FusedControlSpecs.holosCoherence,
                    ) { update(controls.copy(field = f.copy(coherence = it))) }
                    FusedSliderRow(
                        label = "Armónicos", value = f.harmonics, range = 0f..0.002f,
                        format = { "%.4f".format(it) },
                        hint = "Armónicos 0..0.002",
                        spec = FusedControlSpecs.holosHarmonics,
                    ) { update(controls.copy(field = f.copy(harmonics = it))) }
                    FusedSliderRow(
                        label = "Campo Γ", value = f.gamma, range = 0f..2f,
                        format = { "%.2f".format(it) },
                        hint = "Campo Γ (Ley 1) 0..2",
                        spec = FusedControlSpecs.holosGamma,
                    ) { update(controls.copy(field = f.copy(gamma = it))) }
                    FusedSliderRow(
                        label = "Calidez", value = f.warmth, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Calidez 0..1",
                        spec = FusedControlSpecs.holosWarmth,
                    ) { update(controls.copy(field = f.copy(warmth = it))) }
                    FusedSliderRow(
                        label = "Dinámica", value = f.dynamics, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Dinámica 0..1 (1 = sin compresión extra)",
                        spec = FusedControlSpecs.holosDynamics,
                    ) { update(controls.copy(field = f.copy(dynamics = it))) }
                    FusedSliderRow(
                        label = "RT60 sala del campo (s)", value = f.roomRt60, range = 0.05f..1.5f,
                        format = { "%.2f s".format(it) },
                        hint = "RT60 0.05..1.5 s",
                        spec = FusedControlSpecs.holosRt60,
                    ) { update(controls.copy(field = f.copy(roomRt60 = it))) }
                    // Fase 2 UI: controles nuevos (§C.1 del mapa). Viajan
                    // por fieldOmniAmount / fieldDiffuse del JNI fusionado.
                    FusedSliderRow(
                        label = "OmniField", value = f.omniAmount, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "OmniField 0..1 (1 = campo pleno)",
                        spec = FusedControlSpecs.holosOmni,
                    ) { update(controls.copy(field = f.copy(omniAmount = it))) }
                    FusedSliderRow(
                        label = "Difusión", value = f.diffuse, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Difusión 0..1 (0.85 ATREVIDA 502)",
                        spec = FusedControlSpecs.holosDiffuse,
                    ) { update(controls.copy(field = f.copy(diffuse = it))) }
                }
            }

            // ── CUERPO RESONANTE (v2.5.532) ──────────────────────────────
            // Fila propia en COMPARTIDO (suena igual con audífonos que
            // con bocinas): un control por efecto, mismo patrón que HOLOS
            // (FusedSliderRow / FusedOptionRow con el wrapper SAFMUS).
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                OperatorCard(
                    title = "CUERPO RESONANTE",
                    subtitle = "Cuerpo y resonancia",
                    neutral = resonator.amount == 0f,
                    modifier = Modifier.weight(1f),
                    enterIndex = 2,
                    initiallyExpanded = section == null,
                    abActive = resonatorAbActive,
                    onAbToggle = {
                        if (resonatorAbActive) {
                            resonatorAbStash?.let { updateResonator(it, keepAb = true) }
                            resonatorAbActive = false
                            resonatorAbStash = null
                        } else {
                            resonatorAbStash = resonator
                            resonatorAbActive = true
                            updateResonator(resonator.copy(amount = 0f), keepAb = true)
                        }
                    }
                ) {
                    FusedSliderRow(
                        label = "Cantidad", value = resonator.amount, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Cantidad 0..1 (0 = apagado)",
                        spec = FusedControlSpecs.resonatorAmount,
                    ) { updateResonator(resonator.copy(amount = it)) }
                    FusedOptionRow(
                        label = "Material",
                        options = listOf("Madera", "Membrana", "Metal", "Campana", "Híbrido"),
                        selected = resonator.material,
                        spec = FusedControlSpecs.resonatorMaterial,
                    ) { updateResonator(resonator.copy(material = it)) }
                    FusedSliderRow(
                        label = "Resonancia", value = resonator.resonance, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Resonancia 0..1",
                        spec = FusedControlSpecs.resonatorResonance,
                    ) { updateResonator(resonator.copy(resonance = it)) }
                    FusedSliderRow(
                        label = "Brillo", value = resonator.brightness, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Brillo 0..1",
                        spec = FusedControlSpecs.resonatorBrightness,
                    ) { updateResonator(resonator.copy(brightness = it)) }
                    FusedSliderRow(
                        label = "Cuerpo (Hz)", value = resonator.bodyHz, range = 60f..400f,
                        format = { "%.0f Hz".format(it) },
                        hint = "Cuerpo 60..400 Hz",
                        spec = FusedControlSpecs.resonatorBodyHz,
                    ) { updateResonator(resonator.copy(bodyHz = it)) }
                    FusedSliderRow(
                        label = "Mezcla", value = resonator.mix, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Mezcla 0..1",
                        spec = FusedControlSpecs.resonatorMix,
                    ) { updateResonator(resonator.copy(mix = it)) }
                }
            }

            // ── Fila 3: ARMONÍA + PULSO ──────────────────────────────────
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                OperatorCard(
                    title = "ARMONÍA",
                    subtitle = "Balance tonal único",
                    neutral = controls.tonal.isNeutral(),
                    modifier = Modifier.weight(1f),
                    enterIndex = 4,
                    initiallyExpanded = section == null || section == FusionSection.ARMONIA,
                    abActive = "armonia" in abNeutralOps,
                    onAbToggle = {
                        toggleOperatorAb("armonia") { c ->
                            c.copy(tonal = c.tonal.copy(
                                curve = FusedTonalCurve.FLAT, trimDb = 0.0f,
                                lowDb = 0.0f, midDb = 0.0f, highDb = 0.0f, presenceDb = 0.0f,
                            ))
                        }
                    }
                ) {
                    val t = controls.tonal
                    FusedOptionRow(
                        label = "Curva",
                        options = FusedTonalCurve.entries.map { it.label },
                        selected = t.curve.ordinal,
                        spec = FusedControlSpecs.tonalCurve,
                    ) {
                        update(controls.copy(tonal = t.copy(curve = FusedTonalCurve.entries[it])))
                    }
                    FusedSliderRow(
                        label = "Trim (dB)", value = t.trimDb, range = -6f..6f,
                        format = { "${"%+.1f".format(it)} dB" },
                        hint = "Trim −6..+6 dB (neto 0.0 dB)",
                        spec = FusedControlSpecs.tonalTrim,
                    ) { update(controls.copy(tonal = t.copy(trimDb = it))) }
                    FusedSliderRow(
                        label = "Graves (dB)", value = t.lowDb, range = CanonicalRanges.eqBandDb,
                        format = { "${"%+.1f".format(it)} dB" },
                        hint = "Graves −18..+18 dB",
                        spec = FusedControlSpecs.tonalEq,
                    ) { update(controls.copy(tonal = t.copy(lowDb = it))) }
                    FusedSliderRow(
                        label = "Medios (dB)", value = t.midDb, range = CanonicalRanges.eqBandDb,
                        format = { "${"%+.1f".format(it)} dB" },
                        hint = "Medios −18..+18 dB",
                        spec = FusedControlSpecs.tonalEq,
                    ) { update(controls.copy(tonal = t.copy(midDb = it))) }
                    FusedSliderRow(
                        label = "Agudos (dB)", value = t.highDb, range = CanonicalRanges.eqBandDb,
                        format = { "${"%+.1f".format(it)} dB" },
                        hint = "Agudos −18..+18 dB",
                        spec = FusedControlSpecs.tonalEq,
                    ) { update(controls.copy(tonal = t.copy(highDb = it))) }
                    FusedSliderRow(
                        label = "Presencia (dB)", value = t.presenceDb, range = CanonicalRanges.eqPresenceDb,
                        format = { "${"%+.1f".format(it)} dB" },
                        hint = "Presencia 8–12 kHz −12..+12 dB",
                        spec = FusedControlSpecs.tonalEq,
                    ) { update(controls.copy(tonal = t.copy(presenceDb = it))) }
                    FusedSwitchRow(
                        label = "Compensación de loudness (ISO 226)", checked = t.loudnessComp,
                        spec = FusedControlSpecs.tonalLoudness,
                    ) { update(controls.copy(tonal = t.copy(loudnessComp = it))) }
                }
                OperatorCard(
                    title = "PULSO",
                    subtitle = "Dinámica maestra",
                    neutral = controls.dynamics.isNeutral(),
                    modifier = Modifier.weight(1f),
                    enterIndex = 5,
                    initiallyExpanded = section == null || section == FusionSection.PULSO,
                    abActive = "pulso" in abNeutralOps,
                    onAbToggle = {
                        toggleOperatorAb("pulso") { c ->
                            c.copy(dynamics = c.dynamics.copy(
                                punch = 0.0f, width = 1.0f, compRatio = 1.0f,
                                exciter = 0.0f, voice = 0.0f, safety = 0.0f, upmixImmersivity = 0.0f,
                            ))
                        }
                    }
                ) {
                    val d = controls.dynamics
                    FusedSliderRow(
                        label = "Pegada", value = d.punch, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Pegada 0..1",
                        spec = FusedControlSpecs.dynPunch,
                    ) { update(controls.copy(dynamics = d.copy(punch = it))) }
                    // F3b — Las 3 filas siguientes mapean a campos DEL
                    // CEREBRO (dynamics.width → spatialWidth,
                    // compThresholdDb → compressor, exciter →
                    // harmonicGain). En AUTO el cerebro es el único
                    // escritor: NO son sliders — muestran el valor VIVO
                    // aplicado (BrainAppliedState, último SEND aceptado
                    // por el daemon; "—" si aún no hay dispatch). En
                    // MANUAL el panel es el único escritor y vuelven a
                    // ser sliders. Las demás filas (pegada, seguridad,
                    // ratio, voz) no solapan con el cerebro y siguen
                    // siendo del panel en ambos modos.
                    if (isBrainAuto) {
                        FusedReadOnlyRow(
                            label = "Ancho M/S · spatialWidth",
                            valueText = brainApplied?.get("spatialWidth")
                                ?.let { "%.2f".format(it) } ?: "—",
                            hint = "AUTO · lo manda el cerebro (vivo aplicado)"
                        )
                    } else {
                        FusedSliderRow(
                            label = "Ancho M/S", value = d.width, range = 0f..2f,
                            format = { "%.2f".format(it) },
                            hint = "Ancho 0..2 (1 = neutro)",
                            spec = FusedControlSpecs.dynWidth,
                        ) { update(controls.copy(dynamics = d.copy(width = it))) }
                    }
                    FusedSliderRow(
                        label = "Seguridad (limitador)", value = d.safety, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Seguridad 0..1 (1 = activo)",
                        spec = FusedControlSpecs.dynSafety,
                    ) { update(controls.copy(dynamics = d.copy(safety = it))) }
                    if (isBrainAuto) {
                        FusedReadOnlyRow(
                            label = "Compresor · compressor",
                            valueText = brainApplied?.get("compressor")
                                ?.let { "%.2f".format(it) } ?: "—",
                            hint = "AUTO · lo manda el cerebro (amount 0..1, no dB)"
                        )
                    } else {
                        FusedSliderRow(
                            label = "Umbral compresor (dB)", value = d.compThresholdDb, range = CanonicalRanges.compressorThresholdDb,
                            format = { "%.0f dB".format(it) },
                            hint = "Umbral −60..0 dB",
                            spec = FusedControlSpecs.dynComp,
                        ) { update(controls.copy(dynamics = d.copy(compThresholdDb = it))) }
                    }
                    FusedSliderRow(
                        label = "Ratio compresor", value = d.compRatio, range = CanonicalRanges.compressorRatio,
                        format = { "%.1f:1".format(it) },
                        hint = "Ratio 1..20 (1 = sin compresión)",
                        spec = FusedControlSpecs.dynComp,
                    ) { update(controls.copy(dynamics = d.copy(compRatio = it))) }
                    // v2.5.523 (EXCITER MUERTO, orden de Esse 2026-12-04):
                    // el slider "Exciter" y la fila AUTO "Exciter ·
                    // harmonicGain" se RETIRARON de la superficie. Medido
                    // (sonda Fase A): exciter 0.0 ≡ 0.3 bit-exacto — el
                    // objeto SÍ cambia la señal (−54 dB a wet 0.3) pero
                    // es inaudible por diseño; arreglarlo para +0.5 dB de
                    // aire exigiría ×24.7 en amplitud (~3% THD, no viable).
                    // El campo dynamics.exciter se conserva en el modelo,
                    // el formato (.ivanna) y el JNI (slot 40) como LEGACY
                    // (sin UI) para no romper perfiles guardados; el
                    // sonido es idéntico con o sin el slider. El cerebro
                    // (AUTO) ya no lo muestra: harmonicGain sigue vivo en
                    // la telemetría del cerebro, no en esta tarjeta.
                    FusedSliderRow(
                        label = "Voz / prosodia", value = d.voice, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Voz 0..1",
                        spec = FusedControlSpecs.dynVoice,
                    ) { update(controls.copy(dynamics = d.copy(voice = it))) }
                    // REORG 524 (DUP-06): el slider "Inmersividad upmix
                    // (dinámica)" se RETIRÓ de la superficie. Era el
                    // segundo escritor de upmixing_immersivity: el mapa
                    // fusionado solo envía el valor espacial (ORBE) y en
                    // Ruta B este slider no llegaba (FusedControls.kt
                    // U1: "Dueño único: SpatialControls"). El campo
                    // dynamics.upmixImmersivity se conserva en el modelo
                    // como LEGACY (sin UI) para no romper perfiles
                    // guardados; el dueño único es ORBE → "Inmersividad
                    // upmix" (arriba, en ORBE·Ω — COMPARTIDO).
                }
            }

            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                OperatorCard(
                    title = "SALA VIVA",
                    subtitle = "Oyente + sala",
                    neutral = controls.listenerRoom.isNeutral(),
                    modifier = Modifier.weight(1f),
                    abActive = "sala" in abNeutralOps,
                    onAbToggle = {
                        toggleOperatorAb("sala") { c ->
                            c.copy(listenerRoom = c.listenerRoom.copy(
                                roomWet = 0.0f, hearingProfile = FusedHearingProfile.FLAT,
                                signatureRoom = 0, roomCorrDb = List(10) { 0.0f },
                            ))
                        }
                    }
                ) {
                    val r = controls.listenerRoom
                    FusedSliderRow(
                        label = "RT60 · SALA VIVA (s)", value = r.rt60Sec, range = 0.05f..1.5f,
                        format = { "%.2f s".format(it) },
                        hint = "RT60 0.05..1.5 s",
                        spec = FusedControlSpecs.salaRoom,
                    ) { update(controls.copy(listenerRoom = r.copy(rt60Sec = it))) }
                    FusedSliderRow(
                        label = "Tamaño de sala (m)", value = r.roomSizeM, range = 2f..12f,
                        format = { "%.1f m".format(it) },
                        hint = "Tamaño 2..12 m",
                        spec = FusedControlSpecs.salaRoom,
                    ) { update(controls.copy(listenerRoom = r.copy(roomSizeM = it))) }
                    FusedSliderRow(
                        label = "Wet RIR · SALA VIVA", value = r.roomWet, range = 0f..1f,
                        format = { "%.2f".format(it) },
                        hint = "Wet RIR 0..1",
                        spec = FusedControlSpecs.salaRoom,
                    ) { update(controls.copy(listenerRoom = r.copy(roomWet = it))) }
                    FusedOptionRow(
                        label = "Perfil auditivo",
                        options = FusedHearingProfile.entries.map { it.label },
                        selected = r.hearingProfile.ordinal,
                        spec = FusedControlSpecs.salaHearing,
                    ) {
                        update(controls.copy(listenerRoom = r.copy(hearingProfile = FusedHearingProfile.entries[it])))
                    }
                    FusedOptionRow(
                        label = "Sala firma (medida)",
                        options = listOf("Ninguna") + SignatureRooms.rooms.map { it.name },
                        selected = r.signatureRoom,
                        spec = FusedControlSpecs.salaSignatureRoom,
                    ) {
                        // applyTo pone signatureRoom + su RT60/tamaño/wet
                        // medidos (0 solo quita la sala, el resto intacto).
                        // El id viaja a Ruta A por el slot JNI 62.
                        update(controls.copy(listenerRoom = SignatureRooms.applyTo(r, it)))
                    }
                    Text(
                        "Corrección de sala por banda (10 bandas, solo corte −12..0 dB). " +
                            "En 0.0 dB en las 10 bandas manda la medición guardada; " +
                            "al mover una banda, manda tu ajuste.",
                        color = ivannaColors.textSecondary, style = IvannaType.Telemetry
                    )
                    // Fase 2 UI: controles nuevos (§C.1 del mapa). Las 10
                    // bandas son las de RoomProbe (31.5 Hz–16 kHz, una
                    // octava, Q ≈ 1.41); viajan por roomCorrDb0..9 del JNI
                    // fusionado y se persisten con el resto de FUSIÓN.
                    fun setRoomCorrBand(i: Int, v: Float) {
                        update(controls.copy(listenerRoom = r.copy(roomCorrDb = r.roomCorrDb.toMutableList().also { it[i] = v })))
                    }
                    FusedSliderRow(
                        label = "31.5 Hz", value = r.roomCorrDb[0], range = -12f..0f,
                        format = { "${"%+.1f".format(it)} dB" },
                        hint = "Banda 31.5 Hz −12..0 dB (solo corte)",
                        spec = FusedControlSpecs.salaRoomCorr,
                    ) { setRoomCorrBand(0, it) }
                    FusedSliderRow(
                        label = "63 Hz", value = r.roomCorrDb[1], range = -12f..0f,
                        format = { "${"%+.1f".format(it)} dB" },
                        hint = "Banda 63 Hz −12..0 dB (solo corte)",
                        spec = FusedControlSpecs.salaRoomCorr,
                    ) { setRoomCorrBand(1, it) }
                    FusedSliderRow(
                        label = "125 Hz", value = r.roomCorrDb[2], range = -12f..0f,
                        format = { "${"%+.1f".format(it)} dB" },
                        hint = "Banda 125 Hz −12..0 dB (solo corte)",
                        spec = FusedControlSpecs.salaRoomCorr,
                    ) { setRoomCorrBand(2, it) }
                    FusedSliderRow(
                        label = "250 Hz", value = r.roomCorrDb[3], range = -12f..0f,
                        format = { "${"%+.1f".format(it)} dB" },
                        hint = "Banda 250 Hz −12..0 dB (solo corte)",
                        spec = FusedControlSpecs.salaRoomCorr,
                    ) { setRoomCorrBand(3, it) }
                    FusedSliderRow(
                        label = "500 Hz", value = r.roomCorrDb[4], range = -12f..0f,
                        format = { "${"%+.1f".format(it)} dB" },
                        hint = "Banda 500 Hz −12..0 dB (solo corte)",
                        spec = FusedControlSpecs.salaRoomCorr,
                    ) { setRoomCorrBand(4, it) }
                    FusedSliderRow(
                        label = "1 kHz", value = r.roomCorrDb[5], range = -12f..0f,
                        format = { "${"%+.1f".format(it)} dB" },
                        hint = "Banda 1 kHz −12..0 dB (solo corte)",
                        spec = FusedControlSpecs.salaRoomCorr,
                    ) { setRoomCorrBand(5, it) }
                    FusedSliderRow(
                        label = "2 kHz", value = r.roomCorrDb[6], range = -12f..0f,
                        format = { "${"%+.1f".format(it)} dB" },
                        hint = "Banda 2 kHz −12..0 dB (solo corte)",
                        spec = FusedControlSpecs.salaRoomCorr,
                    ) { setRoomCorrBand(6, it) }
                    FusedSliderRow(
                        label = "4 kHz", value = r.roomCorrDb[7], range = -12f..0f,
                        format = { "${"%+.1f".format(it)} dB" },
                        hint = "Banda 4 kHz −12..0 dB (solo corte)",
                        spec = FusedControlSpecs.salaRoomCorr,
                    ) { setRoomCorrBand(7, it) }
                    FusedSliderRow(
                        label = "8 kHz", value = r.roomCorrDb[8], range = -12f..0f,
                        format = { "${"%+.1f".format(it)} dB" },
                        hint = "Banda 8 kHz −12..0 dB (solo corte)",
                        spec = FusedControlSpecs.salaRoomCorr,
                    ) { setRoomCorrBand(8, it) }
                    FusedSliderRow(
                        label = "16 kHz", value = r.roomCorrDb[9], range = -12f..0f,
                        format = { "${"%+.1f".format(it)} dB" },
                        hint = "Banda 16 kHz −12..0 dB (solo corte)",
                        spec = FusedControlSpecs.salaRoomCorr,
                    ) { setRoomCorrBand(9, it) }
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        SpecInfoButtonSmall(spec = FusedControlSpecs.salaSweep)
                        Text(
                            sweepSummary,
                            color = ivannaColors.textSecondary, style = IvannaType.Telemetry
                        )
                    }
                }
            }

// ── Fila 4: NEURO·Ω a lo ancho ───────────────────────────────
            OperatorCard(
                title = "NEURO·Ω",
                subtitle = "Cerebro neural · observa y gobierna, no procesa la señal",
                neutral = controls.brain.isNeutral(),
                modifier = Modifier.fillMaxWidth(),
                    enterIndex = 6,
                    initiallyExpanded = section == null || section == FusionSection.NEURO,
                abActive = "neuro" in abNeutralOps,
                onAbToggle = {
                    toggleOperatorAb("neuro") { c ->
                        c.copy(brain = c.brain.copy(mode = FusedBrainMode.MANUAL, adaptation = 0.0f))
                    }
                }
            ) {
                val b = controls.brain
                FusedOptionRow(
                    label = "Modo",
                    options = FusedBrainMode.entries.map { it.label },
                    selected = b.mode.ordinal,
                    spec = FusedControlSpecs.brainMode,
                ) {
                    update(controls.copy(brain = b.copy(mode = FusedBrainMode.entries[it])))
                }
                FusedSliderRow(
                    label = "Adaptación", value = b.adaptation, range = 0f..1f,
                    format = { "%.2f".format(it) },
                    hint = "Adaptación 0..1 (en MANUAL se fuerza a 0)",
                    spec = FusedControlSpecs.brainAdaptation,
                ) { update(controls.copy(brain = b.copy(adaptation = it))) }
                HorizontalDivider(color = ObsidianEdge)
                // F3b — Valores del cerebro EN VIVO (los 7 campos). Fuente:
                // BrainAppliedState (último SEND aceptado por el daemon).
                // En AUTO son los valores APLICADOS (el cerebro manda); en
                // MANUAL son el ÚLTIMO aplicado — el cerebro observa y la
                // decisión se muestra, pero no actúa (el panel manda los 3
                // que tiene; los otros 4 conservan su último valor).
                // "—" = el cerebro aún no ha despachado en esta sesión.
                Text(
                    if (isBrainAuto) "VALORES DEL CEREBRO · APLICADOS (EN VIVO)"
                    else "VALORES DEL CEREBRO · ÚLTIMO APLICADO (observa, no actúa)",
                    color = ivannaColors.accentGoldMuted, fontWeight = FontWeight.Bold,
                    style = IvannaType.MicroLabel, letterSpacing = 0.8.sp
                )
                BrainFieldRow("Compresor", brainApplied?.get("compressor")?.let { "%.2f".format(it) })
                BrainFieldRow("Reducción exciter", brainApplied?.get("exciterRed")?.let { "%.2f".format(it) })
                BrainFieldRow("Corte de agudos", brainApplied?.get("highCut")?.let { "%.0f Hz".format(it) })
                BrainFieldRow("Ancho espacial", brainApplied?.get("spatialWidth")?.let { "%.2f".format(it) })
                BrainFieldRow("Sonoridad objetivo", brainApplied?.get("loudnessTarget")?.let { "%.1f LUFS".format(it) })
                BrainFieldRow("Ganancia armónica", brainApplied?.get("harmonicGain")?.let { "%.2f".format(it) })
                BrainFieldRow("AntiDolby", brainApplied?.get("antiDolby")?.let { "%.2f".format(it) })
                HorizontalDivider(color = ObsidianEdge)
                Text(
                    "PERFIL NEURO (SOLO LECTURA — lo manda el perfil activo)",
                    color = ivannaColors.accentGoldMuted, fontWeight = FontWeight.Bold,
                    style = IvannaType.MicroLabel, letterSpacing = 0.8.sp
                )
                if (neuroProfile != null) {
                    val n = neuroProfile.neuromorphic
                    Text(
                        "P1 armónicos ${"%.2f".format(n.harmonicGain)} · P2 inhibición lateral ${"%.2f".format(n.lateralInhibition)}",
                        color = TextSecondary, style = IvannaType.Telemetry
                    )
                    Text(
                        "P3 compresión OHC ${"%.2f".format(n.ohcCompression)} · P4 ganancia máster ${"%+.1f".format(n.masterGainDb)} dB",
                        color = TextSecondary, style = IvannaType.Telemetry
                    )
                    Text(
                        "P5 ancho coclear ${n.cochlearBandwidth} · P6 modo cerebro ${if (neuroProfile.brain.mode == 0) "AUTO" else "MANUAL"}",
                        color = TextSecondary, style = IvannaType.Telemetry
                    )
                } else {
                    Text(
                        "Sin perfil activo.",
                        color = ivannaColors.textSecondary, style = IvannaType.Telemetry
                    )
                }
                HorizontalDivider(color = ObsidianEdge)
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    SpecInfoButtonSmall(spec = FusedControlSpecs.antiDolby)
                    Text(
                        "GUARDIÁN ANTIDOLBY · TELEMETRÍA (SOLO LECTURA)",
                        color = ivannaColors.accentGoldMuted, fontWeight = FontWeight.Bold,
                        style = IvannaType.MicroLabel, letterSpacing = 0.8.sp
                    )
                }
                AntiDolbyRow("Widener", antiDolby.widener) { "%.2f".format(it) }
                AntiDolbyRow("Boost EQ (dB)", antiDolby.eqBoostDb) { "${"%+.1f".format(it)} dB" }
                AntiDolbyRow("Spread", antiDolby.spread) { "%.2f".format(it) }
                AntiDolbyRow("Intensidad", antiDolby.intensity) { "%.2f".format(it) }
                if (!antiDolby.isAvailable) {
                    Text(
                        "Sin lectura del guardián (nativo sin implementar o sin señal).",
                        color = ivannaColors.textSecondary, style = IvannaType.Telemetry
                    )
                }
            }


            // ── FOTOHOLO·Ω ───────────────────────────────────────────────
            // 520 ítem 1 (P0): el interruptor FotoHolo + estado vivo del
            // daemon (publicado/encendido/intensidad/generación) vivía solo
            // tras DevMode en LaboratorioScreen (ruta laboratorio). Ahora
            // también está en OPERADORES, junto a los demás operadores.
            // FotoHoloCard es del mismo paquete; no necesita import.
            // 531 — la tarjeta recibe los controles VIVOS de esta pantalla
            // (para fotografiar el entorno al salir) y devuelve los
            // restaurados (para que los sliders no muestren valores viejos
            // ni re-empujen lo restaurado). El push pendiente con debounce
            // se cancela antes de sincronizar: si no, a los 120 ms
            // re-empujaría los controles viejos por encima de lo restaurado.
            FotoHoloCard(
                currentFusedControls = { controls },
                onFusedRestored = { restored ->
                    pushJob?.cancel()
                    controls = restored
                },
            )

            Spacer(Modifier.height(8.dp))

            }
    }
}

/** Tarjeta de un operador (patrón EngineCard de EnginesStatusScreen). */
@Composable
private fun OperatorCard(
    title: String,
    subtitle: String,
    neutral: Boolean,
    modifier: Modifier = Modifier,
    // A/B por operador (Fase 2): null = sin A/B en esta tarjeta.
    abActive: Boolean = false,
    onAbToggle: (() -> Unit)? = null,
    // T1: índice de entrada escalonada (0..6) y expansión inicial por ancla.
    enterIndex: Int = 0,
    initiallyExpanded: Boolean = true,
    content: @Composable ColumnScope.() -> Unit,
) {
    val ivannaColors = IvannaDesignSystem.colors
    var expanded by remember { mutableStateOf(initiallyExpanded) }
    // Entrada escalonada (T1): cada tarjeta entra con su retraso
    // (IvannaMotion.staggerDelayMs); solo opacity (graphicsLayer).
    var entered by remember { mutableStateOf(false) }
    LaunchedEffect(Unit) { entered = true }
    val enterAlpha by animateFloatAsState(
        targetValue = if (entered) 1f else 0f,
        animationSpec = tween(
            durationMillis = IvannaMotion.MEDIUM_MS,
            delayMillis = IvannaMotion.staggerDelayMs(enterIndex),
            easing = IvannaMotion.PremiumEasing
        ),
        label = "operator-enter",
    )
    Surface(
        onClick = { expanded = !expanded },
        modifier = modifier.graphicsLayer { alpha = enterAlpha },
        color = ObsidianSoft,
        shape = RoundedCornerShape(10.dp),
        border = androidx.compose.foundation.BorderStroke(
            1.dp,
            (if (neutral) AmberSignal else PhosphorGreen).copy(alpha = 0.35f)
        )
    ) {
        Column(Modifier.padding(14.dp)) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                Box(
                    Modifier.size(8.dp).clip(CircleShape)
                        .background(if (neutral) AmberSignal else PhosphorGreen)
                )
                Column(Modifier.weight(1f)) {
                    Text(
                        title, color = TextPrimary, fontWeight = FontWeight.Bold,
                        style = IvannaType.CardTitle, letterSpacing = 0.8.sp
                    )
                    Text(subtitle, color = ivannaColors.textSecondary, style = IvannaType.BodySmall)
                }
                Text(
                    if (neutral) "NEUTRO" else "ACTIVO",
                    color = if (neutral) AmberSignal else PhosphorGreen,
                    style = IvannaType.Telemetry,
                    fontWeight = FontWeight.Bold
                )
                // A/B: A = tus valores, B = este operador en neutro.
                if (onAbToggle != null) {
                    Box(
                        modifier = Modifier
                            .clip(RoundedCornerShape(6.dp))
                            .background(
                                if (abActive) AmberSignal.copy(alpha = 0.18f)
                                else ivannaColors.accentGold.copy(alpha = 0.12f)
                            )
                            .border(
                                1.dp,
                                if (abActive) AmberSignal else ivannaColors.accentGold,
                                RoundedCornerShape(6.dp)
                            )
                            .clickable { onAbToggle() }
                            .padding(horizontal = 8.dp, vertical = 4.dp),
                        contentAlignment = Alignment.Center
                    ) {
                        Text(
                            if (abActive) "B · NEUTRO" else "A/B",
                            color = if (abActive) AmberSignal else ivannaColors.accentGold,
                            style = IvannaType.Telemetry,
                            fontWeight = FontWeight.Bold
                        )
                    }
                }
                Icon(
                    if (expanded) Icons.Default.ExpandLess else Icons.Default.ExpandMore,
                    contentDescription = null, tint = ivannaColors.textSecondary, modifier = Modifier.size(18.dp)
                )
            }
            AnimatedVisibility(
                visible = expanded,
                enter = fadeIn(animationSpec = IvannaMotion.Tween.medium()) +
                    expandVertically(
                        animationSpec = tween(
                            durationMillis = IvannaMotion.MEDIUM_MS,
                            easing = IvannaMotion.PremiumEasing
                        )
                    ),
                exit = fadeOut(animationSpec = IvannaMotion.Tween.medium()) +
                    shrinkVertically(
                        animationSpec = tween(
                            durationMillis = IvannaMotion.MEDIUM_MS,
                            easing = IvannaMotion.PremiumEasing
                        )
                    )
            ) {
                Column {
                    Spacer(Modifier.height(8.dp))
                    HorizontalDivider(color = ObsidianEdge)
                    Spacer(Modifier.height(8.dp))
                    Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                        content()
                    }
                }
            }
        }
    }
}

/** Fila slider: etiqueta + valor actual, slider con su rango, pista del rango. */
@Composable
private fun FusedSliderRow(
    label: String,
    value: Float,
    range: ClosedFloatingPointRange<Float>,
    format: (Float) -> String,
    hint: String,
    spec: SpecInfo? = null, // v2.5.473 §6: "i" junto al control
    onValueChange: (Float) -> Unit,
) {
    val ivannaColors = IvannaDesignSystem.colors
    Column {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(label, color = TextPrimary, style = IvannaType.ControlLabel, fontWeight = FontWeight.Bold, modifier = Modifier.weight(1f))
            if (spec != null) SpecInfoButtonSmall(spec = spec)
            Text(
                format(value), color = ivannaColors.live, style = IvannaType.ControlValue,
                fontWeight = FontWeight.Bold
            )
        }
        // SAFMUS — wrapper del repo (SafmusComposeSlider.kt, MISMO paquete,
        // se resuelve sin importar): sanea y clampa el valor. NO es el
        // Slider de Material3.
        Slider(
            value = value,
            onValueChange = onValueChange,
            valueRange = range,
            modifier = Modifier.fillMaxWidth(),
            colors = IvannaComponents.safmusSliderColors()
        )
        Text(hint, color = ivannaColors.textSecondary, style = IvannaType.Telemetry)
        // Fase 2: la explicación visible junto al control (antes solo vivía
        // detrás del botón ⓘ). La ficha no se reescribe: se muestra spec.what.
        if (spec != null) SpecInline(spec = spec)
        // Reorganización UI Fase 2: etiqueta llana (sección + para qué /
        // cuándo + nivel) junto al control; SIN DEFINIR se muestra como tal.
        PlainLabelBlock(spec = spec)
    }
}

/** Fila de solo lectura: etiqueta + valor vivo, sin slider. F3b: en AUTO
 * los 3 controles de PULSO que solapan con el cerebro muestran aquí el
 * valor VIVO aplicado (BrainAppliedState); el usuario no puede moverlos. */
@Composable
private fun FusedReadOnlyRow(
    label: String,
    valueText: String,
    hint: String,
) {
    val ivannaColors = IvannaDesignSystem.colors
    Column {
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(label, color = TextPrimary, style = IvannaType.ControlLabel, fontWeight = FontWeight.Bold, modifier = Modifier.weight(1f))
            Text(
                valueText, color = ivannaColors.live, style = IvannaType.ControlValue,
                fontWeight = FontWeight.Bold
            )
        }
        Text(hint, color = ivannaColors.textSecondary, style = IvannaType.Telemetry)
    }
}

/** Fila de valor del cerebro en la tarjeta NEURO·Ω (F3b): etiqueta + valor
 * aplicado, o "—" si el cerebro aún no ha despachado en esta sesión. */
@Composable
private fun BrainFieldRow(label: String, valueText: String?) {
    val ivannaColors = IvannaDesignSystem.colors
    Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically
    ) {
        Text(label, color = TextSecondary, style = IvannaType.Telemetry, modifier = Modifier.weight(1f))
        Text(
            valueText ?: "—", color = ivannaColors.live, style = IvannaType.ControlValue,
            fontWeight = FontWeight.Bold
        )
    }
}

/** Fila toggle: etiqueta + Switch. */
@Composable
private fun FusedSwitchRow(
    label: String,
    checked: Boolean,
    spec: SpecInfo? = null, // v2.5.473 §6
    onCheckedChange: (Boolean) -> Unit,
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween
    ) {
        Text(
            label, color = TextPrimary, style = IvannaType.ControlLabel,
            fontWeight = FontWeight.Bold, modifier = Modifier.weight(1f)
        )
        if (spec != null) SpecInfoButtonSmall(spec = spec)
        Switch(
            checked = checked,
            onCheckedChange = onCheckedChange,
            colors = IvannaComponents.switchColors()
        )
    }
    // Fase 2: explicación visible junto al interruptor (ver FusedSliderRow).
    if (spec != null) SpecInline(spec = spec)
    // Reorganización UI Fase 2: etiqueta llana (ver FusedSliderRow).
    PlainLabelBlock(spec = spec)
}

/** Fila de opciones excluyentes (modo, curva, perfil, preset, modo cerebro). */
@Composable
private fun FusedOptionRow(
    label: String,
    options: List<String>,
    selected: Int,
    spec: SpecInfo? = null, // v2.5.473 §6
    onSelected: (Int) -> Unit,
) {
    val ivannaColors = IvannaDesignSystem.colors
    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
            Text(label, color = TextPrimary, style = IvannaType.ControlLabel, fontWeight = FontWeight.Bold, modifier = Modifier.weight(1f))
            if (spec != null) SpecInfoButtonSmall(spec = spec)
        }
        // Fase 2: explicación visible junto a las opciones (ver FusedSliderRow).
        if (spec != null) SpecInline(spec = spec)
        // Reorganización UI Fase 2: etiqueta llana (ver FusedSliderRow).
        PlainLabelBlock(spec = spec)
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            options.forEachIndexed { index, option ->
                val isSelected = index == selected
                Box(
                    modifier = Modifier
                        .weight(1f)
                        .clip(RoundedCornerShape(8.dp))
                        .background(
                            if (isSelected) ivannaColors.accentGold.copy(alpha = 0.18f)
                            else ObsidianEdge.copy(alpha = 0.4f)
                        )
                        .border(
                            1.dp,
                            if (isSelected) ivannaColors.accentGold else ObsidianEdge,
                            RoundedCornerShape(8.dp)
                        )
                        .clickable { onSelected(index) }
                        .padding(horizontal = 6.dp, vertical = 8.dp),
                    contentAlignment = Alignment.Center
                ) {
                    Text(
                        text = option,
                        color = if (isSelected) ivannaColors.accentGold else ivannaColors.textSecondary,
                        style = IvannaType.Telemetry,
                        fontWeight = FontWeight.Bold,
                        maxLines = 1
                    )
                }
            }
        }
    }
}

/**
 * Botón de acción (patrón ActionButton de MagiskStatusPanel).
 *
 * T1: acento dorado (antes cian); press 0.97 + tick háptico
 * (IvannaMotion: rememberPressScale + ivannaTick) en cada pulsación.
 * Solo transform (ivannaPressScale → graphicsLayer), sin layout.
 */
@Composable
private fun FusedActionButton(
    label: String,
    enabled: Boolean,
    modifier: Modifier = Modifier,
    onClick: () -> Unit,
) {
    val ivannaColors = IvannaDesignSystem.colors
    val interactionSource = remember { MutableInteractionSource() }
    val pressed = IvannaMotion.rememberIvannaPressed(interactionSource)
    val pressScale = IvannaMotion.rememberPressScale(pressed)
    val haptics = LocalHapticFeedback.current
    val containerColor = if (enabled) ivannaColors.accentGold.copy(alpha = 0.18f) else ObsidianEdge.copy(alpha = 0.4f)
    val borderColor = if (enabled) ivannaColors.accentGold else ObsidianEdge
    val textColor = if (enabled) ivannaColors.accentGold else ivannaColors.textSecondary
    Box(
        modifier = with(IvannaMotion) {
            modifier
                .ivannaPressScale(pressScale)
                .clip(RoundedCornerShape(8.dp))
                .background(containerColor)
                .border(1.dp, borderColor, RoundedCornerShape(8.dp))
                .clickable(
                    interactionSource = interactionSource,
                    indication = LocalIndication.current,
                    enabled = enabled,
                    onClick = {
                        with(IvannaMotion) { haptics.ivannaTick() }
                        onClick()
                    }
                )
                .padding(horizontal = 12.dp, vertical = 10.dp)
        },
        contentAlignment = Alignment.Center
    ) {
        Text(
            text = label,
            color = textColor,
            style = IvannaType.ControlValue,
            fontWeight = FontWeight.Bold,
            maxLines = 1
        )
    }
}

/** Una lectura del guardián AntiDolby; "—" sin lectura (nunca se inventa). */
@Composable
private fun AntiDolbyRow(label: String, value: Float, format: (Float) -> String) {
    val ivannaColors = IvannaDesignSystem.colors
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween
    ) {
        Text(label, color = TextSecondary, style = IvannaType.Telemetry)
        Text(
            if (value.isFinite()) format(value) else "—",
            color = if (value.isFinite()) ivannaColors.live else ivannaColors.textSecondary,
            style = IvannaType.ControlValue, fontWeight = FontWeight.Bold
        )
    }
}
