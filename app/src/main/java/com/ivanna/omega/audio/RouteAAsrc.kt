package com.ivanna.omega.audio

import android.util.Log
import com.ivanna.omega.core.NativeLibraryLoader

/**
 * ASRC MAGISTRAL para Ruta A — envoltorio Kotlin del nativo
 * `ivanna_route_a_asrc` (FIR 319 taps + Catmull-Rom + FIR Ψ 64 taps/oído).
 *
 * REGLA #1 DE ESSE (2026-11-11): nada básico, magistral, omnipotente,
 * riguroso, literal. Esto reemplaza al remuestreador Kotlin de 64 taps
 * (StereoAudioResampler) como actuador de corrección de reloj: el FIR
 * 319 taps del v6 es ~20 dB mejor en transitorios y la FIR Ψ añade el
 * campo acústico. El remuestreador Kotlin QUEDA como fallback (fail-closed).
 *
 * Arquitectura:
 *  - El nativo vive en libivanna_omega.so (mismo target que DSPBridge).
 *  - Una instancia por reproducción (estado FIR + posición fraccionaria
 *    + historia Ψ son locales, sin compartir entre pistas).
 *  - processInto(): el nativo produce un número variable de frames por
 *    bloque (ratio ≠ 1.0); un FIFO interno absorbe la diferencia y
 *    devuelve siempre la cadencia del bloque de entrada, para que
 *    track.write() vea escrituras regulares y el contrato de bloque del
 *    DSP no se rompa. Sin allocs en el camino de audio (buffers
 *    reutilizados; solo crece el scratch si llega un bloque mayor).
 *  - setClockCorrectionPpm(): alimenta el ratio del nativo desde el PLL
 *    (AudioTrackBufferPll). Si el nativo NO está disponible, es no-op y
 *    el llamador debe usar resampler.setClockCorrectionPpm (fallback).
 *  - FIR Ψ: VIVA POR DEFECTO (2026-11-11, directiva de Esse: Ψ funciona
 *    sí o sí). La app calcula los taps ella misma con PsiCore (Ec. 2 ILD +
 *    Ec. 4 η + designFir 64 taps/oído) y alimenta η con la coherencia de
 *    la envolvente 1–8 Hz medida en los propios bloques: NO depende del
 *    daemon ni de ninguna SHM. setPsiFir + setPsiActive quedan para una
 *    fuente externa futura (fusión/daemon); mientras haya taps externos,
 *    mandan ellos. setPsiAuto(true) devuelve la propiedad a la app.
 *
 * Fail-closed: si la librería nativa no carga o la creación falla,
 * isAvailable=false y processInto() es passthrough (copia entrada→salida).
 * El audio sigue sonando con el remuestreador Kotlin; nunca se rompe.
 */
class RouteAAsrc {

