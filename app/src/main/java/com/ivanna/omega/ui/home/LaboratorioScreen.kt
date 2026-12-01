package com.ivanna.omega.ui.home

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.navigation.NavHostController
import com.ivanna.omega.ui.DevMode
import com.ivanna.omega.ui.ToggleSwitch
import com.ivanna.omega.ui.theme.AuroraCyan
import com.ivanna.omega.ui.theme.MagistralGold
import com.ivanna.omega.ui.theme.ObsidianVoid
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary

/**
 * LaboratorioScreen — OCULTO PERO ENCONTRABLE, con nombre (informe §5).
 *
 * Resuelve la auditoría visual A10: 17 entradas escondidas tras 7 toques
 * secretos en la versión. Ahora la entrada es visible y nombrada en SISTEMA
 * ("LABORATORIO · DIAGNÓSTICO INTERNO") y aquí cada destino tiene su grupo
 * nombrado (Motores, OEM++, 5 Ejes, Validación, Inteligencia, Espacial,
 * Sala/HRTF, Entretenimiento). La activación del modo desarrollador es un
 * interruptor explícito arriba, no un ritual: cada destino sigue detrás de
 * DevGate en MainActivity (defensa en profundidad, sin tocar).
 *
 * PANELES CLÁSICOS (legacy): la ruta vive en feature/ui-rutas-senalizadas
 * y NO existe en esta rama; se lista como pendiente de integración SIN
 * navegar (navegar a una ruta inexistente rompería la app).
 */
@Composable
fun LaboratorioScreen(outerNav: NavHostController, onBack: () -> Unit) {
    val context = LocalContext.current
    var devEnabled by remember { mutableStateOf(DevMode.isEnabled(context)) }
    Column(
        modifier = Modifier.fillMaxSize().background(ObsidianVoid)
            .verticalScroll(rememberScrollState())
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        IconButton(onClick = onBack) {
            Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Atrás", tint = AuroraCyan)
        }
        Text("LABORATORIO", color = TextPrimary, style = MaterialTheme.typography.headlineMedium, fontWeight = FontWeight.Bold)
        Text(
            "Diagnóstico interno, no escucha diaria. Activa el modo desarrollador para abrir estos destinos; sin él, cada uno muestra su aviso.",
            color = TextSecondary, style = MaterialTheme.typography.bodyMedium
        )
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            ToggleSwitch(
                checked = devEnabled,
                onCheckedChange = {
                    DevMode.setEnabled(context, it)
                    devEnabled = it
                },
                accent = AuroraCyan
            )
            Text(
                if (devEnabled) "Modo desarrollador: ACTIVADO" else "Modo desarrollador: APAGADO",
                color = TextPrimary, style = MaterialTheme.typography.bodyMedium, modifier = Modifier.weight(1f)
            )
        }
        for ((grupo, destinos) in LAB_GROUPS) {
            Text(grupo, color = MagistralGold, style = MaterialTheme.typography.labelLarge, fontWeight = FontWeight.Bold)
            for (dest in destinos) {
                OutlinedButton(
                    onClick = { outerNav.navigate(dest.route) },
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(2.dp)) {
                        Text(dest.titulo, style = MaterialTheme.typography.titleSmall, fontWeight = FontWeight.Bold)
                        Text(dest.subtitulo, color = TextSecondary, style = MaterialTheme.typography.bodySmall)
                    }
                }
            }
        }
        Text(
            "PANELES CLÁSICOS (LEGACY) — pendiente de integración: la ruta vive en la rama feature/ui-rutas-senalizadas y aún no está en main. Cuando el coordinador de integración la fusione, aparecerá aquí con su nombre.",
            color = TextSecondary, style = MaterialTheme.typography.bodySmall
        )
    }
}
