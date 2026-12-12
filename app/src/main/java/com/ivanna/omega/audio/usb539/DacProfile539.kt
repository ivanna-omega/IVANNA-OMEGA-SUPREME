package com.ivanna.omega.audio.usb539

import android.content.Context
import android.content.SharedPreferences
import kotlin.math.abs

/**
 * DacProfile539 — perfil guardado por DAC USB (v2.5.539, módulo nuevo).
 *
 * Qué guarda, por cada DAC: modo (bit-perfect o procesado IVANNA), techo de
 * sample rate, volumen, balance, pad de silencio al conectar (0..3000 ms),
 * pausa en llamada y los valores de ORBE / HOLOS / sala que ese DAC debe
 * usar. Así, al reconectar el mismo DAC, IVANNA puede restaurar SU ajuste
 * sin pisar el ajuste de otro DAC ni el de la bocina.
 *
 * Identidad: la clave principal es VID+PID+nombre normalizado. La búsqueda
 * cae en cascada honesta: 1) VID+PID+nombre exacto, 2) mismo VID+PID con
 * otro nombre (firmware que cambia el string), 3) mismo nombre sin VID/PID
 * conocidos. Nunca se inventa un perfil: si no hay ninguno, [load] da null
 * y [loadOrDefault] da el perfil seguro por defecto SIN guardarlo.
 *
 * Serialización: texto simple versionado con separador '|' y escape por
 * porcentaje, sin librerías. Un texto corrupto o de otra versión decodifica
 * a null (fail-closed), nunca a valores a medias.
 *
 * HOOK EXACTO (no cableado aquí: esta tarea no toca archivos ajenos):
 * en `UsbAudioProManager.onDeviceAttached(device)` (audio/UsbAudioProManager.kt,
 * tras `hasAudioStreamingInterface(device)` y antes de
 * `activateUnifiedDacPath(device)`) llamar:
 *   val store = DacProfileStore539.fromContext(appContext)
 *   val profile = store.loadOrDefault(
 *       device.vendorId, device.productId,
 *       device.productName ?: device.deviceName)
 * y aplicar profile.mode / techo / volumen / ORBE / HOLOS / sala en el
 * mismo punto donde hoy se sincroniza la ruta unificada. El pad
 * (profile.padMs) se aplica como silencio antes del primer bloque audible
 * tras conectar; pauseOnCall lo consume quien ya escucha el estado de
 * llamada. Guardar con store.save(profile) cuando el usuario cambie algo
 * en la pantalla de ajustes del DAC.
 */

/** Modo de trabajo del DAC: sin tocar la señal, o con el motor IVANNA. */
enum class DacMode539 {
    /** Señal intacta: sin ORBE/HOLOS/sala, sin ganancia software, sin dither. */
    BIT_PERFECT,

    /** El motor IVANNA procesa (ORBE/HOLOS/sala del perfil). */
    IVANNA_PROCESSED
}

