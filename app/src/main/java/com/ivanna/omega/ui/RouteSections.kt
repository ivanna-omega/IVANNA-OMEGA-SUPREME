package com.ivanna.omega.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.Headphones
import androidx.compose.material.icons.filled.HelpOutline
import androidx.compose.material.icons.filled.Hub
import androidx.compose.material.icons.filled.Speaker
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.ivanna.omega.ui.theme.AmberSignal
import com.ivanna.omega.ui.theme.AuroraCyan
import com.ivanna.omega.ui.theme.ObsidianEdge
import com.ivanna.omega.ui.theme.ObsidianSoft
import com.ivanna.omega.ui.theme.PhosphorGreen
import com.ivanna.omega.ui.theme.IvannaType
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary

/**
 * RouteSections — reorganización UI Fase 2 (auditoría total, 2026-11-30).
 *
 * Dos secciones señalizadas + lo compartido, según la clasificación del mapa
 * (AUDITORIA-UI.md §A): AUDÍFONOS (HRTF/FotoHolo/head-tracking binaural),
 * SISTEMAS 2.0 EN ADELANTE (XTC, SALA VIVA, sub/crossover, sweet spot,
 * corrección de sala) y COMPARTIDO (cadena fusionada, P8, telemetría).
 * Cada control lleva su sección y su etiqueta en palabras llanas: PARA QUÉ,
 * CUÁNDO y QUÉ NIVEL es recomendable. Nivel SIN DEFINIR = el código no fija
 * un nivel recomendable: se muestra "Nivel: por definir", nunca se inventa.
 *
 * Investigación aplicada (best-mobile-ui-deep-research, 2026-12-01):
 * - Principio 8 (la tipografía hace la jerarquía, el color hace el
 *   significado): la etiqueta se lee en MicroLabel 11sp con peso (negrita
 *   solo en la línea de Nivel); el color significa: verde = nivel definido,
 *   ámbar = por definir. Nada en texto susurrado.
 * - §5 (revelación progresiva con etiquetas NOMBRADAS): el chip nombra la
 *   sección (AUDÍFONOS / SISTEMAS 2.0+ / COMPARTIDO), nunca un chevron
 *   desnudo. Cada control se explica solo (Para qué / Cuándo / Nivel),
 *   ayuda justo a tiempo en línea, sin niveles nuevos de navegación.
 *
 * FIX DE CONTRASTE (auditoría visual 2026-11-30): el patrón original usaba
 * texto 9sp en el gris apagado legacy (#57708F), que FALLA AA en los 3
 * fondos (4.07 / 3.73 / 2.35:1 medido aquí; exige 4.5:1). Este bloque usa
 * mínimo 11sp (MicroLabel) y solo colores que pasan AA en ObsidianVoid,
 * ObsidianSoft y ObsidianEdge: TextPrimary 19.38 / 17.77 / 11.20:1;
 * PhosphorGreen 13.84 / 12.69 / 8.00:1; AmberSignal 11.64 / 10.67 /
 * 6.73:1; AuroraCyan del chip 11.11:1 sobre su fondo. El gris apagado NO
 * se usa en ninguna etiqueta.
 */

// ── Las tres secciones ──────────────────────────────────────────────────────

enum class RouteSection(
    val title: String,
    val tag: String,
    val description: String,
    val icon: ImageVector,
) {
    AUDIFONOS(
        title = "Audífonos",
        tag = "AUDÍFONOS",
        description = "Solo con audífonos: HRTF, FotoHolo, seguimiento de cabeza y " +
            "externalización binaural. Con bocinas estos controles no hacen nada útil.",
        icon = Icons.Filled.Headphones,
    ),
    SISTEMAS_2_0(
        title = "Sistemas 2.0 en adelante",
        tag = "SISTEMAS 2.0+",
        description = "Para bocinas 2.0 en adelante (Genezi, estéreo, 2.1, 5.1): " +
            "cancelación de diafonía (XTC), SALA VIVA, corrección de sala y " +
            "corrector del altavoz. Es la escucha principal de IVANNA.",
        icon = Icons.Filled.Speaker,
    ),
    COMPARTIDO(
        title = "Compartido",
        tag = "COMPARTIDO",
        description = "Cadena fusionada (los 7 operadores), EQ, dinámica y cerebro: " +
            "suena igual con audífonos que con bocinas.",
        icon = Icons.Filled.Hub,
    ),
    SIN_CLASIFICAR(
        title = "Sin clasificar",
        tag = "SIN CLASIFICAR",
        description = "Eje experimental o control sin clasificar en el mapa: " +
            "el código no dice si es de audífonos, de bocinas o compartido.",
        icon = Icons.Filled.HelpOutline,
    ),
}

/** Cabecera de sección: icono + título + qué es, siempre visible. */
@Composable
fun RouteSectionHeader(section: RouteSection, modifier: Modifier = Modifier) {
    Column(
        modifier = modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(10.dp))
            .background(ObsidianSoft)
            .border(1.dp, AuroraCyan.copy(alpha = 0.35f), RoundedCornerShape(10.dp))
            .padding(horizontal = 14.dp, vertical = 12.dp),
        verticalArrangement = Arrangement.spacedBy(4.dp)
    ) {
        Row(
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Icon(
                section.icon, contentDescription = null,
                tint = AuroraCyan, modifier = Modifier.size(22.dp)
            )
            Text(
                section.tag, color = TextPrimary,
                style = IvannaType.BodySmall.copy(fontWeight = FontWeight.ExtraBold, letterSpacing = 1.2.sp)
            )
        }
        Text(section.description, color = TextSecondary, style = IvannaType.MicroLabel)
    }
}

