package com.ivanna.omega.ui.boceto518

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.MutableState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.ivanna.omega.audio.FusedControls
import com.ivanna.omega.audio.FusedControlsBridge
import com.ivanna.omega.core.ParameterStore
import com.ivanna.omega.dsp.DSPState
import com.ivanna.omega.neuromorphic.PiLstmBridge
import com.ivanna.omega.ui.Slider as SafmusSlider
import com.ivanna.omega.ui.magistral517.Accent517
import com.ivanna.omega.ui.magistral517.Outline517
import com.ivanna.omega.ui.magistral517.SectionHeader517
import com.ivanna.omega.ui.magistral517.Surface517
import com.ivanna.omega.ui.theme.MagistralGold
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

/**
 * Eq518Screen — EQ tonal (REORG 524).
 *
 * REORG 524 (DUP-01): esta pantalla YA NO escribe `DSPState.low/mid/
 * high/presence` ni empuja `holos_eq_*` por PF[8..11]. Era el segundo
 * escritor de la EQ de 4 bandas: cada `pushToNative()` re-emitía el
 * array PF completo y pisaba la EQ que el usuario puso en ARMONÍA (y
 * viceversa; ganaba el último push). El dueño único es **ARMONÍA**
 * (OPERADORES → `FusedControls.tonal` → keys `holosEq*`); esta pantalla
 * es su **espejo**: lee y escribe EL MISMO estado (`ParameterStore` +
 * `FusedControlsBridge.safeSetFusedControls`, debounce 120 ms, mismo
 * patrón que OPERADORES y que la consola). Un solo estado, un solo
 * puente, ningún segundo escritor. La derivación PF[8..11] → holos_eq
 * se retiró también del daemon (`perceptual_state.h`) y del servidor
 * legacy, así que ni un `pushToNative()` viejo puede pisarla.
 *
 * Los campos `DSPState.low/mid/high/presence` se conservan en el modelo
 * como LEGACY: solo alimentan la Ruta A (`g_params_ui`) y las sesiones
 * externas (`adjustLiveParams`); en Ruta B ya no mueven la EQ.
 *
 * Volumen maestro (DUP-02): el ÚNICO slider de volumen de la app vive
 * aquí (antes también en CONTROL CLÁSICO, ruta outer enterrada). Se
 * escribe en `DSPState.master` + `pushToNative()` + `PiLstmBridge`
 * (lo que hacía el de Clásico).
 *
 * Es una sección (sin scroll propio ni `fillMaxSize`): se incrusta en
 * ESCUCHA, bajo las tarjetas de operadores. Las etiquetas de frecuencia
 * de la curva son POSICIONES (Graves → Presencia), no centros medidos:
 * el tonal fusionado no define frecuencias de centro por banda, así que
 * no se inventa ningún Hz.
 *
 * Presets: "Plano" (todo a 0 dB) y "Magistral" (2.2 / 0.8 / 1.8 / 1.6 dB,
 * la Curva Magistral), ambos sobre el tonal fusionado.
 */
@Composable
fun Eq518Screen(
    dsp: MutableState<DSPState>,
    modifier: Modifier = Modifier
) {
    val context = LocalContext.current
    val appContext = context.applicationContext
    val fusedStore = remember { ParameterStore(appContext) }
    var controls by remember { mutableStateOf(fusedStore.loadFusedControls()) }
    val scope = rememberCoroutineScope()
    var pushJob by remember { mutableStateOf<Job?>(null) }
    var pushPending by remember { mutableStateOf(false) }

    fun pushSoon(next: FusedControls) {
        pushJob?.cancel()
        pushPending = true
        pushJob = scope.launch {
            delay(120L)
            FusedControlsBridge.safeSetFusedControls(next)
            fusedStore.saveFusedControls(next)
            pushPending = false
        }
    }

    fun updateTonal(next: FusedControls) {
        controls = next.clamp()
        pushSoon(controls)
    }

    // Relectura del tonal cada segundo (si no hay empuje pendiente), para
    // que el espejo no se quede con valores viejos si el usuario movió
    // las bandas en ARMONÍA (OPERADORES) o aplicó un perfil.
    LaunchedEffect(Unit) {
        while (true) {
            delay(1000L)
            if (!pushPending) {
                val fresh = fusedStore.loadFusedControls()
                if (fresh != controls) controls = fresh
            }
        }
    }

    val tonal = controls.tonal
    val state = dsp.value
    fun setMaster(v: Float) {
        dsp.value = dsp.value.copy(master = v)
        dsp.value.pushToNative()
        if (PiLstmBridge.isReady) PiLstmBridge.setMasterGain(v)
    }

    Column(
        modifier = modifier
            .fillMaxWidth()
            .padding(horizontal = 0.dp, vertical = 4.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp)
    ) {
        SectionHeader517(
            kicker = "IVANNA  /  EQ",
            title = "Ecualizador",
            subtitle = "Cuatro bandas en dB, del DSP vivo. Mueve una banda y el sonido cambia en el acto.",
            accent = Accent517.gold
        )
        Text(
            "Espejo de ARMONÍA (OPERADORES): un solo dueño, un solo estado. Lo que muevas aquí es lo mismo que mueve ARMONÍA.",
            color = TextSecondary,
            style = MaterialTheme.typography.bodySmall
        )

        // ── Curva del EQ (4 bandas, ±18 dB) ──────────────────────────
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .background(Surface517, androidx.compose.foundation.shape.RoundedCornerShape(20.dp))
                .padding(16.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            val gains = listOf(tonal.lowDb, tonal.midDb, tonal.highDb, tonal.presenceDb)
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

        // ── Bandas (espejo de ARMONÍA) ───────────────────────────────
        EqBandRow518(
            label = "Graves",
            valueDb = tonal.lowDb,
            onValueChange = { v -> updateTonal(controls.copy(tonal = tonal.copy(lowDb = v))) }
        )
        EqBandRow518(
            label = "Medios",
            valueDb = tonal.midDb,
            onValueChange = { v -> updateTonal(controls.copy(tonal = tonal.copy(midDb = v))) }
        )
        EqBandRow518(
            label = "Agudos",
            valueDb = tonal.highDb,
            onValueChange = { v -> updateTonal(controls.copy(tonal = tonal.copy(highDb = v))) }
        )
        EqBandRow518(
            label = "Presencia",
            valueDb = tonal.presenceDb,
            onValueChange = { v -> updateTonal(controls.copy(tonal = tonal.copy(presenceDb = v))) }
        )

        // ── Presets (sobre el tonal fusionado) ───────────────────────
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            OutlinedButton(
                onClick = {
                    updateTonal(controls.copy(tonal = tonal.copy(lowDb = 0f, midDb = 0f, highDb = 0f, presenceDb = 0f)))
                },
                modifier = Modifier.weight(1f),
                colors = ButtonDefaults.outlinedButtonColors(contentColor = TextPrimary)
            ) {
                Text("Plano", fontWeight = FontWeight.SemiBold)
            }
            OutlinedButton(
                onClick = {
                    updateTonal(controls.copy(tonal = tonal.copy(lowDb = 2.2f, midDb = 0.8f, highDb = 1.8f, presenceDb = 1.6f)))
                },
                modifier = Modifier.weight(1f),
                colors = ButtonDefaults.outlinedButtonColors(contentColor = MagistralGold)
            ) {
                Text("Magistral", fontWeight = FontWeight.SemiBold)
            }
        }

        // ── Volumen maestro (DUP-02: el único de la app) ─────────────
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
                onValueChange = { v -> setMaster(v) },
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
