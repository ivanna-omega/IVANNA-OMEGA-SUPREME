package com.ivanna.omega.ui.boceto518

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.MutableState
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.ivanna.omega.dsp.DSPState
import com.ivanna.omega.ui.Slider as SafmusSlider
import com.ivanna.omega.ui.magistral517.Accent517
import com.ivanna.omega.ui.magistral517.Outline517
import com.ivanna.omega.ui.magistral517.SectionHeader517
import com.ivanna.omega.ui.magistral517.Surface517
import com.ivanna.omega.ui.theme.MagistralGold
import com.ivanna.omega.ui.theme.MagistralVoid
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary

/**
 * Eq518Screen — pestaña EQ del boceto 518.
 *
 * Las 4 bandas del EQ vivo ([DSPState]: low / mid / high / presence,
 * ±18 dB) con su curva dibujada arriba, más el volumen maestro
 * (−24..+12 dB). Cada banda responde al tacto y empuja al DSP nativo
 * con [DSPState.pushToNative] en cada cambio (el mismo camino que el
 * slider de volumen de la consola 517).
 *
 * Las etiquetas de frecuencia de la curva son POSICIONES (Graves →
 * Presencia), no centros medidos: DSPState no define frecuencias de
 * centro por banda, así que no se inventa ningún Hz.
 *
 * Presets: "Plano" (todo a 0 dB) y "Magistral" (los defaults de
 * DSPState: 2.2 / 0.8 / 1.8 / 1.6 dB, la Curva Magistral).
 */
