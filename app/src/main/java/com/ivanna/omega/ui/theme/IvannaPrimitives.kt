package com.ivanna.omega.ui.theme

import androidx.compose.ui.graphics.Color

/**
 * IvannaPrimitives — CAPA 1 del sistema de diseño magistral.
 *
 * Primitivas: rampas crudas, un solo modo, SIN significado. Ningún componente
 * debe referenciar estos valores directamente: los componentes usan la capa
 * semántica ([IvannaColors]) y los tokens de componente. Si un componente
 * necesita un color nuevo, se añade aquí la primitiva y se le da un rol
 * semántico en [IvannaColors]; nunca se pega un hex en el componente.
 *
 * Base de la investigación (report.md §3, §6, §8): canvas cálido casi-negro
 * (#0e0d0d, nunca negro puro), superficies que se ACLARAN al subir
 * (950 → 900 → 850 → 800), neutros cálidos (no grises fríos), un solo
 * acento de marca (dorado) al 5–10% del viewport.
 *
 * ORO — resolución del choque marca vs. investigación (ver SISTEMA-DISENO.md
 * §CHOQUES, C-01): la directiva de marca de Esse manda; la investigación es
 * referencia de lujo. Dos dorados con roles distintos, nunca un tercero:
 *  - [GoldBrand] #D4AF37: dorado de marca. Emblema (puerquita/Ω), héroe,
 *    acción primaria. Es identidad, no decoración.
 *  - [GoldMuted] #C5A96A: dorado apagado de lujo (B&O). Micro-etiquetas,
 *    reglas finas, indicadores pequeños, texto de acento mínimo.
 *  - [GoldVivid] #FFAB00: dorado vivo de marca. SOLO estado vivo/activo y
 *    advertencia (ámbar): es el mismo hue de la familia dorada, así que no
 *    introduce un segundo color. Nunca rellenos grandes ni texto corporal.
 */
object IvannaPrimitives {

    // ── Neutros cálidos: el negro es cálido, nunca puro ─────────────────────
    val Neutral950 = Color(0xFF0E0D0D) // canvas: fondo de pantalla
    val Neutral900 = Color(0xFF161514) // superficie base
    val Neutral850 = Color(0xFF1D1D1E) // superficie elevada (tarjeta/sección)
    val Neutral800 = Color(0xFF2B2722) // superficie máxima (flotante/hero)
    val Neutral700 = Color(0xFF3A3630) // borde fuerte / pista inactiva
    val Neutral600 = Color(0xFF5A554D) // texto apagado sobre oscuro
    val Neutral500 = Color(0xFF8A8378) // texto secundario cálido
    val Neutral400 = Color(0xFFADA096) // texto secundario claro
    val Neutral300 = Color(0xFFC9C2B8) // divisor claro / texto tenue
    val Neutral200 = Color(0xFFE8E2D6) // texto casi-blanco cálido
    val Neutral100 = Color(0xFFF5F2EA) // texto primario (off-white, nunca #FFF)
    val Neutral0 = Color(0xFFFFFFFF) // reservado: solo glints especulares 1px

    // ── Dorado: la única familia de acento ─────────────────────────────────
    val GoldBrand = Color(0xFFD4AF37) // dorado de marca (emblema, héroe, primario)
    val GoldMuted = Color(0xFFC5A96A) // dorado apagado de lujo (micro, reglas)
    val GoldVivid = Color(0xFFFFAB00) // dorado vivo (activo / advertencia ámbar)
    val GoldDeep = Color(0xFF8F743D) // dorado profundo (extremo oscuro del emblema)
    val GoldHi = Color(0xFFF6E7B2) // dorado claro (brillo del emblema)
    val GoldInk = Color(0xFF1A1405) // tinta oscura sobre dorado (texto sobre acento)

    // ── Señal: significados, no decoración ────────────────────────────────
    // Cian = VIVO / telemetría / "esto está sonando ahora". Cobalto = SISTEMA
    // (ruta/daemon/estado de sistema). Esmeralda = ÉXITO. Nunca compiten con
    // el dorado como acento visual: viven en mono, valores y estados.
    val CyanLive = Color(0xFF00E5FF) // vivo / telemetría / en vivo
    val CobaltSystem = Color(0xFF1E90FF) // sistema / ruta / daemon
    val EmeraldSuccess = Color(0xFF00C853) // éxito
    val Danger = Color(0xFFFF5C4D) // peligro / error (hereda CoralWarn)

    // ── Alfas de trabajo (no son colores; se aplican sobre roles) ─────────
    const val AlphaHairline = 0.55f // borde hairline sobre fondo oscuro
    const val AlphaTrackInactive = 0.35f
    const val AlphaDisabled = 0.38f
    const val AlphaScrim = 0.60f
}