/** Etiqueta de sección de un control (chip pequeño junto a la etiqueta). */
@Composable
fun SectionChip(section: RouteSection, modifier: Modifier = Modifier) {
    Box(
        modifier = modifier
            .clip(RoundedCornerShape(6.dp))
            .background(AuroraCyan.copy(alpha = 0.12f))
            .border(1.dp, AuroraCyan.copy(alpha = 0.5f), RoundedCornerShape(6.dp))
            .padding(horizontal = 6.dp, vertical = 2.dp),
        contentAlignment = Alignment.Center
    ) {
        // T2: chip mono = Telemetry (11sp mono, mínimo de la escala).
        Text(
            section.tag, color = AuroraCyan,
            style = IvannaType.Telemetry.copy(fontWeight = FontWeight.Bold)
        )
    }
}

// ── Etiqueta en palabras llanas ─────────────────────────────────────────────

/**
 * Etiqueta llana de un control: su sección + el nivel recomendable tomado
 * del mapa. `level == null` significa SIN DEFINIR (el mapa lo marca así):
 * se muestra "Nivel: por definir". El PARA QUÉ y el CUÁNDO salen de la
 * ficha [SpecInfo] (purpose / whenUse), que ya es la fuente del botón "i".
 */
data class PlainLabel(val section: RouteSection, val level: String?)

private val AUD = RouteSection.AUDIFONOS
private val DOS = RouteSection.SISTEMAS_2_0
private val COM = RouteSection.COMPARTIDO
private val SIN = RouteSection.SIN_CLASIFICAR

/**
 * Mapa control → etiqueta. Cubre los 46 controles de FUSIÓN (tabla maestra
 * §A.1) + los 4 controles nuevos del §C.1 (omniAmount, diffuse, roomCorrDb,
 * upmixImmersivity dinámica) + el selector de sala firma (slot JNI 62).
 * Niveles literales del mapa; donde el mapa dice SIN DEFINIR, level es null
 * y NO se inventa nada.
 */