    companion object {
        private const val TAG = "IVANNA_ROUTE_A_ASRC"
        // ── 531 (ASRC ACTIVO, orden de Esse 2026-12-06 22:59) ────────────
        // El ASRC «ya debe estar en función afuerza»: default true =
        // ASRC activo. La deriva medida (+221 a +308 ppm) está DENTRO del
        // riel ±500 ppm, así que la condición «etapa 5A medida» está
        // cumplida y el bypass ya no hace falta. Conmutable en runtime:
        // se lee al crear cada instancia (RouteAAsrc()); la reproducción
        // en curso no cambia (su instancia ya decidió), la siguiente sí.
        // Afecta a Route A (BridgePlayer) Y a la captura (PlaybackCapture
        // Service usa la misma clase): ambas comparten el ASRC.
        // LEGACY 0033 (decisión de Esse 2026-11-16, RETIRADA por la 531):
        // el ASRC no iba en el Snapdragon y se bypassaba (default false)
        // porque en noviembre el servo pedía −635 ppm y se saturaba
        // (riel ±500 ppm). El código del bypass NO se borra: queda con
        // flag (asrcEnabled=false = passthrough bit-exacto, ver REPORT
        // 0033) como apagado explícito si alguna vez hace falta.
        @Volatile
        var asrcEnabled: Boolean = true

        /**
         * Motivo del estado vigente (Bug #4, release 513): el estado ya no
         * es mudo. Default (531): ASRC activo por orden de Esse.
         * `tryReviveIfClockValid` lo actualiza en cada intento (éxito o
         * no). Solo diagnóstico: la UI lo muestra vía `statusDetail()`.
         * LEGACY 0033: el default era el bypass por decisión de Esse
         * 2026-11-16; retirado por la 531 (deriva medida dentro del riel).
         */
        @Volatile
        var bypassReason: String = "531: ASRC ACTIVO por orden de Esse 2026-12-06 22:59 (deriva +221..+308 ppm dentro del riel ±500 ppm)"

        /**
         * Puerta de salida de BYPASS 0033 con reloj válido (Bug #4).
         * Espejo en Kotlin de `dsp/asrc_revival.hpp::decideAsrcRevival`
         * (misma guarda, mismos umbrales: deriva dentro del riel ±500 ppm
         * — la demanda 459 de −635 ppm estaba FUERA del riel — y buffer
         * con hueco, occupancy < capacity). Si las tres se cumplen, pone
         * `asrcEnabled=true` y devuelve true; si no, deja el flag en
         * false, registra el motivo en `bypassReason` y devuelve false.
         *
         * 531: con asrcEnabled=true por defecto, la puerta ya NO es la
         * que enciende el ASRC al arrancar; queda como guarda de
         * RE-activación (si el flag se apaga a mano, vuelve a intentarlo
         * cuando el reloj lo permite) y como verificación de que la
         * deriva sigue en riel. La llama IvannaBridgePlayer con
         * reintentos (1 cada 10 s, 518): con la mejor fuente de reloj
         * disponible (PLL si tiene lock, si no el reloj de escritura,
         * que funciona también en direct_pcm donde getTimestamp() no
         * devuelve nunca). LEGACY (f9155554): un único intento por
         * reproducción en el primer isDriftLocked del PLL — inalcanzable
         * en direct_pcm e insuficiente en float (la primera estima es la
         * más ruidosa); sustituido por el reintento con backoff del
         * BridgePlayer. El flag se lee al crear cada instancia; además
         * `tryActivateNow()` lo aplica en caliente a la instancia viva.
         * Sin llamada, el comportamiento audible es idéntico al de 0033
         * (bypass) — solo si el flag está en false.
         */
        @JvmStatic
        fun tryReviveIfClockValid(
            clockValid: Boolean, driftPpm: Double,
            occupancyFrames: Long, capacityFrames: Long
        ): Boolean {
            val reason = when {
                !clockValid || !driftPpm.isFinite() ->
                    "clock-invalid: sin reloj válido"
                driftPpm > 500.0 || driftPpm < -500.0 ->
                    "drift-beyond-correction-rail: |$driftPpm| > 500 ppm"
                capacityFrames <= 0L || occupancyFrames >= capacityFrames ->
                    "buffer-overfull: occupancy $occupancyFrames >= capacity $capacityFrames"
                else -> null
            }
            if (reason != null) {
                bypassReason = reason
                Log.i(TAG, "ASRC sigue en BYPASS (0033): $reason")
                return false
            }
            asrcEnabled = true
            bypassReason = "revival-ok: reloj válido, deriva en riel, buffer con hueco"
            Log.i(TAG, "ASRC sale de BYPASS (0033): $bypassReason (próxima reproducción)")
            return true
        }

        /**
         * Etiqueta honesta del estado del ASRC de Ruta A (470, crítica
         * externa verificada). "BYPASS (0033)" cuando asrcEnabled=false
         * (apagado explícito): el nativo ni se crea y la corrección de
         * reloj la lleva el resampler Kotlin / pacing, NO el FIR 319
         * taps. Sin esta etiqueta, la UI presentaba el ASRC como
         * "corrigiendo activamente" aunque el nativo estuviera bypassado
         * (la tarjeta CORE ASRC leía el servo PLL, no el ASRC). Función
         * pura para que la UI y la telemetría usen la misma fuente de
         * verdad. 531: el default es ACTIVO, no bypass.
         */
        @JvmStatic
        fun statusLabel(asrcEnabled: Boolean): String =
            if (asrcEnabled) "ASRC: ACTIVO (Ruta A)" else "ASRC: BYPASS (0033)"

        /**
         * Etiqueta + motivo (Bug #4): el bypass ya no es mudo. Con el
         * flag en false muestra por qué sigue en bypass (default 0033,
         * o el motivo del último intento de reactivación).
         */
        @JvmStatic
        fun statusDetail(): String =
            "${statusLabel(asrcEnabled)} — $bypassReason"
        private const val FIFO_CAP_FRAMES = 16384       // ~341 ms a 48 kHz
        private const val FIFO_HIGH_WATER_FRAMES = 8192 // válvula: drenar extra
        private const val FIFO_DRAIN_EXTRA_FRAMES = 512
        private const val PSI_TAPS = 64
        // LEGACY v2.5.457 — SNAP DE NIVEL DESACTIVADO (ver setLevelSnapFrames).
        // El snap soltaba contenido sin bajar el nivel; el nivel lo controla
        // el ritmo de escritura del reproductor (pacing). Estas constantes y
        // applyLevelSnap se conservan (nunca se borra código) como
        // pass-through: pendingSnapFrames siempre es 0, así que applyLevelSnap
        // devuelve la salida drenada sin tocarla.
        @Suppress("unused")
        private const val LEVEL_SNAP_MAX_FRAMES = 2048L
        // Dip de 64 frames (~1.33 ms a 48 kHz) en el empalme del snap:
        // fade-out antes del salto y fade-in después, para no hacer click.
        private const val SNAP_FADE_FRAMES = 64
        // Duplicado máximo por llamada a processInto (el resto queda
        // pendiente para el próximo bloque; acotado por la capacidad de
        // asrcOut, que ya lleva +512 frames de margen).
        private const val SNAP_MAX_PER_CALL = 512
    }

