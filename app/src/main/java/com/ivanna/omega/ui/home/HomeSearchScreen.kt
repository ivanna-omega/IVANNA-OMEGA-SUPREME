package com.ivanna.omega.ui.home

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.filled.ArrowBack
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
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
import com.ivanna.omega.ui.theme.AuroraCyan
import com.ivanna.omega.ui.theme.MagistralGold
import com.ivanna.omega.ui.theme.ObsidianVoid
import com.ivanna.omega.ui.theme.TextPrimary
import com.ivanna.omega.ui.theme.TextSecondary

/**
 * HomeSearchScreen — OCULTO PERO ENCONTRABLE (informe §5/§8).
 *
 * Búsqueda persistente estilo ⌘K v1: texto + sinónimos en lenguaje llano
 * ("hazlo más ancho" → Ancho). El índice es SEARCH_INDEX en HomeNav.kt:
 * 29 entradas con su explicación y su destino, cada una citada a su
 * sección de la auditoría. Los resultados navegan por outerNav a rutas
 * reales; ningún resultado lleva a un destino que no existe.
 *
 * Honestidad: esto es coincidencia por subcadena, NO búsqueda semántica
 * (sin embeddings, sin ranking por significado). La búsqueda semántica real
 * es NUEVA FUNCIÓN. Tampoco hay filtros Focus por etapa/dispositivo en v1
 * (el índice ya distingue por destino; el filtro es trabajo posterior).
 */
@Composable
fun HomeSearchScreen(outerNav: NavHostController, onBack: () -> Unit) {
    var query by remember { mutableStateOf("") }
    val results = remember(query) { buscarControles(query) }
    Column(
        modifier = Modifier.fillMaxSize().background(ObsidianVoid).padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp)
    ) {
        IconButton(onClick = onBack) {
            Icon(Icons.AutoMirrored.Filled.ArrowBack, contentDescription = "Atrás", tint = AuroraCyan)
        }
        Text("BUSCAR", color = TextPrimary, style = MaterialTheme.typography.headlineMedium, fontWeight = FontWeight.Bold)
        Text(
            "Busca en los 413 controles con palabras llanas: «hazlo más ancho», «más graves», «medir mi sala».",
            color = TextSecondary, style = MaterialTheme.typography.bodySmall
        )
        OutlinedTextField(
            value = query,
            onValueChange = { query = it },
            label = { Text("Buscar controles…") },
            singleLine = true,
            modifier = Modifier.fillMaxWidth()
        )
        if (query.trim().length >= 2 && results.isEmpty()) {
            Text(
                "Sin resultados. Prueba «ancho», «graves», «sala», «ruta» o «bypass».",
                color = TextSecondary, style = MaterialTheme.typography.bodyMedium
            )
        }
        LazyColumn(verticalArrangement = Arrangement.spacedBy(10.dp)) {
            items(results) { entry ->
                Column(
                    modifier = Modifier.fillMaxWidth()
                        .clickable { outerNav.navigate(entry.ruta) }
                        .padding(4.dp),
                    verticalArrangement = Arrangement.spacedBy(2.dp)
                ) {
                    Text(entry.titulo, color = MagistralGold, style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.Bold)
                    Text(entry.explicacion, color = TextSecondary, style = MaterialTheme.typography.bodySmall)
                }
            }
        }
    }
}
