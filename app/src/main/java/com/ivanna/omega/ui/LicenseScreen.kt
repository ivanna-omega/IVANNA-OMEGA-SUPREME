package com.ivanna.omega.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import com.ivanna.omega.licensing.LicenseManager
import com.ivanna.omega.licensing.LicenseState
import com.ivanna.omega.licensing.licenseStateDetail
import com.ivanna.omega.licensing.licenseStateTitle
import com.ivanna.omega.ui.theme.MagistralVoid
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/**
 * LICENCIAS — pantalla "Mi licencia" (v2.5.529).
 *
 * En AMBOS sabores (demo y full), desde SISTEMA → Mi licencia.
 * Campo de texto + botón "Activar" conectado a
 * [LicenseManager.saveLicenseKey] + `refresh()`, mostrando el estado
 * en palabras simples (ver `licensing/LicenseUiText.kt`).
 *
 * Quien compra el código en demo lo activa aquí, sin reinstalar:
 * la clave queda guardada y la validación corre en ese momento. Una
 * licencia válida SÍ levanta el bloqueo de demo vencida: al activarla,
 * la app se desbloquea (la Activity se recrea y el audio arranca
 * como un arranque normal). La licencia no cambia nada del sonido:
 * hoy solo marca el acceso, como ya estaba diseñado en
 * LicenseManager (v2.5.446). Instalar la app full encima de la demo
 * lee esta misma clave guardada.
 */
@Composable
fun LicenseScreen(onBack: () -> Unit) {
    val context = LocalContext.current
    // applicationContext: el manager vive en `remember` (sobrevive a
    // giros de pantalla); guardar la Activity aquí la retendría.
    val licenseManager = remember { LicenseManager(context.applicationContext) }
    var input by remember { mutableStateOf("") }
    var state by remember { mutableStateOf<LicenseState>(licenseManager.currentState()) }
    var hasSavedKey by remember { mutableStateOf(licenseManager.hasSavedKey()) }
    var checking by remember { mutableStateOf(false) }
    var formatError by remember { mutableStateOf(false) }
    val scope = rememberCoroutineScope()

    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(MagistralVoid)
            .verticalScroll(rememberScrollState())
            .padding(horizontal = 20.dp, vertical = 24.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Text(
            text = "Mi licencia",
            color = TextPrimary,
            style = MaterialTheme.typography.headlineSmall,
            fontWeight = FontWeight.Bold,
        )
        Text(
            text = "Si compraste IVANNA OMEGA, escribe aquí tu código de licencia " +
                "para activar la versión completa.",
            color = TextSecondary,
            style = MaterialTheme.typography.bodyMedium,
        )

        Text(
            text = licenseStateTitle(state),
            color = TextPrimary,
            style = MaterialTheme.typography.bodyLarge,
            fontWeight = FontWeight.Bold,
        )
        Text(
            text = licenseStateDetail(state, hasSavedKey),
            color = TextSecondary,
            style = MaterialTheme.typography.bodyMedium,
        )

        Spacer(Modifier.height(8.dp))
        OutlinedTextField(
            value = input,
            onValueChange = { input = it; formatError = false },
            label = { Text("Código de licencia") },
            placeholder = { Text("IVANNA-XXXX-XXXX-XXXX") },
            singleLine = true,
            enabled = !checking,
            modifier = Modifier.fillMaxWidth(),
        )
        if (formatError) {
            Text(
                text = "Ese código no tiene la forma correcta. " +
                    "Tiene que verse así: IVANNA-XXXX-XXXX-XXXX.",
                color = TextSecondary,
                style = MaterialTheme.typography.bodySmall,
            )
        }

        Button(
            onClick = {
                checking = true
                formatError = false
                scope.launch(Dispatchers.IO) {
                    val saved = licenseManager.saveLicenseKey(input)
                    // refresh() es síncrono y toca la red: en IO.
                    // Si la forma era inválida, no se gasta llamada.
                    val newState = if (saved) licenseManager.refresh()
                    else licenseManager.currentState()
                    withContext(Dispatchers.Main) {
                        state = newState
                        hasSavedKey = licenseManager.hasSavedKey()
                        formatError = !saved
                        checking = false
                    }
                }
            },
            enabled = !checking && input.isNotBlank(),
            modifier = Modifier.fillMaxWidth(),
        ) {
            Text("Activar")
        }
        if (checking) {
            CircularProgressIndicator()
            Text(
                text = "Comprobando tu código…",
                color = TextSecondary,
                style = MaterialTheme.typography.bodySmall,
            )
        }

        Spacer(Modifier.height(8.dp))
        OutlinedButton(
            onClick = {
                licenseManager.clearLicenseKey()
                input = ""
                state = LicenseState.UNVALIDATED
                hasSavedKey = false
                formatError = false
            },
            enabled = !checking,
            modifier = Modifier.fillMaxWidth(),
        ) {
            Text("Borrar código")
        }
        OutlinedButton(
            onClick = onBack,
            modifier = Modifier.fillMaxWidth(),
        ) {
            Text("Volver")
        }
    }
}
