// FusedControlsRampedTest.kt — Tests JVM de F3c (v2.5.512): rampa de controles.
//
// Qué fija este test:
//  1. FusedRampPolicy (pura, sin Android ni JNI): la rampa efectiva es
//     40–80 ms (15–30 hops @ 48 kHz, hop 128), nunca el auto -1 sin
//     traducir; sin cambio no hay rampa; NaN/Inf se clampan y nunca
//     llegan a la rampa.
//  2. Cableado (stub JNI, Rol 4 del consejo): safeSetFusedControls ya
//     no llama a la variante inmediata — applyToNative despacha por
//     routeANativeSink a la variante rampada con los hops de la política,
//     con el snapshot COMPLETO (61 parámetros) y un solo sink por push.
//     El stub es la sustitución del sink en el test: sin .so cargada no
//     hay otra forma de observar la rama elegida (safeSetFusedControls
//     retorna antes por isLoaded y el `external fun` no se puede mockear;
//     por eso el test llama a applyToNative, la función a la que delega
//     safeSetFusedControls tras el gate isLoaded, que no se toca).
//  3. Sin stale: un cambio de slider actualiza SOLO el parámetro deseado;
//     un segundo cambio re-basa desde el último snapshot empujado.
//
// Lo que este test NO cubre (lo cubre el host C++ o el vivo):
//  - Monotonicidad / no-overshoot / snap final exacto / re-base desde el
//    valor interpolado vigente: test_param_ramp_s12.cpp (8 tests:
//    RampInterpolatesMonotonicallyOverExpectedHops,
//    ReprogrammedRampRebasesFromCurrentValue, NewPushSupersedesRamp,
//    RampOutputStaysFiniteBelowCeiling, ModeChangeStillUsesModeFadeNotRamp…).
//  - Que el sonido no tenga escalón audible: verificación en vivo por Esse.
//  - El fade de snapshot de Ruta B (~50 ms) + frescura 100 ms: es otra
//    ruta/otro motor (audioserver); aquí solo se fija que el camino Kotlin
//    no añade un segundo suavizado en Ruta A.
package com.ivanna.omega.audio

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner

// Robolectric: el bridge toca android.util.Log y NativeLibraryLoader al
// inicializarse (mismo patrón que FusedControlsBridgeTest).
@RunWith(RobolectricTestRunner::class)
class FusedControlsRampedTest {

    private data class SinkCall(
        val controls: FusedControls,
        val roomCorr: List<Float>,
        val hops: Int,
    )

    private val zeroRoomCorr: List<Float> = List(10) { 0.0f }
    private val calls = mutableListOf<SinkCall>()
    private lateinit var savedSink: (FusedControls, List<Float>, Int) -> Unit

    @Before
    fun setUp() {
        savedSink = FusedControlsBridge.routeANativeSink
        FusedControlsBridge.resetRampForTest()
        calls.clear()
        // Stub JNI (Rol 4): el fake registra cada empuje a Ruta A sin .so.
        FusedControlsBridge.routeANativeSink = { c, rc, hops ->
            calls.add(SinkCall(c, rc, hops))
        }
    }

    @After
    fun tearDown() {
        FusedControlsBridge.routeANativeSink = savedSink
        FusedControlsBridge.resetRampForTest()
    }

    // ── Política: ventana 40–80 ms ──────────────────────────────────────

    @Test
    fun `la ventana de rampa es 40-80 ms en hops`() {
        assertEquals(15, FusedRampPolicy.MIN_HOPS)
        assertEquals(30, FusedRampPolicy.MAX_HOPS)
        assertEquals(24, FusedRampPolicy.DEFAULT_HOPS)
        assertEquals(128, FusedRampPolicy.HOP_SAMPLES)
        assertEquals(48000, FusedRampPolicy.SAMPLE_RATE_HZ)
        assertEquals(40.0, FusedRampPolicy.durationMs(15), 0.0)
        assertEquals(64.0, FusedRampPolicy.durationMs(24), 0.0)
        assertEquals(80.0, FusedRampPolicy.durationMs(30), 0.0)
    }