    private val loaded = NativeLibraryLoader.ensureLoaded()

    private var handle: Long = 0L

    // LEGACY v2.5.457 — snap desactivado: pendingSnapFrames siempre es 0
    // (setLevelSnapFrames es no-op y el reproductor ya no lo llama).
    // Se conserva el campo para que applyLevelSnap siga siendo pass-through
    // y reset()/close() lo dejen en 0.
    private var pendingSnapFrames: Long = 0L
    // Fade-in pendiente (frames) de la segunda mitad del dip de un snap
    // anterior: se aplica al inicio del próximo bloque drenado.
    private var snapFadeInRemaining: Int = 0

    /**
     * true si el ASRC está HABILITADO (asrcEnabled) Y el nativo está
     * cargado Y la instancia se creó. false = bypass nativo (apagado
     * explícito con asrcEnabled=false, LEGACY 0033) o fallback Kotlin:
     * processInto() es passthrough y la corrección de reloj la lleva el
     * remuestreador Kotlin (o nadie, si el PLL también está en bypass —
     * ver IvannaBridgePlayer). 531: asrcEnabled=true por defecto, así
     * que el camino normal es ASRC activo.
     */
    val isAvailable: Boolean
        get() = asrcEnabled && loaded && handle != 0L

    // FIFO circular (frames estéreo). fifoRead/fifoWrite en frames.
    private val fifo = FloatArray(FIFO_CAP_FRAMES * 2)
    private var fifoRead = 0
    private var fifoWrite = 0
    private var fifoCount = 0

    // Scratch de salida del nativo (reutilizado; crece si hace falta).
    private var scratchOut = FloatArray(4096 * 2)

