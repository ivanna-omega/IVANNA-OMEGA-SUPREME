package com.ivanna.omega.licensing

import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale

/**
 * LICENCIAS — textos de la pantalla "Mi licencia" (v2.5.529).
 *
 * Funciones puras, sin Android ni Compose: testeables en la JVM.
 * En palabras que cualquier persona entienda, en español. La clave
 * NUNCA aparece en estos textos (solo su estado).
 */

/** Título corto del estado: válida, inválida o sin validar. */
fun licenseStateTitle(state: LicenseState): String = when (state.access) {
    LicenseAccess.VALID -> "Tu licencia está activa."
    LicenseAccess.VALID_OFFLINE -> "Tu licencia está activa (sin internet ahora mismo)."
    LicenseAccess.INVALID -> "Ese código no funciona."
    LicenseAccess.UNVALIDATED -> "Todavía no has metido ningún código."
}

/** Motivo en palabras simples cuando el servidor dijo que no. */
fun licenseInvalidReasonText(reason: LicenseInvalidReason?): String = when (reason) {
    LicenseInvalidReason.NOT_FOUND ->
        "Ese código no existe. Revisa que lo hayas copiado bien, letra por letra."
    LicenseInvalidReason.REVOKED ->
        "Ese código fue cancelado. Habla con quien te lo vendió."
    LicenseInvalidReason.EXPIRED ->
        "Ese código ya caducó."
    LicenseInvalidReason.DEVICE_LIMIT ->
        "Ese código ya está en uso en demasiados aparatos. Quítalo de uno de ellos o pide ayuda a quien te lo vendió."
    LicenseInvalidReason.BAD_REQUEST ->
        "Ese código no tiene la forma correcta. Tiene que verse así: IVANNA-XXXX-XXXX-XXXX."
    LicenseInvalidReason.UNKNOWN, null ->
        "No se pudo comprobar el código. Inténtalo de nuevo en un rato."
}

/** Plan en palabras simples. */
fun licensePlanText(plan: LicensePlan?): String = when (plan) {
    LicensePlan.LIFETIME -> "Plan: para siempre, sin caducidad."
    LicensePlan.MONTHLY -> "Plan: mensual."
    null -> "Plan: no se sabe todavía."
}

/** Caducidad en palabras simples ("Vence el 14 de diciembre de 2026."). */
fun licenseExpiryText(expiresAtMillis: Long?, plan: LicensePlan?): String {
    if (plan == LicensePlan.LIFETIME) return "No caduca nunca."
    if (expiresAtMillis == null) return "Sin fecha de caducidad conocida."
    val formatted = SimpleDateFormat("d 'de' MMMM 'de' yyyy", Locale("es", "ES"))
        .format(Date(expiresAtMillis))
    return "Vence el $formatted."
}

/** Uso en aparatos ("Usada en 1 de 3 aparatos."). */
fun licenseDevicesText(state: LicenseState): String? {
    val bound = state.devicesBound ?: return null
    val max = state.devicesMax ?: LicenseConfig.DEFAULT_DEVICES_MAX
    return "Usada en $bound de $max aparatos."
}

/**
 * Detalle completo bajo el título: plan + caducidad + aparatos, o el
 * motivo cuando es inválida, o qué falta cuando aún no se validó.
 */
fun licenseStateDetail(state: LicenseState, hasSavedKey: Boolean): String {
    return when (state.access) {
        LicenseAccess.VALID, LicenseAccess.VALID_OFFLINE -> {
            val lines = mutableListOf(licensePlanText(state.plan))
            lines += licenseExpiryText(state.expiresAtMillis, state.plan)
            licenseDevicesText(state)?.let { lines += it }
            if (state.access == LicenseAccess.VALID_OFFLINE) {
                lines += "Se comprobó sin internet, con la última comprobación guardada."
            }
            lines.joinToString("\n")
        }
        LicenseAccess.INVALID ->
            licenseInvalidReasonText(state.invalidReason)
        LicenseAccess.UNVALIDATED -> when {
            !hasSavedKey -> "Escribe tu código abajo y pulsa Activar."
            state.offline ->
                "Tu código está guardado, pero no pudimos comprobarlo porque no hay internet. " +
                    "Inténtalo cuando tengas conexión."
            else -> "Tu código está guardado y pendiente de comprobar."
        }
    }
}