    @Test
    fun `un cambio de amount pide el centro de la ventana (24 hops, 64 ms)`() {
        // El auto nativo pediría 7 hops (~18.7 ms) para esto: bajo el piso
        // del consejo. La política traduce -1 a 24 hops.
        val from = FusedControls()
        val to = from.copy(spatial = SpatialControls(amount = 0.3f))
        assertEquals(24, FusedRampPolicy.rampHopsFor(from, to))
        assertEquals(64.0, FusedRampPolicy.durationMs(24), 0.0)
        // Lo mismo para HOLOS: el cambio de amount no depende del operador.
        val holos = from.copy(field = FieldControls(amount = 0.0f))
        assertEquals(24, FusedRampPolicy.rampHopsFor(from, holos))
    }

    @Test
    fun `un salto de EQ de 12 dB pide 24 hops (0_5 dB por hop)`() {
        val from = FusedControls()
        val to = from.copy(tonal = TonalControls(lowDb = 12.0f))
        assertEquals(24, FusedRampPolicy.rampHopsFor(from, to))
    }

    @Test
    fun `un salto pequeno de EQ no baja de 40 ms`() {
        // 1 dB pediría ceil(1/0.5) = 2 hops (~5.3 ms) en el auto nativo;
        // la política lo sube al piso de la ventana: 15 hops = 40 ms.
        val from = FusedControls()
        val to = from.copy(tonal = TonalControls(lowDb = 1.0f))
        assertEquals(15, FusedRampPolicy.rampHopsFor(from, to))
        assertEquals(40.0, FusedRampPolicy.durationMs(15), 0.0)
    }

    @Test
    fun `un salto extremo de umbral se acota a 80 ms`() {
        // Umbral -12 → -60 dB = 48 dB: ceil(48/0.5) = 96 hops; la ventana
        // manda y lo acota a 30 hops (80 ms, 1.6 dB/hop). Compromiso
        // documentado: manda la duración, no el tope de 0.5 dB/hop.
        val from = FusedControls()
        val to = from.copy(dynamics = DynamicsControls(compThresholdDb = -60.0f))
        assertEquals(30, FusedRampPolicy.rampHopsFor(from, to))
        assertEquals(80.0, FusedRampPolicy.durationMs(30), 0.0)
    }

    @Test
    fun `sin cambio no hay rampa (hops 0, inmediato)`() {
        val c = FusedControls()
        assertEquals(0, FusedRampPolicy.rampHopsFor(c, c))
        // Sin `from` (primer push) y sin cambio vs defaults: tampoco.
        assertEquals(0, FusedRampPolicy.rampHopsFor(null, FusedControls()))
    }

    @Test
    fun `solo cambia un discreto no hay rampa de parametros`() {
        // El modo es discreto: el nativo lo aplica con el snap final /
        // fundido de modo, no se interpola. La política devuelve 0 y el
        // sink toma la rama inmediata (el fundido de modo vive en C++).
        val from = FusedControls()
        val to = from.copy(spatial = SpatialControls(mode = FusedSpatialMode.SPEAKERS))
        assertEquals(0, FusedRampPolicy.rampHopsFor(from, to))
        // Ni la curva tonal ni un preset Phi solos piden rampa.
        val curve = from.copy(tonal = TonalControls(curve = FusedTonalCurve.ELITE))
        assertEquals(0, FusedRampPolicy.rampHopsFor(from, curve))
    }

    @Test
    fun `primer push sin from usa el centro de la ventana`() {
        val to = FusedControls().copy(spatial = SpatialControls(amount = 0.5f))
        assertEquals(24, FusedRampPolicy.rampHopsFor(null, to))
    }

    @Test
    fun `NaN e Infinitos se clampan y nunca llegan a la rampa`() {
        // amount NaN → lo (0.0); lowDb +Inf → hi (18.0). El cálculo no
        // lanza, no devuelve NaN y se queda en la ventana [0, 30].
        val from = FusedControls()
        val to = from.copy(
            spatial = SpatialControls(amount = Float.NaN),
            tonal = TonalControls(lowDb = Float.POSITIVE_INFINITY),
        )
        val hops = FusedRampPolicy.rampHopsFor(from, to)
        assertTrue(hops in 0..30)
        assertTrue(FusedRampPolicy.durationMs(hops).isFinite())
        // NaN contra NaN (mismo snapshot no-finito en ambos lados) = sin
        // cambio tras el clamp: 0 hops, sin rampa fantasma.
        assertEquals(0, FusedRampPolicy.rampHopsFor(to, to))
        // -Inf en un amount: clampa a lo y se trata como cambio continuo.
        val negInf = from.copy(field = FieldControls(amount = Float.NEGATIVE_INFINITY))
        assertEquals(24, FusedRampPolicy.rampHopsFor(from, negInf))
    }