@Composable
fun Eq518Screen(
    dsp: MutableState<DSPState>,
    modifier: Modifier = Modifier
) {
    val state = dsp.value
    fun setBand(update: DSPState.() -> DSPState) {
        dsp.value = dsp.value.update()
        dsp.value.pushToNative()
    }

    Column(
        modifier = modifier
            .fillMaxSize()
            .background(MagistralVoid)
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 16.dp, vertical = 20.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp)
    ) {
        SectionHeader517(
            kicker = "IVANNA  /  EQ",
            title = "Ecualizador",
            subtitle = "Cuatro bandas en dB, del DSP vivo. Mueve una banda y el sonido cambia en el acto.",
            accent = Accent517.gold
        )

        // ── Curva del EQ (4 bandas, ±18 dB) ──────────────────────────
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .background(Surface517, androidx.compose.foundation.shape.RoundedCornerShape(20.dp))
                .padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            val gains = listOf(state.low, state.mid, state.high, state.presence)
            Canvas(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(140.dp)
            ) {
                val w = size.width
                val h = size.height
                val xs = listOf(0.06f, 0.36f, 0.66f, 0.94f).map { it * w }
                val ys = gains.map { db -> h / 2f - (db / 18f) * (h / 2f - 8f) }
                // Línea 0 dB.
                drawLine(
                    color = Color.White.copy(alpha = 0.18f),
                    start = Offset(0f, h / 2f),
                    end = Offset(w, h / 2f),
                    strokeWidth = 1f
                )
                val path = Path().apply {
                    moveTo(xs[0], ys[0])
                    for (i in 1 until xs.size) {
                        val midX = (xs[i - 1] + xs[i]) / 2f
                        quadraticBezierTo(xs[i - 1], ys[i - 1], midX, (ys[i - 1] + ys[i]) / 2f)
                        quadraticBezierTo(xs[i], ys[i], xs[i], ys[i])
                    }
                }
                // Relleno dorado tenue bajo la curva.
                val fill = Path().apply {
                    addPath(path)
                    lineTo(xs.last(), h)
                    lineTo(xs.first(), h)
                    close()
                }
                drawPath(
                    path = fill,
                    brush = Brush.verticalGradient(
                        listOf(MagistralGold.copy(alpha = 0.22f), Color.Transparent)
                    )
                )
                drawPath(
                    path = path,
                    color = MagistralGold,
                    style = Stroke(width = 3f)
                )
                xs.zip(ys).forEach { (x, y) ->
                    drawCircle(color = MagistralGold, radius = 7f, center = Offset(x, y))
                    drawCircle(color = Color(0xFF241A05), radius = 3f, center = Offset(x, y))
                }
            }
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                Text("Graves", color = TextSecondary, style = MaterialTheme.typography.labelSmall)
                Text("Medios", color = TextSecondary, style = MaterialTheme.typography.labelSmall)
                Text("Agudos", color = TextSecondary, style = MaterialTheme.typography.labelSmall)
                Text("Presencia", color = TextSecondary, style = MaterialTheme.typography.labelSmall)
            }
        }

        // ── Bandas ────────────────────────────────────────────────────
        EqBandRow518(
            label = "Graves",
            valueDb = state.low,
            onValueChange = { v -> setBand { copy(low = v) } }
        )
        EqBandRow518(
            label = "Medios",
            valueDb = state.mid,
            onValueChange = { v -> setBand { copy(mid = v) } }
        )
        EqBandRow518(
            label = "Agudos",
            valueDb = state.high,
            onValueChange = { v -> setBand { copy(high = v) } }
        )
        EqBandRow518(
            label = "Presencia",
            valueDb = state.presence,
            onValueChange = { v -> setBand { copy(presence = v) } }
        )

        // ── Presets ───────────────────────────────────────────────────
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            OutlinedButton(
                onClick = {
                    dsp.value = dsp.value.copy(low = 0f, mid = 0f, high = 0f, presence = 0f)
                    dsp.value.pushToNative()
                },
                modifier = Modifier.weight(1f),
                colors = ButtonDefaults.outlinedButtonColors(contentColor = TextPrimary)
            ) {
                Text("Plano", fontWeight = FontWeight.SemiBold)
            }
            OutlinedButton(
                onClick = {
                    dsp.value = dsp.value.copy(low = 2.2f, mid = 0.8f, high = 1.8f, presence = 1.6f)
                    dsp.value.pushToNative()
                },
                modifier = Modifier.weight(1f),
                colors = ButtonDefaults.outlinedButtonColors(contentColor = MagistralGold)
            ) {
                Text("Magistral", fontWeight = FontWeight.SemiBold)
            }
        }

        // ── Volumen maestro ───────────────────────────────────────────
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .background(Surface517, androidx.compose.foundation.shape.RoundedCornerShape(20.dp))
                .padding(horizontal = 16.dp, vertical = 14.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text(
                    "Volumen maestro",
                    color = TextSecondary,
                    style = MaterialTheme.typography.labelMedium,
                    modifier = Modifier.weight(1f)
                )
                Text(
                    "%.1f dB".format(state.master),
                    color = Accent517.gold,
                    style = MaterialTheme.typography.labelMedium,
                    fontWeight = FontWeight.Bold
                )
            }
            SafmusSlider(
                value = state.master,
                onValueChange = { v -> setBand { copy(master = v) } },
                valueRange = -24f..12f,
                modifier = Modifier.fillMaxWidth(),
                colors = SliderDefaults.colors(
                    thumbColor = MagistralGold,
                    activeTrackColor = MagistralGold,
                    inactiveTrackColor = Outline517
                )
            )
            Text(
                "Zona recomendada: entre −12 y 0 dB el sonido está fuerte sin saturar.",
                color = TextSecondary,
                style = MaterialTheme.typography.bodySmall
            )
        }
        Spacer(Modifier.height(8.dp))
    }
}

/** Una banda del EQ: etiqueta + valor en dB + slider ±18 dB. */
@Composable
private fun EqBandRow518(
    label: String,
    valueDb: Float,
    onValueChange: (Float) -> Unit,
    modifier: Modifier = Modifier
) {
    Column(
        modifier = modifier
            .fillMaxWidth()
            .background(Surface517, androidx.compose.foundation.shape.RoundedCornerShape(20.dp))
            .padding(horizontal = 16.dp, vertical = 14.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically
        ) {
            Text(
                label,
                color = TextPrimary,
                style = MaterialTheme.typography.titleSmall,
                fontWeight = FontWeight.SemiBold,
                modifier = Modifier.weight(1f)
            )
            Text(
                "%+.1f dB".format(valueDb),
                color = Accent517.gold,
                style = MaterialTheme.typography.labelMedium,
                fontWeight = FontWeight.Bold
            )
        }
        SafmusSlider(
            value = valueDb,
            onValueChange = onValueChange,
            valueRange = -18f..18f,
            modifier = Modifier.fillMaxWidth(),
            colors = SliderDefaults.colors(
                thumbColor = MagistralGold,
                activeTrackColor = MagistralGold,
                inactiveTrackColor = Outline517
            )
        )
    }
}