data class DacProfile539(
    /** USB vendor id 0..0xFFFF; 0 = desconocido. */
    val vendorId: Int = 0,
    /** USB product id 0..0xFFFF; 0 = desconocido. */
    val productId: Int = 0,
    /** Nombre visible del DAC (productName); se limpia al validar. */
    val displayName: String = "",
    val mode: DacMode539 = DacMode539.IVANNA_PROCESSED,
    /** Techo de sample rate pedido por el usuario, en Hz. */
    val maxSampleRateHz: Int = DEFAULT_MAX_SAMPLE_RATE_HZ,
    /** Volumen del perfil en dB, -60..0. Default prudente: no arrancar a 0 dB. */
    val volumeDb: Float = DEFAULT_VOLUME_DB,
    /** Balance L/R software: -1 = solo izquierdo, 0 = centro, +1 = solo derecho. */
    val balance: Float = 0f,
    /** Silencio inicial al conectar (anti-click / estabilizar reloj), 0..3000 ms. */
    val padMs: Int = DEFAULT_PAD_MS,
    /** Pausar la reproducción cuando entra una llamada. */
    val pauseOnCall: Boolean = true,
    /** ORBE 0..1 (misma escala que el motor: 1.0 es el máximo). */
    val orbeAmount: Float = 0f,
    /** HOLOS 0..1 (misma escala que el motor: 1.0 es el máximo). */
    val holosAmount: Float = 0f,
    /** Sala: RT60 en segundos, 0.05..1.5 (mismo rango que FusedControls). */
    val roomRt60Sec: Float = 0.34f,
    /** Sala: tamaño en metros, 2..12 (mismo rango que FusedControls). */
    val roomSizeM: Float = 5.0f,
    /** Sala: mezcla wet 0..1 (mismo rango que FusedControls). */
    val roomWet: Float = 0.22f
) {
    /**
     * Copia con todos los valores dentro de rango. Todo lo que entra de
     * fuera (UI, disco, un perfil viejo) pasa por aquí antes de usarse o
     * guardarse. NaN/Infinity caen al default de su campo, no se propagan.
     */
    fun validated(): DacProfile539 = copy(
        vendorId = vendorId.coerceIn(0, 0xFFFF),
        productId = productId.coerceIn(0, 0xFFFF),
        displayName = sanitizeName(displayName),
        maxSampleRateHz = maxSampleRateHz.coerceIn(MIN_SAMPLE_RATE_HZ, MAX_SAMPLE_RATE_HZ),
        volumeDb = finiteOr(volumeDb, DEFAULT_VOLUME_DB).coerceIn(MIN_VOLUME_DB, 0f),
        balance = finiteOr(balance, 0f).coerceIn(-1f, 1f),
        padMs = padMs.coerceIn(0, MAX_PAD_MS),
        orbeAmount = finiteOr(orbeAmount, 0f).coerceIn(0f, 1f),
        holosAmount = finiteOr(holosAmount, 0f).coerceIn(0f, 1f),
        roomRt60Sec = finiteOr(roomRt60Sec, 0.34f).coerceIn(0.05f, 1.5f),
        roomSizeM = finiteOr(roomSizeM, 5.0f).coerceIn(2f, 12f),
        roomWet = finiteOr(roomWet, 0.22f).coerceIn(0f, 1f)
    )

    /**
     * Techo efectivo: la mayor tasa estándar que NO supera el techo pedido.
     * Pedir 100 kHz da 96 kHz, nunca 176.4 kHz (el techo manda hacia abajo).
     */
    fun effectiveMaxSampleRateHz(): Int {
        val ceiling = validated().maxSampleRateHz
        return STANDARD_SAMPLE_RATES_HZ.lastOrNull { it <= ceiling }
            ?: STANDARD_SAMPLE_RATES_HZ.first()
    }

    /** Clave estable de almacenamiento: VID+PID+nombre normalizado. */
    fun storageKey(): String = storageKey(vendorId, productId, displayName)

    /** true si este perfil es del mismo aparato físico que la identidad dada. */
    fun matches(vendorId: Int, productId: Int, name: String?): Boolean =
        matchScore(vendorId, productId, name) > 0

    /**
     * Puntaje de identidad para la cascada de búsqueda:
     * 3 = VID+PID+nombre, 2 = VID+PID, 1 = solo nombre, 0 = no es este DAC.
     * VID/PID en 0 (desconocidos) nunca cuentan como coincidencia.
     */
    internal fun matchScore(vendorId: Int, productId: Int, name: String?): Int {
        val idsKnown = vendorId in 1..0xFFFF && productId in 1..0xFFFF &&
            this.vendorId in 1..0xFFFF && this.productId in 1..0xFFFF
        val idsMatch = idsKnown && this.vendorId == vendorId && this.productId == productId
        val nameMatch = normalizeName(displayName).isNotEmpty() &&
            normalizeName(displayName) == normalizeName(name ?: "")
        return when {
            idsMatch && nameMatch -> 3
            idsMatch -> 2
            // Solo nombre: únicamente si los IDs no contradicen (alguno desconocido).
            nameMatch && (!idsKnown) -> 1
            else -> 0
        }
    }

    /** Texto versionado simple, sin librerías. Ver [decode]. */
    fun encode(): String {
        val p = validated()
        return listOf(
            FORMAT_VERSION,
            p.vendorId.toString(),
            p.productId.toString(),
            escape(p.displayName),
            p.mode.name,
            p.maxSampleRateHz.toString(),
            p.volumeDb.toString(),
            p.balance.toString(),
            p.padMs.toString(),
            if (p.pauseOnCall) "1" else "0",
            p.orbeAmount.toString(),
            p.holosAmount.toString(),
            p.roomRt60Sec.toString(),
            p.roomSizeM.toString(),
            p.roomWet.toString()
        ).joinToString("|")
    }

    companion object {
        const val FORMAT_VERSION = "dac539v1"
        const val MIN_SAMPLE_RATE_HZ = 8_000
        const val MAX_SAMPLE_RATE_HZ = 768_000
        const val DEFAULT_MAX_SAMPLE_RATE_HZ = 192_000
        const val MIN_VOLUME_DB = -60f
        const val DEFAULT_VOLUME_DB = -12f
        const val MAX_PAD_MS = 3_000
        const val DEFAULT_PAD_MS = 250
        const val MAX_NAME_CHARS = 80

        /** Tasas estándar UAC, de menor a mayor. */
        val STANDARD_SAMPLE_RATES_HZ = intArrayOf(
            8_000, 11_025, 16_000, 22_050, 32_000, 44_100, 48_000, 88_200,
            96_000, 176_400, 192_000, 352_800, 384_000, 705_600, 768_000
        )

        /** Perfil seguro para un DAC nunca visto (no se guarda solo). */
        fun defaultFor(vendorId: Int, productId: Int, name: String?): DacProfile539 =
            DacProfile539(
                vendorId = vendorId,
                productId = productId,
                displayName = name ?: ""
            ).validated()

        fun storageKey(vendorId: Int, productId: Int, name: String?): String {
            val vid = vendorId.coerceIn(0, 0xFFFF)
            val pid = productId.coerceIn(0, 0xFFFF)
            // Hash corto del nombre normalizado: distingue dos DAC del mismo
            // modelo con nombres distintos sin meter el nombre crudo en la clave.
            val nameHash = normalizeName(name ?: "").hashCode()
                .let { abs(it.toLong()).toString(16) }
            return "dac_%04x_%04x_%s".format(vid, pid, nameHash)
        }

        /** Nombre comparable: minúsculas, espacios colapsados, sin extremos. */
        fun normalizeName(name: String): String =
            name.trim().lowercase().replace(Regex("\\s+"), " ")

        /** Nombre guardable: sin separadores de formato ni saltos, acotado. */
        fun sanitizeName(name: String): String =
            name.replace('|', ' ').replace('\n', ' ').replace('\r', ' ')
                .trim().replace(Regex("\\s+"), " ")
                .take(MAX_NAME_CHARS).trim()

        /**
         * Decodifica [encode]. Null si la versión no es esta, faltan campos,
         * el modo no existe o algún número no parsea. Los valores fuera de
         * rango se recortan con [validated] (un perfil viejo no rompe).
         */
        fun decode(text: String?): DacProfile539? {
            if (text.isNullOrBlank()) return null
            val parts = text.split('|')
            if (parts.size != 15 || parts[0] != FORMAT_VERSION) return null
            val mode = DacMode539.entries.firstOrNull { it.name == parts[4] } ?: return null
            val pause = when (parts[9]) {
                "1" -> true
                "0" -> false
                else -> return null
            }
            return DacProfile539(
                vendorId = parts[1].toIntOrNull() ?: return null,
                productId = parts[2].toIntOrNull() ?: return null,
                displayName = unescape(parts[3]),
                mode = mode,
                maxSampleRateHz = parts[5].toIntOrNull() ?: return null,
                volumeDb = parts[6].toFloatOrNull() ?: return null,
                balance = parts[7].toFloatOrNull() ?: return null,
                padMs = parts[8].toIntOrNull() ?: return null,
                pauseOnCall = pause,
                orbeAmount = parts[10].toFloatOrNull() ?: return null,
                holosAmount = parts[11].toFloatOrNull() ?: return null,
                roomRt60Sec = parts[12].toFloatOrNull() ?: return null,
                roomSizeM = parts[13].toFloatOrNull() ?: return null,
                roomWet = parts[14].toFloatOrNull() ?: return null
            ).validated()
        }

        /**
         * Elige el mejor perfil guardado para una identidad, con la cascada
         * 3/2/1 de [matchScore]. Función pura: la usa el store y los tests.
         */
        fun selectBest(
            profiles: List<DacProfile539>,
            vendorId: Int,
            productId: Int,
            name: String?
        ): DacProfile539? =
            profiles.map { it.validated() }
                .map { it to it.matchScore(vendorId, productId, name) }
                .filter { it.second > 0 }
                .maxByOrNull { it.second }
                ?.first

        private fun finiteOr(value: Float, fallback: Float): Float =
            if (value.isFinite()) value else fallback

        // Escape mínimo para que el nombre nunca rompa el formato:
        // '%' primero al escapar, al revés al desescapar.
        private fun escape(raw: String): String =
            raw.replace("%", "%25").replace("|", "%7C")
                .replace("\n", "%0A").replace("\r", "%0D")

        private fun unescape(escaped: String): String =
            escaped.replace("%0D", "\r").replace("%0A", "\n")
                .replace("%7C", "|").replace("%25", "%")
    }
}