    @Test
    fun `la rampa aplica igual en AUTO y en MANUAL (el modo no cambia los hops)`() {
        // F3b: en AUTO los 3 sliders solapados son solo-lectura; la rampa
        // cubre los sliders que el usuario SÍ mueve (ORBE/HOLOS y resto)
        // en ambos modos. El modo es discreto y no entra en el cálculo.
        val fromAuto = FusedControls()
        val toAuto = fromAuto.copy(spatial = SpatialControls(amount = 0.3f))
        val fromManual = fromAuto.copy(brain = BrainControls(mode = FusedBrainMode.MANUAL))
        val toManual = fromManual.copy(spatial = SpatialControls(amount = 0.3f))
        assertEquals(24, FusedRampPolicy.rampHopsFor(fromAuto, toAuto))
        assertEquals(24, FusedRampPolicy.rampHopsFor(fromManual, toManual))
    }

    // ── Cableado: un solo camino, variante rampada, snapshot completo ───

    @Test
    fun `un cambio de slider despacha por la variante rampada con 24 hops`() {
        val base = FusedControls()
        FusedControlsBridge.applyToNative(base, zeroRoomCorr)
        // Primer push sin cambio vs defaults: inmediato, 0 hops.
        assertEquals(1, calls.size)
        assertEquals(0, calls[0].hops)
        val moved = base.copy(spatial = SpatialControls(amount = 0.3f))
        FusedControlsBridge.applyToNative(moved, zeroRoomCorr)
        assertEquals(2, calls.size)
        assertEquals(24, calls[1].hops)
        assertEquals(64.0, FusedRampPolicy.durationMs(calls[1].hops), 0.0)
        assertEquals(moved, calls[1].controls)
    }

    @Test
    fun `un cambio de slider actualiza solo el parametro deseado (sin stale)`() {
        val base = FusedControls(
            spatial = SpatialControls(amount = 1.0f, azimuthDeg = 45.0f, distanceM = 1.0f),
            field = FieldControls(amount = 0.5f, phiAmount = 0.5f),
            tonal = TonalControls(lowDb = 2.0f, midDb = -1.0f),
            dynamics = DynamicsControls(width = 1.2f, exciter = 0.4f),
        )
        FusedControlsBridge.applyToNative(base, zeroRoomCorr)
        val moved = base.copy(spatial = base.spatial.copy(amount = 0.3f))
        FusedControlsBridge.applyToNative(moved, zeroRoomCorr)
        assertEquals(2, calls.size)
        val sent = calls[1].controls
        // El snapshot enviado ES el snapshot completo vigente: solo el
        // amount cambió; todo lo demás es idéntico al snapshot anterior
        // (nada vuelve a defaults ni a valores viejos).
        assertEquals(moved, sent)
        assertEquals(0.3f, sent.spatial.amount, 0.0f)
        assertEquals(45.0f, sent.spatial.azimuthDeg, 0.0f)
        assertEquals(0.5f, sent.field.amount, 0.0f)
        assertEquals(2.0f, sent.tonal.lowDb, 0.0f)
        assertEquals(1.2f, sent.dynamics.width, 0.0f)
        assertEquals(0.4f, sent.dynamics.exciter, 0.0f)
        // Y la corrección de sala viaja con el snapshot (10 bandas).
        assertEquals(zeroRoomCorr, calls[1].roomCorr)
    }