    init {
        // 531: con el ASRC activo por defecto (asrcEnabled=true) se crea
        // la instancia nativa y el FIR 319 taps + Ψ trabajan desde el
        // primer bloque; el servo del PLL alimenta su ratio vía
        // setClockCorrectionPpm (IvannaBridgePlayer). LEGACY 0033: con
        // el bypass (asrcEnabled=false) no se crea ni la instancia
        // nativa: cero coste de FIR/Ψ.
        if (loaded && asrcEnabled) {
            handle = runCatching { nativeCreate() }.getOrDefault(0L)
            if (handle == 0L) {
                Log.w(TAG, "ASRC nativo no se pudo crear; fallback Kotlin activo")
            } else {
                runCatching { nativeSetEnabled(handle, true) }
            }
        } else if (!asrcEnabled) {
            Log.i(TAG, "ASRC bypass nativo (0033): sin instancia nativa, AudioTrack manda el reloj")
        }
    }

    /**
     * Activación EN CALIENTE (518, fix del revival): crea la instancia
     * nativa en la reproducción VIVA cuando el flag acaba de ponerse en
     * true por `tryReviveIfClockValid`. Sin esto, la instancia creada
     * con asrcEnabled=false (handle=0, passthrough) nunca se enteraba:
     * solo la SIGUIENTE reproducción nacía con ASRC, y Esse veía el
     * bypass durante todo el tema en curso aunque el revival hubiera
     * tenido éxito. Fail-closed: si el flag sigue en false, la lib no
     * cargó o la creación nativa falla, devuelve false y la instancia
     * sigue en passthrough (sin cambio audible). La creación es segura
     * en mitad del stream: el FIR arranca con historia a cero (rampa
     * suave de ~319 frames, sin discontinuidad: un filtro lineal con
     * estado inicial cero no puede producir un salto) y Ψ se auto-diseña
     * en el primer bloque (default nativo psiAuto=1). Se re-aplica la
     * tasa porque `setSampleRate()` fue no-op con el bypass. Llamar solo
     * desde el hilo del reproductor (el mismo de `processInto`).
     * Idempotente: si ya está disponible, no hace nada y devuelve true.
     */
    fun tryActivateNow(sampleRateHz: Float): Boolean {
        if (isAvailable) return true
        if (!asrcEnabled || !loaded) return false
        handle = runCatching { nativeCreate() }.getOrDefault(0L)
        if (handle == 0L) {
            Log.w(TAG, "ASRC en caliente: el nativo no se pudo crear; sigue passthrough")
            return false
        }
        runCatching { nativeSetEnabled(handle, true) }
        runCatching { nativeSetSampleRate(handle, sampleRateHz) }
        Log.i(TAG, "ASRC activado en caliente (revival): FIR 319 taps vivo en la reproducción en curso")
        return isAvailable
    }

    /**
     * Procesa `inFrames` (estéreo intercalado) de `input` y escribe la
     * salida en `out`. Devuelve los frames escritos (<= out.size/2).
     * Sin nativo: passthrough (copia) y devuelve inFrames.
     * El llamador debe dimensionar `out` con al menos inFrames frames
     * (más margen si usa el high-water drain).
     */
    fun processInto(input: FloatArray, inFrames: Int, out: FloatArray): Int {
        if (inFrames <= 0) return 0
        val need = inFrames * 2
        if (input.size < need) return 0
        if (out.size < need) return 0
        if (!isAvailable) {
            // Fallback: passthrough. La corrección de reloj la lleva el
            // remuestreador Kotlin (el llamador lo sabe por isAvailable).
            input.copyInto(out, 0, 0, need)
            return inFrames
        }
        // Capacidad de salida del nativo: ratio máx 1.001 + carry ±1.
        val outCapFrames = (inFrames * 1002 / 1000) + 32
        if (scratchOut.size < outCapFrames * 2) {
            scratchOut = FloatArray(outCapFrames * 2)
        }
        val produced = runCatching {
            nativeProcess(handle, input, inFrames, scratchOut, outCapFrames)
        }.getOrDefault(0)
        if (produced <= 0) {
            // El nativo no produjo nada (bloque vacío o error): devolver
            // lo que haya en el FIFO para no dejar el track sin datos.
            return applyLevelSnap(drainFifo(out, inFrames), out)
        }
        appendFifo(scratchOut, produced)
        return applyLevelSnap(drainFifo(out, inFrames), out)
    }