/**
 * Almacén de perfiles por DAC sobre SharedPreferences propias
 * ("ivanna_dac_profiles_539"), un texto [DacProfile539.encode] por DAC.
 * No toca las preferencias del resto de la app.
 */
class DacProfileStore539(private val prefs: SharedPreferences) {

    /** Todos los perfiles legibles; los textos corruptos se ignoran. */
    @Synchronized
    fun loadAll(): List<DacProfile539> =
        prefs.all.entries
            .filter { it.key.startsWith(KEY_PREFIX) }
            .mapNotNull { DacProfile539.decode(it.value as? String) }

    /** Perfil de este DAC, o null si nunca se guardó uno para él. */
    @Synchronized
    fun load(vendorId: Int, productId: Int, name: String?): DacProfile539? =
        DacProfile539.selectBest(loadAll(), vendorId, productId, name)

    /** Perfil guardado o, si no hay, el default seguro (sin guardarlo). */
    fun loadOrDefault(vendorId: Int, productId: Int, name: String?): DacProfile539 =
        load(vendorId, productId, name)
            ?: DacProfile539.defaultFor(vendorId, productId, name)

    /** Guarda el perfil ya validado y devuelve lo que quedó guardado. */
    @Synchronized
    fun save(profile: DacProfile539): DacProfile539 {
        val clean = profile.validated()
        prefs.edit().putString(KEY_PREFIX + clean.storageKey(), clean.encode()).apply()
        return clean
    }

    /**
     * Borra el perfil que [load] devolvería para esa identidad (incluido
     * el encontrado por la cascada VID/PID o nombre). true si había algo.
     */
    @Synchronized
    fun delete(vendorId: Int, productId: Int, name: String?): Boolean {
        val found = load(vendorId, productId, name) ?: return false
        prefs.edit().remove(KEY_PREFIX + found.storageKey()).apply()
        return true
    }

    companion object {
        const val PREFS_NAME = "ivanna_dac_profiles_539"
        private const val KEY_PREFIX = "profile_"

        fun fromContext(context: Context): DacProfileStore539 =
            DacProfileStore539(
                context.applicationContext
                    .getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
            )
    }
}
