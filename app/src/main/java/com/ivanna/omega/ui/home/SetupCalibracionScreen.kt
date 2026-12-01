package com.ivanna.omega.ui.home

import android.content.Context
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material3.Button
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.navigation.NavHostController
import com.ivanna.omega.ui.IvannaRoute
import com.ivanna.omega.ui.theme.AuroraCyan
import com.ivanna.omega.ui.theme.MagistralGold
import com.ivanna.omega.ui.theme.ObsidianVoid
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary

/** Flag de setup hecho (mismo patrón que DevMode: SharedPreferences local). */
object SetupCalibracionPrefs {
    private const val PREFS = "ivanna_setup_calibracion"
    private const val KEY_DONE = "setup_done"

    fun isDone(context: Context): Boolean =
        runCatching {
            context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
                .getBoolean(KEY_DONE, false)
        }.getOrDefault(false)

    fun setDone(context: Context, done: Boolean) {
        runCatching {
            context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
                .edit().putBoolean(KEY_DONE, done).apply()
        }
    }
}

/**
 * SetupCalibracionScreen — SETUP en 2 etapas con progreso (informe §2/§8,
 * modelo APSIPA: calibrar una vez, luego tocar — nunca mezclado con el uso
 * diario). Wizard SOLO para setup.
 *
 * Paso 1 · TU SALIDA Y TUS MEDIDAS: qué salida, medir cabeza (pantalla
 * real HEAD_MEASURE), medir sala (flujo real en CONTROL clásico — ver
 * CHOQUE en ORGANIZACION.md: el launcher de medición vive hoy dentro de
 * ControlTabScreen y aún no tiene pantalla propia; el wizard orquesta, no
 * reimplementa).
 * Paso 2 · ESCUCHAR: elegir preset y abrir Home. Al terminar marca el
 * setup hecho; Home deja de mostrar el aviso.
 *
 * El wizard no toca DSP: solo navega a las pantallas reales y marca el flag.
 */
@Composable
fun SetupCalibracionScreen(outerNav: NavHostController, onBack: () -> Unit) {
    val context = androidx.compose.ui.platform.LocalContext.current
    var paso by remember { mutableStateOf(1) }
    Column(
        modifier = Modifier.fillMaxSize().background(ObsidianVoid).padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp)
    ) {
        IconButton(onClick = onBack) {
            Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Atrás", tint = AuroraCyan)
        }
        Text("CONFIGURAR MI SONIDO", color = TextPrimary, style = MaterialTheme.typography.headlineMedium, fontWeight = FontWeight.Bold)
        LinearProgressIndicator(progress = { paso / 2f }, modifier = Modifier.fillMaxWidth())
        Text("Paso $paso de 2", color = MagistralGold, style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.Bold)
        if (paso == 1) {
            Text("PASO 1 · TU SALIDA Y TUS MEDIDAS", color = TextPrimary, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
            Text(
                "Primero se calibra; después se escucha. La salida se elige en Home (Audífonos / Bocinas); aquí van las dos medidas que hacen real el sonido espacial.",
                color = TextSecondary, style = MaterialTheme.typography.bodyMedium
            )
            OutlinedButton(
                onClick = { outerNav.navigate(IvannaRoute.HEAD_MEASURE) },
                modifier = Modifier.fillMaxWidth()
            ) { Text("1 · MEDIR CABEZA (FOTO + TARJETA)") }
            OutlinedButton(
                onClick = { outerNav.navigate(IvannaRoute.CONTROL_CLASICO) },
                modifier = Modifier.fillMaxWidth()
            ) { Text("2 · MEDIR SALA (EN CONTROL CLÁSICO)") }
            Text(
                "La medición de sala vive hoy en CONTROL clásico (MEDIR SALA, ~35 s). Cuando Mi Sala aloje el launcher nativamente, este botón irá directo allí.",
                color = TextSecondary, style = MaterialTheme.typography.bodySmall
            )
            Button(onClick = { paso = 2 }, modifier = Modifier.fillMaxWidth()) { Text("CONTINUAR · YA MEDÍ O LO HARÉ LUEGO") }
        } else {
            Text("PASO 2 · ESCUCHAR", color = TextPrimary, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
            Text(
                "Elige un preset para tu banda y abre Home: escenario, transporte y cadena. Los ajustes finos están a un toque en FUSIÓN.",
                color = TextSecondary, style = MaterialTheme.typography.bodyMedium
            )
            OutlinedButton(
                onClick = { outerNav.navigate(IvannaRoute.PROFILES) },
                modifier = Modifier.fillMaxWidth()
            ) { Text("ELEGIR PRESET") }
            Button(
                onClick = {
                    SetupCalibracionPrefs.setDone(context, true)
                    outerNav.navigate("dashboard") {
                        popUpTo("dashboard") { inclusive = true }
                        launchSingleTop = true
                    }
                },
                modifier = Modifier.fillMaxWidth()
            ) { Text("ESCUCHAR · IR A HOME") }
            OutlinedButton(onClick = { paso = 1 }, modifier = Modifier.fillMaxWidth()) { Text("VOLVER AL PASO 1") }
        }
    }
}