    /** Alimenta el ratio del nativo desde el PLL (ppm). No-op sin nativo. */
    fun setClockCorrectionPpm(ppm: Double) {
        if (!isAvailable) return
        runCatching { nativeSetClockCorrectionPpm(handle, ppm) }
    }

    /**
     * LEGACY v2.5.457 — SNAP DE NIVEL DESACTIVADO (no-op). Antes (455) el
     * PLL emitía un salto discreto de frames y aquí se aplicaba sobre la
     * salida drenada. El snap soltaba contenido sin bajar el nivel (el
     * productor rellenaba el hueco), así que el nivel lo controla ahora el
     * ritmo de escritura del reproductor (pacing). Este método ya no hace
     * nada (ignora el valor) y el reproductor ya no lo llama; se conserva
     * la firma para no romper la API. applyLevelSnap queda como pass-through
     * (pendingSnapFrames siempre es 0).
     */
    fun setLevelSnapFrames(frames: Long) {
        // No-op legacy (457): el nivel lo controla el pacing, no el snap.
    }

    /** Snap de nivel pendiente de aplicar (diagnóstico, frames). Siempre 0 (legacy 457). */
    val levelSnapPending: Long
        get() = pendingSnapFrames

    /** Tasa de muestreo del track (Hz) para el diseño del FIR Ψ. */
    fun setSampleRate(sampleRateHz: Float) {
        if (!isAvailable) return
        runCatching { nativeSetSampleRate(handle, sampleRateHz) }
    }

    /** Geometría del campo Ψ: radio de cabeza (m), distancia (m), azimut (rad). */
    fun setPsiGeometry(headRadiusM: Float, distanceM: Float, azimuthRad: Float) {
        if (!isAvailable) return
        runCatching { nativeSetPsiGeometry(handle, headRadiusM, distanceM, azimuthRad) }
    }

    /** Auto-diseño de Ψ por la app (default true). false = Ψ apagada. */
    fun setPsiAuto(autoOn: Boolean) {
        if (!isAvailable) return
        runCatching { nativeSetPsiAuto(handle, autoOn) }
    }

    /** Congela el diseño de los FIR Ψ (taps fijos, puerta como esté). */
    fun setPsiDesignHold(hold: Boolean) {
        if (!isAvailable) return
        runCatching { nativeSetPsiDesignHold(handle, hold) }
    }

    /** η actual del campo [0,1] (diagnóstico). 0.5 sin nativo. */
    val psiEta: Double
        get() = if (!isAvailable) 0.5 else runCatching { nativePsiEta(handle) }.getOrDefault(0.5)

    /** Última coherencia de envolvente medida [0,1] (diagnóstico). */
    val psiCoherence: Double
        get() = if (!isAvailable) 0.5 else runCatching { nativePsiCoherence(handle) }.getOrDefault(0.5)

    /** Puerta Ψ: true = el campo convoluciona (telemetría en vivo v2.5.407). */
    val psiActive: Boolean
        get() = if (!isAvailable) false else runCatching { nativePsiActive(handle) }.getOrDefault(false)

    /** Corrección de reloj APLICADA por el nativo (ppm, telemetría v2.5.407). */
    val clockCorrectionPpm: Double
        get() = if (!isAvailable) 0.0 else runCatching { nativeClockCorrectionPpm(handle) }.getOrDefault(0.0)

