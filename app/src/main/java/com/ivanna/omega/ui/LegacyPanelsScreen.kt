package com.ivanna.omega.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.systemBars
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.ivanna.omega.ui.theme.AuroraCyan
import com.ivanna.omega.ui.theme.ObsidianSoft
import com.ivanna.omega.ui.theme.ObsidianVoid
import com.ivanna.omega.ui.theme.TextMuted
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary

/**
 * LegacyPanelsScreen — PANELES CLÁSICOS (reorganización UI Fase 2).
 *
 * En main 98b2213 estos 7 paneles existían sin que ninguna pantalla los
 * abriera (0 llamadores): 35 controles inalcanzables, entre ellos FotoHolo
 * y Cochlear (que solo viven dentro de SpatialAudioPanel). Aquí quedan
 * integrados en la navegación (ruta `paneles_clasicos`, detrás del Modo
 * desarrollador en SYSTEM), cada uno con su aviso LEGACY y su vía canónica.
 * No se borra código: se monta lo que estaba huérfano.
 *
 * NO se monta AdaptiveEngineCard (AdaptiveControlsCard +
 * AdaptiveEngineStatusCard): necesita estado externo y duplica
 * AdaptiveEngineScreen, que sí está montada; queda legacy en el registro
 * (RouteSections.OrphanPanels) con ese motivo.
 */
@Composable
fun LegacyPanelsScreen(onBack: () -> Unit) {
    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(ObsidianVoid)
            .windowInsetsPadding(WindowInsets.systemBars)
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .background(ObsidianSoft)
                .padding(horizontal = 16.dp, vertical = 14.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            IconButton(onClick = onBack, modifier = Modifier.size(36.dp)) {
                Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Atrás", tint = AuroraCyan)
            }
            Column(Modifier.weight(1f)) {
                Text(
                    "PANELES CLÁSICOS (LEGACY)", color = AuroraCyan,
                    fontWeight = FontWeight.ExtraBold, fontSize = 13.sp, letterSpacing = 1.5.sp
                )
                Text(
                    "Paneles sin pantalla propia en main · se mantienen, no se borran",
                    color = TextMuted, fontSize = 10.sp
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
            Text(
                "Estos paneles existían en el código sin que ninguna pantalla los " +
                    "abriera. Aquí quedan a la vista, cada uno con su aviso de qué " +
                    "vía es la canónica hoy. Lo que muevas aquí llega al DSP por su " +
                    "propio camino (prefs / bridge / JNI); lo canónico para la " +
                    "cadena fusionada sigue siendo FUSIÓN.",
                color = TextSecondary, fontSize = 11.sp, lineHeight = 16.sp
            )

            LegacySectionTitle("CONTROL ESPACIAL · HRTF / RIR / SAF / UPMIXER")
            LegacyBanner("FUSIÓN · ORBE / SALA VIVA para la cadena fusionada; SOFA para SAF/RIR")
            SpatialControlPanel()

            LegacySectionTitle("AUDIO ESPACIAL · HRTF / RIR / SAF / FOTOHOLO / COCLEAR")
            LegacyBanner("FUSIÓN · ORBE / SALA VIVA para la cadena fusionada; SOFA para SAF/RIR")
            SpatialAudioPanel()

            LegacySectionTitle("Ω UNIVERSAL")
            LegacyBanner("FUSIÓN · HOLOS para el campo unificado")
            OmegaControlCard()

            LegacySectionTitle("NEURO LOOP")
            LegacyBanner("FUSIÓN · NEURO para el cerebro")
            NeuroLoopPanel()

            LegacySectionTitle("EXCITADOR ARMÓNICO")
            LegacyBanner("FUSIÓN · PULSO · Exciter (vía canónica)")
            HarmonicExciterPanel()

            LegacySectionTitle("CLASIFICADOR TINYML · FATIGA")
            LegacyBanner("Sin canónica en FUSIÓN: es un clasificador de fatiga, no un efecto")
            TinyMlClassifierPanel()

            LegacySectionTitle("OSCILOSCOPIO FFT")
            LegacyBanner("Sin canónica: es visualización, no DSP (su slider fundHz solo afina la vista)")
            FftOscilloscopePanel()
        }
    }
}

@Composable
private fun LegacySectionTitle(title: String) {
    Text(
        title, color = TextPrimary, fontWeight = FontWeight.Bold,
        fontSize = 12.sp, letterSpacing = 0.8.sp, fontFamily = FontFamily.Monospace,
        modifier = Modifier.padding(top = 8.dp)
    )
}