    @Test
    fun `un segundo cambio re-basa desde el ultimo snapshot (sin stale)`() {
        val a = FusedControls().copy(spatial = SpatialControls(amount = 0.3f))
        FusedControlsBridge.applyToNative(a, zeroRoomCorr)
        // Segundo cambio DURANTE la rampa en curso (64 ms): el `from`
        // del segundo push es el objetivo del primero, no un valor viejo.
        // El re-base desde el valor interpolado vigente lo hace el nativo
        // (test C++ ReprogrammedRampRebasesFromCurrentValue); aquí se fija
        // que Kotlin no reintroduce el snapshot anterior.
        val b = a.copy(spatial = a.spatial.copy(amount = 0.6f))
        FusedControlsBridge.applyToNative(b, zeroRoomCorr)
        assertEquals(2, calls.size)
        assertEquals(24, calls[1].hops)
        assertEquals(b, calls[1].controls)
        assertEquals(0.6f, calls[1].controls.spatial.amount, 0.0f)
        // Un tercer cambio vuelve a partir del segundo, no del primero.
        val c = b.copy(field = FieldControls(amount = 0.8f))
        FusedControlsBridge.applyToNative(c, zeroRoomCorr)
        assertEquals(3, calls.size)
        assertEquals(c, calls[2].controls)
        assertEquals(0.6f, calls[2].controls.spatial.amount, 0.0f)
        assertEquals(0.8f, calls[2].controls.field.amount, 0.0f)
    }

    @Test
    fun `no hay rampa doble - un push es exactamente una llamada al sink`() {
        // Una sola capa de smoothing en Ruta A: un push = una llamada al
        // sink con unos hops. Si otro setter rampeara por su cuenta, este
        // test vería 2 llamadas. (La Ruta B no se cuenta aquí: su fade de
        // snapshot vive en el efecto, no en este camino.)
        val moved = FusedControls().copy(spatial = SpatialControls(amount = 0.3f))
        FusedControlsBridge.applyToNative(moved, zeroRoomCorr)
        assertEquals(1, calls.size)
        assertEquals(24, calls[0].hops)
        // Y un restore de perfil (snapshot completo distinto) igual: 1 push.
        val profile = FusedControls(
            spatial = SpatialControls(amount = 0.8f, mode = FusedSpatialMode.SPEAKERS),
            field = FieldControls(amount = 0.9f),
            tonal = TonalControls(lowDb = 3.0f, highDb = -2.0f),
        )
        FusedControlsBridge.applyToNative(profile, zeroRoomCorr)
        assertEquals(2, calls.size)
        assertTrue(calls[1].hops in FusedRampPolicy.MIN_HOPS..FusedRampPolicy.MAX_HOPS)
    }

    @Test
    fun `un restore de perfil con salto grande de EQ se acota a 80 ms`() {
        val base = FusedControls()
        FusedControlsBridge.applyToNative(base, zeroRoomCorr)
        val profile = base.copy(
            tonal = TonalControls(lowDb = 10.0f, midDb = -8.0f, highDb = 6.0f),
            dynamics = DynamicsControls(compThresholdDb = -40.0f),
        )
        FusedControlsBridge.applyToNative(profile, zeroRoomCorr)
        assertEquals(2, calls.size)
        // máx|Δ| en dB = 28 dB (umbral) → ceil(28/0.5) = 56 → techo 30.
        assertEquals(30, calls[1].hops)
        assertEquals(profile, calls[1].controls)
    }

    @Test
    fun `un cambio solo de attack o de split pide el centro de la ventana`() {
        // v2.5.522 (FORMATO .ivanna): attack/release y split son continuos
        // (espejo del probe de FusedChain::rampHopsFor): un cambio solo de
        // ellos pide 24 hops (64 ms), no 0 (inmediato, con escalón) ni
        // rampa de dB (no son dB).
        val from = FusedControls()
        val attack = from.copy(
            dynamics = DynamicsControls(compAttackMs = 10.0f),
        )
        assertEquals(24, FusedRampPolicy.rampHopsFor(from, attack))
        val release = from.copy(
            dynamics = DynamicsControls(compReleaseMs = 120.0f),
        )
        assertEquals(24, FusedRampPolicy.rampHopsFor(from, release))
        val split = from.copy(
            split = SplitControls(transientAmount = 0.46f),
        )
        assertEquals(24, FusedRampPolicy.rampHopsFor(from, split))
    }
}
