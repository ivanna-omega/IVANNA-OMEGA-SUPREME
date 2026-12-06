package com.ivanna.omega.ui

import android.content.Intent
import android.net.Uri
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.ivanna.omega.demo.DemoStatus
import com.ivanna.omega.demo.demoBannerText
import com.ivanna.omega.ui.theme.MagistralGold
import com.ivanna.omega.ui.theme.MagistralVoid
import com.ivanna.omega.ui.theme.ObsidianGlass
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary

/**
 * DEMO (v2.5.529) — aviso de horas restantes y pantalla de bloqueo.
 *
 * Solo existen en el sabor demo: OmegaApp solo las muestra cuando el
 * estado es [DemoStatus.Active] / [DemoStatus.Expired]. En el sabor
 * full nunca se ven.
 */

/** Tira fina sobre la pantalla principal: "Demo: te quedan X horas". */
@Composable
fun DemoBanner(status: DemoStatus.Active) {
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .background(ObsidianGlass)
            .padding(horizontal = 16.dp, vertical = 6.dp),
        horizontalArrangement = Arrangement.Center,
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(
            text = demoBannerText(status),
            color = MagistralGold,
            fontSize = 12.sp,
            fontWeight = FontWeight.Medium,
            textAlign = TextAlign.Center,
        )
    }
}

/**
 * Pantalla de bloqueo de demo vencida: a toda la pantalla, sin salida
 * a la app. El audio ya está apagado a este punto (MainActivity no lo
 * enciende cuando la demo venció), así que esta pantalla solo tiene
 * que no dejar pasar.
 *
 * El texto del cuerpo es EXACTO (encargo v2.5.529); el título es
 * aparte y no forma parte de ese texto.
 *
 * `onOpenLicense`: abre la pantalla "Mi licencia" sin salir del
 * bloqueo (el usuario que ya compró mete su código aquí mismo y
 * la licencia válida levanta el bloqueo sin reinstalar).
 */
@Composable
fun DemoExpiredScreen(onOpenLicense: () -> Unit = {}) {
    val context = LocalContext.current
    Column(
        modifier = Modifier
            .fillMaxSize()
            .background(MagistralVoid)
            .padding(horizontal = 24.dp, vertical = 32.dp),
        verticalArrangement = Arrangement.Center,
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Text(
            text = "Se terminó la demostración",
            color = TextPrimary,
            style = MaterialTheme.typography.headlineSmall,
            fontWeight = FontWeight.Bold,
            textAlign = TextAlign.Center,
        )
        Spacer(Modifier.height(16.dp))
        Text(
            text = "Se terminó tu demostración de IVANNA OMEGA. " +
                "Para seguir escuchando así, compra la versión completa.",
            color = TextSecondary,
            style = MaterialTheme.typography.bodyLarge,
            textAlign = TextAlign.Center,
        )
        Spacer(Modifier.height(32.dp))
        Button(
            onClick = {
                val intent = Intent(
                    Intent.ACTION_VIEW,
                    Uri.parse("https://ivanna-omega.floot.app"),
                )
                context.startActivity(intent)
            },
            colors = ButtonDefaults.buttonColors(
                containerColor = MagistralGold,
                contentColor = Color.Black,
            ),
        ) {
            Text(
                text = "Comprar la versión completa",
                fontWeight = FontWeight.Bold,
            )
        }
        Spacer(Modifier.height(16.dp))
        OutlinedButton(
            onClick = onOpenLicense,
            colors = ButtonDefaults.outlinedButtonColors(
                contentColor = MagistralGold,
            ),
        ) {
            Text(
                text = "Ya tengo mi código",
                fontWeight = FontWeight.Bold,
            )
        }
    }
}