    /** FIR Ψ del cerebro (64 taps por oído). No-op sin nativo. */
    fun setPsiFir(firL: FloatArray, firR: FloatArray) {
        if (!isAvailable) return
        if (firL.size < PSI_TAPS || firR.size < PSI_TAPS) return
        runCatching { nativeSetPsiFir(handle, firL, firR) }
    }

    /** Puerta Ψ: true = el campo convoluciona; false = bypass. */
    fun setPsiActive(active: Boolean) {
        if (!isAvailable) return
        runCatching { nativeSetPsiActive(handle, active) }
    }

    /** Reinicia el estado (seek, reroute, cambio de pista). */
    fun reset() {
        fifoRead = 0
        fifoWrite = 0
        fifoCount = 0
        pendingSnapFrames = 0L
        snapFadeInRemaining = 0
        if (isAvailable) runCatching { nativeReset(handle) }
    }

    fun close() {
        if (handle != 0L) {
            runCatching { nativeDestroy(handle) }
            handle = 0L
        }
        fifoRead = 0
        fifoWrite = 0
        fifoCount = 0
        pendingSnapFrames = 0L
        snapFadeInRemaining = 0
    }

    // ── Snap de nivel (v2.5.455, LEGACY 457: pass-through) ─────────────
    // applyLevelSnap se conserva sin cambios (nunca se borra código); con
    // pendingSnapFrames siempre en 0 devuelve la salida drenada sin tocarla.
    // El nivel lo controla el ritmo de escritura del reproductor (pacing).
    private fun applyLevelSnap(frames: Int, out: FloatArray): Int {
        var take = frames
        // Fade-in pendiente de un snap anterior (segunda mitad del dip).
        if (snapFadeInRemaining > 0 && take > 0) {
            val fade = minOf(snapFadeInRemaining, take)
            applyFadeIn(out, 0, fade)
            snapFadeInRemaining -= fade
        }
        val snap = pendingSnapFrames
        if (snap == 0L || take <= 0) return take
        if (snap > 0) {
            // Soltar: dejar al menos 1 frame entregado.
            val drop = minOf(snap, (take - 1).toLong()).toInt()
            if (drop <= 0) return take
            val delivered = take - drop
            applyFadeOut(out, maxOf(0, delivered - SNAP_FADE_FRAMES), delivered)
            snapFadeInRemaining = SNAP_FADE_FRAMES
            pendingSnapFrames -= drop
            return delivered
        } else {
            // Duplicar: repetir los últimos `dup` frames de lo entregado.
            val room = out.size / 2 - take
            val dup = minOf(-snap, room.toLong(), SNAP_MAX_PER_CALL.toLong()).toInt()
            if (dup <= 0) return take
            val srcStart = (take - dup) * 2
            out.copyInto(out, take * 2, srcStart, srcStart + dup * 2)
            // Dip en el empalme (dentro del mismo bloque).
            applyFadeOut(out, maxOf(0, take - SNAP_FADE_FRAMES), take)
            applyFadeIn(out, take, minOf(SNAP_FADE_FRAMES, dup))
            pendingSnapFrames += dup
            return take + dup
        }
    }

    // Rampa lineal de 1.0 a ~0.0 sobre [startFrame, endFrame).
    private fun applyFadeOut(buf: FloatArray, startFrame: Int, endFrame: Int) {
        val n = endFrame - startFrame
        if (n <= 0) return
        for (i in 0 until n) {
            val g = 1.0f - (i + 1).toFloat() / n.toFloat()
            buf[(startFrame + i) * 2] *= g
            buf[(startFrame + i) * 2 + 1] *= g
        }
    }

    // Rampa lineal de ~0.0 a 1.0 sobre [startFrame, startFrame+frames).
    private fun applyFadeIn(buf: FloatArray, startFrame: Int, frames: Int) {
        if (frames <= 0) return
        for (i in 0 until frames) {
            val g = (i + 1).toFloat() / frames.toFloat()
            buf[(startFrame + i) * 2] *= g
            buf[(startFrame + i) * 2 + 1] *= g
        }
    }