fun plainLabelFor(spec: SpecInfo): PlainLabel? = with(FusedControlSpecs) {
    when (spec) {
        orbeAmount -> PlainLabel(COM, "1.0 (referencia)")
        orbeAzimuth -> PlainLabel(AUD, "0° (centrado)")
        orbeDistance -> PlainLabel(COM, "0.35 m (referencia); el código trae 1.0 m por defecto")
        orbeWidth -> PlainLabel(COM, "1.0 (neutro)")
        outputMode -> PlainLabel(COM, "Bocinas·Genezi con el Genezi; Audífonos con audífonos")
        orbeWfs -> PlainLabel(DOS, "0 (apagado), salvo arreglo WFS")
        orbeHrtfWet -> PlainLabel(AUD, "1.0; con bocinas no hace nada útil")
        orbeHeadTracking -> PlainLabel(AUD, "OFF por defecto; ON solo con la cabeza medida")
        orbeXtc -> PlainLabel(DOS, "ON en bocinas, OFF en audífonos")
        orbeUpmix -> PlainLabel(COM, "OFF por defecto")
        orbeUpmixImmersivity -> PlainLabel(COM, null) // SIN DEFINIR (§A.1 #11)
        orbeParallax -> PlainLabel(AUD, "1.0")
        orbeMeasureHead -> PlainLabel(AUD, "Una sola medida; sin medir, KEMAR 0.0875 m")
        holosAmount -> PlainLabel(COM, "0.5 (referencia); el código trae 1.0 por defecto (ATREVIDA 502)")
        phiAmount -> PlainLabel(COM, "0.5")
        phiPreset -> PlainLabel(COM, "Sala con el Genezi, Teléfono con audífonos")
        holosPumping -> PlainLabel(COM, "0.0 (fijo por diseño)")
        holosCoherence -> PlainLabel(COM, "0.8")
        holosHarmonics -> PlainLabel(COM, "0.0012 (referencia); el código trae 0.002, el máximo validado")
        holosGamma -> PlainLabel(COM, "1.0 (neutro)")
        holosWarmth -> PlainLabel(COM, "0.5 (referencia del perfil); el código trae 0.0")
        holosDynamics -> PlainLabel(COM, "1.0")
        holosRt60 -> PlainLabel(DOS, "0.34 s")
        holosOmni -> PlainLabel(COM, "1.0 (valor por defecto)")
        holosDiffuse -> PlainLabel(COM, "0.85 (valor por defecto, ATREVIDA 502)")
        salaRoom -> PlainLabel(DOS, "0.34 s / 5.0 m / 0.22")
        salaHearing -> PlainLabel(DOS, "Plano sin medición; Harman como referencia")
        salaSignatureRoom -> PlainLabel(DOS, "Ninguna (0) por defecto; qué sala elegir no tiene recomendación en el código")
        salaRoomCorr -> PlainLabel(DOS, "0.0 dB (sin corrección); lo fija la medición")
        volterraCorrection -> PlainLabel(DOS, "1.0")
        volterraTemporal -> PlainLabel(DOS, "0.0 (la escena no debe moverse sola)")
        volterraEmf -> PlainLabel(DOS, "ON; OFF solo para diagnóstico")
        tonalCurve -> PlainLabel(COM, "Harman 2018; Plana es para medir, no para escuchar")
        tonalTrim -> PlainLabel(COM, "0.0; nunca para sonar más fuerte")
        tonalEq -> PlainLabel(COM, "0.0 dB (neutro); más allá del neutro, nivel por definir")
        tonalLoudness -> PlainLabel(COM, "ON")
        dynPunch -> PlainLabel(COM, "0.0 en Steve Miller; subir solo si la música lo pide")
        dynWidth -> PlainLabel(COM, "1.05 (referencia); 1.0 neutro")
        dynSafety -> PlainLabel(COM, "1.0 (nunca apagar)")
        dynComp -> PlainLabel(COM, "−16 dB / 2.0:1 (referencia); el código trae −12 dB por defecto")
        dynExciter -> PlainLabel(COM, "0.48 (referencia); el código trae 0.0")
        dynVoice -> PlainLabel(COM, "0.0 en música")
        dynUpmixImmersivity -> PlainLabel(COM, null) // SIN DEFINIR (§C.1)
        brainMode -> PlainLabel(COM, "AUTO")
        brainAdaptation -> PlainLabel(COM, "0.5 (referencia); el código trae 1.0; en MANUAL se fuerza a 0")
        // ── Re-señalización A.2 (CONTROL) ──
        systemCapture -> PlainLabel(COM, "OFF si no se usa")
        masterVolume -> PlainLabel(COM, "0 dB (neutro)")
        captureMix -> PlainLabel(COM, "0.60 (valor vivo); la propia spec prohíbe pasar de 0.50 (contradicción del mapa, §B.5.5)")
        salaCorrection -> PlainLabel(DOS, "ON con medición; OFF sin medición")
        auxField -> PlainLabel(DOS, "OFF si no se usa AUX")
        organismMaster -> PlainLabel(COM, null) // SIN DEFINIR (§A.2): sin nivel recomendable en el código
        // ── Re-señalización A.4 (MOTOR ADAPTATIVO) ──
        // Todas SIN DEFINIR (§A.4): sin valor de referencia en esta pantalla.
        adaptVoice -> PlainLabel(COM, null) // SIN DEFINIR (§A.4): sin nivel recomendable en el código
        adaptMode -> PlainLabel(COM, null) // SIN DEFINIR (§A.4): sin modo recomendado en el código
        adaptIntensity -> PlainLabel(COM, null) // SIN DEFINIR (§A.4): sin referencia en el código
        adaptManual -> PlainLabel(COM, null) // SIN DEFINIR (§A.4): sin estado recomendado en el código
        adaptThreshold -> PlainLabel(COM, null) // SIN DEFINIR (§A.4): sin valor de referencia en esta pantalla
        adaptRatio -> PlainLabel(COM, null) // SIN DEFINIR (§A.4): sin valor de referencia en esta pantalla
        adaptAttack -> PlainLabel(COM, null) // SIN DEFINIR (§A.4): sin valor de referencia en esta pantalla
        adaptRelease -> PlainLabel(COM, null) // SIN DEFINIR (§A.4): sin valor de referencia en esta pantalla
        adaptEqBass -> PlainLabel(COM, null) // SIN DEFINIR (§A.4): sin valor de referencia en esta pantalla
        adaptEqMid -> PlainLabel(COM, null) // SIN DEFINIR (§A.4): sin valor de referencia en esta pantalla
        adaptEqTreble -> PlainLabel(COM, null) // SIN DEFINIR (§A.4): sin valor de referencia en esta pantalla
        adaptExciter -> PlainLabel(COM, null) // SIN DEFINIR (§A.4): sin valor de referencia en esta pantalla
        adaptWidth -> PlainLabel(COM, null) // SIN DEFINIR (§A.4): sin valor de referencia en esta pantalla
        adaptMaster -> PlainLabel(COM, null) // SIN DEFINIR (§A.4): sin valor de referencia en esta pantalla

        // ── Re-señalización A.5 (5 EJES) ──
        // Todas SIN DEFINIR (§A.5): ejes experimentales sin nivel recomendable.
        axis1Lattice -> PlainLabel(SIN, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis1BlDrive -> PlainLabel(DOS, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis1Lambda -> PlainLabel(SIN, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis1Chirp -> PlainLabel(SIN, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis2Cvnn -> PlainLabel(SIN, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis2Gain -> PlainLabel(SIN, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis2Imd -> PlainLabel(DOS, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis2Tape -> PlainLabel(SIN, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis3Snn -> PlainLabel(COM, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis3Immersivity -> PlainLabel(AUD, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis3Threshold -> PlainLabel(SIN, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis3Sched -> PlainLabel(SIN, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis4Pinna -> PlainLabel(AUD, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis4Wet -> PlainLabel(AUD, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis4Concha -> PlainLabel(AUD, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis4Helix -> PlainLabel(AUD, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis4Width -> PlainLabel(AUD, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis5Farrow -> PlainLabel(AUD, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis5Mso -> PlainLabel(AUD, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código
        axis5Ebpf -> PlainLabel(SIN, null) // SIN DEFINIR (§A.5): sin nivel recomendable en el código

        // ── Re-señalización A.6 (FÍSICA NUEVA) ──
        // Todas SIN DEFINIR (§A.6): defaults aproximados, no medidos.
        npMaster -> PlainLabel(COM, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        npMasterMix -> PlainLabel(COM, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        npLgn -> PlainLabel(AUD, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        npBright -> PlainLabel(AUD, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        npTorso -> PlainLabel(AUD, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        npAzimuth -> PlainLabel(AUD, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        npElevation -> PlainLabel(AUD, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        npBoost -> PlainLabel(COM, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        npAir -> PlainLabel(COM, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        npHeadRadius -> PlainLabel(AUD, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        npHarman -> PlainLabel(COM, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        npXtc -> PlainLabel(DOS, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        npSigmaDist -> PlainLabel(COM, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        npSpl -> PlainLabel(COM, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        npVolterra -> PlainLabel(DOS, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        npFreeEnergy -> PlainLabel(COM, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        v3StageSwitch -> PlainLabel(DOS, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        v3StageFreq -> PlainLabel(DOS, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        v3StageQ -> PlainLabel(DOS, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        v3StageGain -> PlainLabel(DOS, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        v3TailMix -> PlainLabel(DOS, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        v3H3Mix -> PlainLabel(DOS, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código
        v3RirSelector -> PlainLabel(DOS, null) // SIN DEFINIR (§A.6): sin nivel recomendable en el código

        // ── Re-señalización A.7 (SOFA/AF/RIR/SAF) ──
        // Todas SIN DEFINIR (§A.7).
        sofaHrtfMix -> PlainLabel(AUD, null) // SIN DEFINIR (§A.7): sin nivel recomendable en el código
        rirToggle -> PlainLabel(DOS, null) // SIN DEFINIR (§A.7): sin nivel recomendable en el código
        rirRoomSize -> PlainLabel(DOS, null) // SIN DEFINIR (§A.7): sin nivel recomendable en el código
        rirWet -> PlainLabel(DOS, null) // SIN DEFINIR (§A.7): sin nivel recomendable en el código
        safToggle -> PlainLabel(COM, null) // SIN DEFINIR (§A.7): sin nivel recomendable en el código
        safQ -> PlainLabel(COM, null) // SIN DEFINIR (§A.7): sin nivel recomendable en el código
        hybridToggle -> PlainLabel(COM, null) // SIN DEFINIR (§A.7): sin nivel recomendable en el código
        hybridBinaural -> PlainLabel(AUD, null) // SIN DEFINIR (§A.7): sin nivel recomendable en el código
        hybridAzimuth -> PlainLabel(AUD, null) // SIN DEFINIR (§A.7): sin nivel recomendable en el código
        hybridElevation -> PlainLabel(AUD, null) // SIN DEFINIR (§A.7): sin nivel recomendable en el código
        hybridRoomSize -> PlainLabel(DOS, null) // SIN DEFINIR (§A.7): sin nivel recomendable en el código
        hybridRoomWet -> PlainLabel(DOS, null) // SIN DEFINIR (§A.7): sin nivel recomendable en el código

        // ── Re-señalización A.8 (WFS) ──
        // Todas SIN DEFINIR (§A.8): la posición es la medida real, no un valor fijo.
        wfsX -> PlainLabel(DOS, null) // SIN DEFINIR (§A.8): sin nivel recomendable en el código
        wfsY -> PlainLabel(DOS, null) // SIN DEFINIR (§A.8): sin nivel recomendable en el código
        wfsZ -> PlainLabel(DOS, null) // SIN DEFINIR (§A.8): sin nivel recomendable en el código
        wfsYaw -> PlainLabel(DOS, null) // SIN DEFINIR (§A.8): sin nivel recomendable en el código
        wfs4dOn -> PlainLabel(DOS, null) // SIN DEFINIR (§A.8): sin nivel recomendable en el código
        wfs4dDepth -> PlainLabel(DOS, null) // SIN DEFINIR (§A.8): sin nivel recomendable en el código
        wfs4dLead -> PlainLabel(DOS, null) // SIN DEFINIR (§A.8): sin nivel recomendable en el código
        wfs4dArc -> PlainLabel(DOS, null) // SIN DEFINIR (§A.8): sin nivel recomendable en el código
        wfs4dArcDepth -> PlainLabel(DOS, null) // SIN DEFINIR (§A.8): sin nivel recomendable en el código

        // ── Re-señalización A.9 (MI SALA / MI EQUIPO) ──
        isoNael -> PlainLabel(COM, "ON")
        isoListenPhon -> PlainLabel(COM, null) // SIN DEFINIR (§A.9): sin nivel recomendable en el código
        isoRefPhon -> PlainLabel(COM, null) // SIN DEFINIR (§A.9): sin nivel recomendable en el código
        spkLineOut -> PlainLabel(DOS, "ON con Genezi, OFF con audífonos")
        spkMode -> PlainLabel(DOS, "Estéreo (2.0)")
        spkSatellites -> PlainLabel(DOS, null) // SIN DEFINIR (§A.9): sin nivel recomendable en el código
        spkSubwoofer -> PlainLabel(DOS, "ON con el Genezi")
        genezyProfile -> PlainLabel(DOS, "ON con Genezi")
        genezyLateral -> PlainLabel(DOS, "ON (default true)")
        hiresReinject -> PlainLabel(COM, null) // SIN DEFINIR (§A.9): sin nivel recomendable en el código
        hiresRateDepth -> PlainLabel(COM, null) // SIN DEFINIR (§A.9): sin nivel recomendable en el código

        // ── Re-señalización A.10 (MÚSICA/INTELIGENCIA/4D/CONSERVACIÓN) ──
        miScene -> PlainLabel(COM, null) // SIN DEFINIR (§A.10): sin nivel recomendable en el código
        miStyle -> PlainLabel(COM, "AUTO (−1)")
        miDereverb -> PlainLabel(DOS, null) // SIN DEFINIR (§A.10): sin nivel recomendable en el código
        miEarlyRefl -> PlainLabel(DOS, null) // SIN DEFINIR (§A.10): sin nivel recomendable en el código
        miShaper -> PlainLabel(COM, null) // SIN DEFINIR (§A.10): sin nivel recomendable en el código
        miWfsCouple -> PlainLabel(DOS, null) // SIN DEFINIR (§A.10): sin nivel recomendable en el código
        miWarmth -> PlainLabel(COM, null) // SIN DEFINIR (§A.10): sin nivel recomendable en el código
        miCeilingGain -> PlainLabel(COM, null) // SIN DEFINIR (§A.10): sin nivel recomendable en el código
        miCeilingWet -> PlainLabel(COM, null) // SIN DEFINIR (§A.10): sin nivel recomendable en el código
        fdHaptics -> PlainLabel(SIN, null) // SIN DEFINIR (§A.10): sin nivel recomendable en el código
        fdHapticScale -> PlainLabel(SIN, null) // SIN DEFINIR (§A.10): sin nivel recomendable en el código
        fdCrosstalk -> PlainLabel(DOS, null) // SIN DEFINIR (§A.10): sin nivel recomendable en el código
        fdLatency -> PlainLabel(COM, null) // SIN DEFINIR (§A.10): sin nivel recomendable en el código
        fdDosimeter -> PlainLabel(SIN, null) // SIN DEFINIR (§A.10): sin nivel recomendable en el código
        consvOn -> PlainLabel(COM, "OFF (0.0) por defecto")

        // ── Etiquetas A.2-A.13 (ui-magistral, nombres del audit) ──────────
        // Fichas del audit cuyos nombres no están en la re-señalización de
        // main. plainLabelFor cubre AMBOS nombres porque FusedControlSpecs
        // define ambas fichas (fusión del rebase sobre main 5a34d3f).
        adaptiveMode -> PlainLabel(COM, null) // SIN DEFINIR (§A.4)
        adaptiveVoiceProtection -> PlainLabel(COM, null) // SIN DEFINIR (§A.4, §A.13)
        adaptiveIntensity -> PlainLabel(COM, null) // SIN DEFINIR (§A.4)
        adaptiveManual -> PlainLabel(COM, null) // SIN DEFINIR (§A.4)
        adaptiveComp -> PlainLabel(COM, null) // SIN DEFINIR (§A.4)
        adaptiveAttackRelease -> PlainLabel(COM, null) // SIN DEFINIR (§A.4)
        adaptiveMasterGain -> PlainLabel(COM, null) // SIN DEFINIR (§A.4)
        adaptiveCardSpatial -> PlainLabel(COM, null) // SIN DEFINIR (§A.4, tarjeta huérfana)
        adaptiveExciter -> PlainLabel(COM, null) // SIN DEFINIR (§A.4)
        adaptiveWidth -> PlainLabel(COM, null) // SIN DEFINIR (§A.4)
        axis1WarpedLattice -> PlainLabel(COM, null) // SIN DEFINIR (§A.5)
        axis1MicroChirp -> PlainLabel(COM, null) // SIN DEFINIR (§A.5)
        axis2Transharmonic -> PlainLabel(COM, null) // SIN DEFINIR (§A.5)
        axis2CoherentGain -> PlainLabel(COM, null) // SIN DEFINIR (§A.5)
        axis2ImdCancel -> PlainLabel(DOS, null) // SIN DEFINIR (§A.5)
        axis2TapeHysteresis -> PlainLabel(COM, null) // SIN DEFINIR (§A.5)
        axis3SnnHoa -> PlainLabel(COM, null) // SIN DEFINIR (§A.5)
        axis3HoaImmersivity -> PlainLabel(AUD, null) // SIN DEFINIR (§A.5)
        axis3Vth -> PlainLabel(COM, null) // SIN DEFINIR (§A.5)
        axis3SchedFifo -> PlainLabel(COM, null) // SIN DEFINIR (§A.5)
        axis4PinnaManifold -> PlainLabel(AUD, null) // SIN DEFINIR (§A.5)
        axis4WetDry -> PlainLabel(AUD, null) // SIN DEFINIR (§A.5)
        axis4Z0 -> PlainLabel(AUD, null) // SIN DEFINIR (§A.5)
        axis4Z1 -> PlainLabel(AUD, null) // SIN DEFINIR (§A.5)
        axis4Z2 -> PlainLabel(AUD, null) // SIN DEFINIR (§A.5)
        axis5FarrowMso -> PlainLabel(AUD, null) // SIN DEFINIR (§A.5)
        axis5ItdNs -> PlainLabel(AUD, null) // SIN DEFINIR (§A.5)
        axis5EbpfBypass -> PlainLabel(COM, null) // SIN DEFINIR (§A.5)
        npLgnPinna -> PlainLabel(AUD, null) // SIN DEFINIR (§A.6)
        npBrightSpot -> PlainLabel(AUD, null) // SIN DEFINIR (§A.6)
        npTorsoEcho -> PlainLabel(AUD, null) // SIN DEFINIR (§A.6)
        npBoostCap -> PlainLabel(COM, null) // SIN DEFINIR (§A.6)
        npAirComp -> PlainLabel(COM, null) // SIN DEFINIR (§A.6)
        npHarmanSig -> PlainLabel(COM, null) // SIN DEFINIR (§A.6)
        npXtcPrecomp -> PlainLabel(DOS, null) // SIN DEFINIR (§A.6)
        npDistanceScale -> PlainLabel(COM, null) // SIN DEFINIR (§A.6)
        npSplEstimate -> PlainLabel(COM, null) // SIN DEFINIR (§A.6)
        npGeneziH2 -> PlainLabel(DOS, null) // SIN DEFINIR (§A.6)
        npLoopF -> PlainLabel(COM, null) // SIN DEFINIR (§A.6)
        sofaRoomToggle -> PlainLabel(DOS, null) // SIN DEFINIR (§A.7)
        sofaRoomSize -> PlainLabel(DOS, null) // SIN DEFINIR (§A.7)
        sofaRoomWet -> PlainLabel(DOS, null) // SIN DEFINIR (§A.7)
        safActive -> PlainLabel(COM, null) // SIN DEFINIR (§A.7)
        hybridActive -> PlainLabel(COM, null) // SIN DEFINIR (§A.7)
        fourDEnabled -> PlainLabel(DOS, null) // SIN DEFINIR (§A.8, §A.10)
        fourDDepth -> PlainLabel(DOS, null) // SIN DEFINIR (§A.8, §A.10)
        fourDLead -> PlainLabel(DOS, null) // SIN DEFINIR (§A.8, §A.10)
        fourDArc -> PlainLabel(DOS, null) // SIN DEFINIR (§A.8, §A.10)
        fourDArcDepth -> PlainLabel(DOS, null) // SIN DEFINIR (§A.8, §A.10)
        iso226Nael -> PlainLabel(COM, "ON")
        iso226Phon -> PlainLabel(COM, null) // SIN DEFINIR (§A.9)
        speakerDac -> PlainLabel(DOS, "ON con el Genezi, OFF con audífonos")
        speakerMode -> PlainLabel(DOS, "Estéreo (2.0) para el Genezi")
        speakerSatellites -> PlainLabel(DOS, null) // SIN DEFINIR (§A.9)
        speakerSub -> PlainLabel(DOS, "ON con el Genezi")
        geneziProfile -> PlainLabel(DOS, "ON con el Genezi")
        geneziLateral -> PlainLabel(DOS, "ON (viene activado por defecto)")
        hiresFormat -> PlainLabel(COM, null) // SIN DEFINIR (§A.9)
        miPhysicalEr -> PlainLabel(DOS, null) // SIN DEFINIR (§A.10)
        miInvGainMax -> PlainLabel(COM, null) // SIN DEFINIR (§A.10)
        miProjWetMax -> PlainLabel(COM, null) // SIN DEFINIR (§A.10)
        fourDHaptics -> PlainLabel(COM, null) // SIN DEFINIR (§A.10)
        fourDHapticScale -> PlainLabel(COM, null) // SIN DEFINIR (§A.10)
        fourDCrosstalk -> PlainLabel(DOS, null) // SIN DEFINIR (§A.10)
        fourDOutputLatency -> PlainLabel(COM, null) // SIN DEFINIR (§A.10)
        fourDDosimeter -> PlainLabel(COM, null) // SIN DEFINIR (§A.10)
        consvEnabled -> PlainLabel(COM, "OFF (0.0, apagado por defecto)")
        consvAmount -> PlainLabel(COM, "0.0 (apagado por defecto)")
        consvEnergyCap -> PlainLabel(COM, "1.0 (sin techo)")
        consvPhaseCoherence -> PlainLabel(COM, "0.5")
        consvInertia -> PlainLabel(COM, "0.82")

        // ── Re-señalización A.11 (FOTOHOLO/COCLEAR/PINNA/CABEZA) ──
        fotoholoEnabled -> PlainLabel(AUD, null) // SIN DEFINIR (§A.11): sin nivel recomendable en el código
        fotoholoIntensity -> PlainLabel(AUD, null) // SIN DEFINIR (§A.11): sin nivel recomendable en el código
        fotoholoBypass -> PlainLabel(AUD, "OFF")
        fotoholoScene -> PlainLabel(AUD, null) // SIN DEFINIR (§A.11): sin nivel recomendable en el código
        cochlearEnabled -> PlainLabel(AUD, null) // SIN DEFINIR (§A.11): sin nivel recomendable en el código
        cochlearIntensity -> PlainLabel(AUD, null) // SIN DEFINIR (§A.11): sin nivel recomendable en el código
        pinnaMetrics -> PlainLabel(AUD, null) // SIN DEFINIR (§A.11): sin nivel recomendable en el código
        phase7Eq -> PlainLabel(SIN, null) // SIN DEFINIR (§A.11): sin nivel recomendable en el código

        // ── Re-señalización A.12 (OEM++) ──
        oemRoomWet -> PlainLabel(DOS, null) // SIN DEFINIR (§A.12): sin nivel recomendable en el código
        oemRoomSize -> PlainLabel(DOS, null) // SIN DEFINIR (§A.12): sin nivel recomendable en el código
        oemDiffuse -> PlainLabel(COM, null) // SIN DEFINIR (§A.12): sin nivel recomendable en el código
        oemWidth -> PlainLabel(COM, null) // SIN DEFINIR (§A.12): sin nivel recomendable en el código
        oemAngle -> PlainLabel(AUD, "0°")
        oemHrtf -> PlainLabel(AUD, null) // SIN DEFINIR (§A.12): sin nivel recomendable en el código
        oemAdapt -> PlainLabel(COM, null) // SIN DEFINIR (§A.12): sin nivel recomendable en el código
        oemAux -> PlainLabel(DOS, null) // SIN DEFINIR (§A.12): sin nivel recomendable en el código

        // ── Re-señalización A.13 (MISCELÁNEA) ──
        abxScores -> PlainLabel(COM, null) // SIN DEFINIR (§A.13): sin nivel recomendable en el código
        cmaStepSize -> PlainLabel(SIN, "0.10")
        fftFundHz -> PlainLabel(SIN, null) // SIN DEFINIR (§A.13): sin nivel recomendable en el código
        mlFatigue -> PlainLabel(COM, null) // SIN DEFINIR (§A.13): sin nivel recomendable en el código
        cogAggressiveness -> PlainLabel(COM, null) // SIN DEFINIR (§A.13): sin nivel recomendable en el código
        asstOmniRoute -> PlainLabel(COM, null) // SIN DEFINIR (§A.13): sin nivel recomendable en el código
        labAutoMeasure -> PlainLabel(SIN, null) // SIN DEFINIR (§A.13): sin nivel recomendable en el código
        navVoiceProtection -> PlainLabel(COM, null) // SIN DEFINIR (§A.13): sin nivel recomendable en el código
        routeSelector -> PlainLabel(COM, "AUTO")
        profileSelector -> PlainLabel(COM, "Perfil de la banda que se escucha")
        else -> null
    }
}

/**
 * Bloque de etiqueta llana bajo un control: chip de sección (nombrada) +
 * PARA QUÉ + CUÁNDO + NIVEL. Sin spec mapeada no muestra nada (no inventa).
 *
 * FIX DE CONTRASTE: mínimo 11sp (MicroLabel) en todo el bloque y solo
 * colores que pasan AA 4.5:1 en los tres fondos (TextPrimary,
 * PhosphorGreen, AmberSignal, AuroraCyan del chip). El gris apagado NO se
 * usa aquí. La jerarquía la hace la tipografía (negrita solo en la línea
 * de Nivel); el color hace el significado (verde = nivel definido, ámbar
 * = por definir).
 */
@Composable
fun PlainLabelBlock(spec: SpecInfo?, modifier: Modifier = Modifier) {
    val plain = spec?.let { plainLabelFor(it) } ?: return
    val s = spec
    Column(
        modifier = modifier.fillMaxWidth().padding(top = 4.dp),
        verticalArrangement = Arrangement.spacedBy(2.dp)
    ) {
        SectionChip(plain.section)
        Text("Para qué: ${s.purpose}", color = TextPrimary, style = IvannaType.MicroLabel)
        Text("Cuándo: ${s.whenUse}", color = TextPrimary, style = IvannaType.MicroLabel)
        Text(
            if (plain.level != null) "Nivel recomendado: ${plain.level}"
            else "Nivel: por definir",
            color = if (plain.level != null) PhosphorGreen else AmberSignal,
            style = IvannaType.MicroLabel.copy(fontWeight = FontWeight.Bold)
        )
    }
}

// ── Legacy: un solo control por efecto ──────────────────────────────────────

/** Aviso visible sobre una vía duplicada: dice cuál es la canónica. */
@Composable
fun LegacyBanner(canonical: String, modifier: Modifier = Modifier) {
    Column(
        modifier = modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(8.dp))
            .background(AmberSignal.copy(alpha = 0.10f))
            .border(1.dp, AmberSignal.copy(alpha = 0.5f), RoundedCornerShape(8.dp))
            .padding(horizontal = 12.dp, vertical = 8.dp),
        verticalArrangement = Arrangement.spacedBy(2.dp)
    ) {
        Text(
            "LEGACY — VÍA DUPLICADA", color = AmberSignal,
            style = IvannaType.MicroLabel.copy(fontWeight = FontWeight.ExtraBold, letterSpacing = 0.8.sp)
        )
        Text(
            "La vía canónica es: $canonical. Estos controles se mantienen por " +
                "compatibilidad y no se borran, pero lo que muevas aquí tiene su " +
                "control canónico en otro sitio.",
            color = TextSecondary, style = IvannaType.MicroLabel
        )
    }
}

/** Qué significa cada veredicto de duplicado. */
enum class DuplicateVerdict { LEGACY, VIA_ALTERNATIVA, CONVIVENCIA, SIN_CONFIRMAR }

/**
 * Un grupo duplicado del mapa (§B.2): qué efecto, cuál es la vía canónica y
 * cuáles quedan legacy. LEGACY = duplicado exacto (no usar); VÍA ALTERNATIVA
 * = otro motor que hace lo mismo por otro camino (se usa, no es el canónico);
 * CONVIVENCIA = parámetro distinto que actúa sobre el mismo efecto;
 * SIN_CONFIRMAR = el mapa no confirma que sea el mismo parámetro.
 */
data class DuplicateGroup(
    val effect: String,
    val canonical: String,
    val legacy: List<String>,
    val verdict: DuplicateVerdict,
)

object LegacyControls {
    val groups: List<DuplicateGroup> = listOf(
        DuplicateGroup(
            "EQ Graves / Medios / Agudos (±18 dB)",
            "FUSIÓN · ARMONÍA (FusedOperatorsScreen)",
            listOf("CONTROL · DSP CORE (IvannaControlPanel)", "Motor adaptativo (AdaptiveEngineScreen)"),
            DuplicateVerdict.LEGACY,
        ),
        DuplicateGroup(
            "Exciter",
            "FUSIÓN · PULSO · Exciter (FusedOperatorsScreen)",
            listOf(
                "CONTROL · EXCITER (IvannaControlPanel)",
                "Motor adaptativo · Exciter (AdaptiveEngineScreen)",
                "HarmonicExciterPanel (Paneles clásicos)",
            ),
            DuplicateVerdict.LEGACY,
        ),
        DuplicateGroup(
            "Compresor (umbral / ratio)",
            "FUSIÓN · PULSO · Umbral / Ratio (FusedOperatorsScreen)",
            listOf("CONTROL · THRESHOLD / RATIO (IvannaControlPanel)", "Motor adaptativo (AdaptiveEngineScreen)"),
            DuplicateVerdict.LEGACY,
        ),
        DuplicateGroup(
            "Ancho estéreo",
            "FUSIÓN · ORBE Ancho + PULSO Ancho M/S (FusedOperatorsScreen)",
            listOf(
                "CONTROL · STEREO WIDTH (IvannaControlPanel)",
                "Motor adaptativo · Ancho (AdaptiveEngineScreen)",
                "OEM · Anchura espacial (OemSpatialScreen)",
                "FotoHolo · Intensidad, modula el ancho (Paneles clásicos)",
            ),
            DuplicateVerdict.LEGACY,
        ),
        DuplicateGroup(
            "ORBE / HOLOS / Φ / Volterra (amount)",
            "FUSIÓN · 7 operadores (FusedOperatorsScreen)",
            listOf("Escucha Magistral · 4 Maestros (MagistralScreens, resumen duplicado exacto)"),
            DuplicateVerdict.LEGACY,
        ),
        DuplicateGroup(
            "RT60 / Wet RIR / tamaño de sala",
            "FUSIÓN · SALA VIVA (FusedOperatorsScreen)",
            listOf(
                "OEM · Nivel de sala / Tamaño (OemAcousticScreen)",
                "SOFA · Tamaño de sala / Mezcla Dry-Wet (SofaAfRirSafPanelScreen, motor SOFA)",
                "SpatialAudioPanel / SpatialControlPanel (Paneles clásicos)",
            ),
            DuplicateVerdict.VIA_ALTERNATIVA,
        ),
        DuplicateGroup(
            "Mezcla binaural / Wet HRTF",
            "FUSIÓN · ORBE · Wet HRTF (FusedOperatorsScreen)",
            listOf(
                "SOFA · Intensidad de mezcla HRTF (SofaAfRirSafPanelScreen, motor SOFA)",
                "SpatialAudioPanel / SpatialControlPanel (Paneles clásicos)",
            ),
            DuplicateVerdict.VIA_ALTERNATIVA,
        ),
        DuplicateGroup(
            "SAF (intensidad q)",
            "SOFA · Motor SAF Activo / q (SofaAfRirSafPanelScreen, única vía viva al SAF)",
            listOf("SpatialAudioPanel / SpatialControlPanel (Paneles clásicos)"),
            DuplicateVerdict.VIA_ALTERNATIVA,
        ),
        DuplicateGroup(
            "4D (lead / profundidad / arco)",
            "Music Intelligence · FourDPredictionPanel",
            listOf("WFS · Profundidad 4D / Antelación / Profundidad del arco (WfsCalibrationPanel)"),
            DuplicateVerdict.LEGACY,
        ),
        DuplicateGroup(
            "Loudness ISO 226",
            "FUSIÓN · ARMONÍA · Compensación de loudness (FusedOperatorsScreen)",
            listOf("Mi Sala · Iso226CalibratorPanel NAEL (herramienta de calibración por phon, otro motor nativo)"),
            DuplicateVerdict.VIA_ALTERNATIVA,
        ),
        DuplicateGroup(
            "XTC / diafonía",
            "FUSIÓN · ORBE · Cancelación de diafonía (FusedOperatorsScreen)",
            listOf(
                "Física Nueva · Pre-Compensación Diafonía Ec.7 (parámetro distinto, convive)",
                "4D · Crosstalk (solo ruta 4D, convive)",
                "OmegaControlCard · ILD precomp (Paneles clásicos)",
            ),
            DuplicateVerdict.CONVIVENCIA,
        ),
        DuplicateGroup(
            "Volterra (corrección)",
            "FUSIÓN · VOLTERRA · Corrección (FusedOperatorsScreen)",
            listOf(
                "Física Nueva · Genezi Volterra Laguerre H2 (mezcla H2 específica Genezi, convive)",
                "Escucha Magistral · VOLTERRA·Ω (resumen, ver grupo ORBE/HOLOS/Φ/Volterra)",
            ),
            DuplicateVerdict.CONVIVENCIA,
        ),
        DuplicateGroup(
            "Corrección de sala",
            "CONTROL · MEDIR SALA (medición) + FUSIÓN · SALA VIVA · 10 bandas (FusedOperatorsScreen)",
            listOf("Mi Sala · Iso226CalibratorPanel (otra corrección, por phon)"),
            DuplicateVerdict.CONVIVENCIA,
        ),
        DuplicateGroup(
            "Radio de cabeza",
            "FUSIÓN · MEDIR CABEZA → HeadMeasureScreen",
            listOf("Física Nueva · Radio Cabeza Personal (segunda vía de escritura del mismo dato)"),
            DuplicateVerdict.LEGACY,
        ),
        DuplicateGroup(
            "Ganancia master",
            "Sin canónica: CONTROL · MASTER dB y Motor adaptativo · Ganancia master " +
                "son rutas distintas y el mapa no confirma que sea el mismo parámetro",
            emptyList(),
            DuplicateVerdict.SIN_CONFIRMAR,
        ),
    )
}

// ── Paneles huérfanos (§B.1): estado tras la Fase 2 ─────────────────────────

/** Dónde quedó cada panel que en main 98b2213 tenía 0 llamadores. */
data class OrphanPanelStatus(val panel: String, val controls: Int, val status: String)

object OrphanPanels {
    // Corrección al mapa: GenezyMhcpz1Profile NO era huérfano (no existe una
    // función con ese nombre; la variante Card vive en MiEquipo y en
    // SpatialAudioPanel). Los 8 reales son estos.
    val panels: List<OrphanPanelStatus> = listOf(
        OrphanPanelStatus("SpatialControlPanel", 17, "INTEGRADO en Paneles clásicos (ruta paneles_clasicos)"),
        OrphanPanelStatus("SpatialAudioPanel", 11, "INTEGRADO en Paneles clásicos (ruta paneles_clasicos)"),
        OrphanPanelStatus("OmegaControlCard", 4, "INTEGRADO en Paneles clásicos (ruta paneles_clasicos)"),
        OrphanPanelStatus("NeuroLoopPanel", 3, "INTEGRADO en Paneles clásicos (ruta paneles_clasicos)"),
        OrphanPanelStatus("HarmonicExciterPanel", 3, "INTEGRADO en Paneles clásicos (ruta paneles_clasicos)"),
        OrphanPanelStatus("TinyMlClassifierPanel", 2, "INTEGRADO en Paneles clásicos (ruta paneles_clasicos)"),
        OrphanPanelStatus("FftOscilloscopePanel", 1, "INTEGRADO en Paneles clásicos (ruta paneles_clasicos); su slider fundHz es solo visualización"),
        OrphanPanelStatus("AdaptiveEngineCard (AdaptiveControlsCard + AdaptiveEngineStatusCard)", 3, "LEGACY sin montar: necesitan estado externo y duplican AdaptiveEngineScreen, que sí está montada"),
    )
}