    // ── FIFO interno (anillo, sin allocs) ────────────────────────────────

    private fun appendFifo(src: FloatArray, frames: Int) {
        var remaining = frames
        var srcOff = 0
        while (remaining > 0) {
            // Si el FIFO se llenaría, descartar lo más viejo (fail-safe:
            // mejor perder ~ms de audio que bloquear el hilo o crecer sin
            // límite; el PLL mantiene la tasa y esto no debería ocurrir).
            if (fifoCount >= FIFO_CAP_FRAMES) {
                val drop = minOf(remaining, fifoCount)
                fifoRead = (fifoRead + drop) % FIFO_CAP_FRAMES
                fifoCount -= drop
                Log.w(TAG, "FIFO ASRC lleno; descartados $drop frames viejos")
            }
            val space = FIFO_CAP_FRAMES - fifoCount
            val chunk = minOf(remaining, space)
            val first = minOf(chunk, FIFO_CAP_FRAMES - fifoWrite)
            src.copyInto(fifo, fifoWrite * 2, srcOff * 2, srcOff * 2 + first * 2)
            if (first < chunk) {
                src.copyInto(fifo, 0, (srcOff + first) * 2, (srcOff + first) * 2 + (chunk - first) * 2)
            }
            fifoWrite = (fifoWrite + chunk) % FIFO_CAP_FRAMES
            fifoCount += chunk
            srcOff += chunk
            remaining -= chunk
        }
    }

    private fun drainFifo(out: FloatArray, wantFrames: Int): Int {
        if (fifoCount <= 0) return 0
        // Válvula high-water: si el FIFO acumuló demasiado (deriva
        // sostenida), drenar un poco extra para bajar el backlog.
        var take = minOf(wantFrames, fifoCount)
        if (fifoCount > FIFO_HIGH_WATER_FRAMES) {
            take = minOf(fifoCount, wantFrames + FIFO_DRAIN_EXTRA_FRAMES)
        }
        take = minOf(take, out.size / 2)
        val first = minOf(take, FIFO_CAP_FRAMES - fifoRead)
        fifo.copyInto(out, 0, fifoRead * 2, fifoRead * 2 + first * 2)
        if (first < take) {
            fifo.copyInto(out, first * 2, 0, (take - first) * 2)
        }
        fifoRead = (fifoRead + take) % FIFO_CAP_FRAMES
        fifoCount -= take
        return take
    }

    private external fun nativeCreate(): Long
    private external fun nativeDestroy(handle: Long)
    // 0033: abre/cierra el bypass del nativo (defensa en profundidad;
    // la capa Kotlin ya hace passthrough con !isAvailable).
    private external fun nativeSetEnabled(handle: Long, enabled: Boolean)
    private external fun nativeProcess(
        handle: Long, input: FloatArray, inFrames: Int,
        out: FloatArray, outCap: Int
    ): Int
    private external fun nativeSetClockCorrectionPpm(handle: Long, ppm: Double)
    private external fun nativeSetSampleRate(handle: Long, sampleRateHz: Float)
    private external fun nativeSetPsiGeometry(handle: Long, headRadiusM: Float, distanceM: Float, azimuthRad: Float)
    private external fun nativeSetPsiAuto(handle: Long, autoOn: Boolean)
    private external fun nativeSetPsiDesignHold(handle: Long, hold: Boolean)
    private external fun nativePsiEta(handle: Long): Double
    private external fun nativePsiCoherence(handle: Long): Double
    private external fun nativePsiActive(handle: Long): Boolean
    private external fun nativeClockCorrectionPpm(handle: Long): Double
    private external fun nativeSetPsiActive(handle: Long, active: Boolean)
    private external fun nativeSetPsiFir(handle: Long, firL: FloatArray, firR: FloatArray)
    private external fun nativeReset(handle: Long)
}
