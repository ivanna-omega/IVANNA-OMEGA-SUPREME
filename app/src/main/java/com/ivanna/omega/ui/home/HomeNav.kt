package com.ivanna.omega.ui.home

import com.ivanna.omega.ui.IvannaRoute

/**
 * HomeNav — modelo de navegación de la organización UI MAGISTRAL.
 *
 * Una sola fuente de verdad (sin Compose): cada destino de la app con su
 * nivel, su grupo nombrado y sus toques desde Home. La verificación por
 * script ([verify_organizacion.py]) lee este archivo y el NavHost y exige:
 * todo destino montado está en el registro, todo destino del registro está
 * montado, ningún destino diario exige más de 2 toques desde Home, y cada
 * revelación tiene etiqueta nombrada (nunca un chevron desnudo).
 *
 * Niveles (informe §5/§8: revelación progresiva, máx 2 niveles):
 * - L1: siempre visible en Home (16 toques, ver HOME_L1_TARGETS).
 * - L2: nombrado, a un toque desde Home o desde un tab (siempre visible).
 * - OCULTO: no hay menú que lleve a él; solo búsqueda (⌘K) o preset.
 * - LAB: diagnóstico interno. Visible y nombrado en SISTEMA → Laboratorio;
 *   la entrada es un toque nombrado, no 7 toques secretos en la versión.
 *   Cada destino LAB sigue detrás de DevGate (MainActivity).
 * - SETUP: solo calibración inicial (wizard de 2 etapas), nunca uso diario.
 *
 * Toques: un cambio de tab cuenta como 1 toque; Home es el tab SONIDO.
 * Las 3 tabs (SONIDO / MÚSICA / SISTEMA) son nivel 0: siempre visibles.
 *
 * Compatibilidad con la reorg paralela (feature/ui-rutas-senalizadas):
 * - La ruta PANELES_CLASICOS y RouteSections/PlainLabelBlock viven en esa
 *   rama, NO en main. Aquí NO se define esa ruta (evita colisión con el
 *   coordinador de integración); Laboratorio la lista como pendiente de
 *   integración, sin navegar a ella.
 * - Los veredictos LEGACY de esa reorg (CONTROL DSP CORE, Motor adaptativo,
 *   WFS 4D, OEM, SOFA vía alternativa, 4 Maestros) se respetan: ningún
 *   destino legacy es L1 ni L2 diario; todos van a LAB u OCULTO.
 */
enum class NavLevel { L1, L2, OCULTO, LAB, SETUP }

data class HomeDestination(
    val route: String,
    val titulo: String,
    val subtitulo: String,
    val nivel: NavLevel,
    /** Grupo nombrado Nivel 2 al que pertenece ("" si no aplica). */
    val grupo: String,
    /** Toques desde Home (tab = 1 toque). */
    val toquesDesdeHome: Int,
)

/** Nivel 1 — los 16 toques siempre visibles en Home (corte validado por
 *  score_413.py contra el inventario real de 413 controles). */
val HOME_L1_TARGETS: List<String> = listOf(
    "transporte: play/pausa",
    "transporte: anterior",
    "transporte: siguiente",
    "volumen maestro",
    "bypass maestro (TODO NEUTRO)",
    "selector de presets",
    "selector de salida (Audífonos/Bocinas)",
    "macro: Ancho",
    "macro: Calidez",
    "macro: Graves",
    "macro: Claridad (Presencia)",
    "escenario espacial",
    "tira Signal Path (7 etapas)",
    "búsqueda",
    "captura del sistema",
    "selector de ruta (AUTO/A/B)",
)

/**
 * Macro-diales de Home. V1 = un dial por parámetro DSP REAL (no hay ningún
 * dial multi-parámetro: el mapeo macro → muchos parámetros es NUEVA FUNCIÓN,
 * ver ORGANIZACION.md §7). Cada dial documenta su campo exacto.
 * Profundidad (Depth) NO tiene parámetro DSP: no existe dial que la mueva
 * sin inventar un mapeo (distancia y RT60 ya significan otra cosa).
 */
data class MacroDial(
    val id: String,
    val titulo: String,
    /** Campo FusedControls exacto, o "" si no existe. */
    val campo: String,
    val rango: ClosedFloatingPointRange<Float>,
    val neutro: Float,
    val disponible: Boolean,
    val motivoNoDisponible: String = "",
)

val MACRO_DIALS: List<MacroDial> = listOf(
    MacroDial("ancho", "Ancho", "spatial.width", 0f..2f, 1.0f, true),
    MacroDial("calidez", "Calidez", "field.warmth", 0f..1f, 0.0f, true),
    MacroDial("graves", "Graves", "tonal.lowDb", -18f..18f, 0.0f, true),
    MacroDial("claridad", "Claridad", "tonal.presenceDb", -12f..12f, 0.0f, true),
    MacroDial(
        "profundidad", "Profundidad", "", 0f..1f, 0.0f, false,
        "Sin parámetro DSP: no existe campo de profundidad. " +
            "spatial.distanceM es distancia de fuente y field.roomRt60 es " +
            "reverb; reutilizarlos mentiría. NUEVA FUNCIÓN (mapeo + ABX).",
    ),
)

/** Las 7 etapas de la cadena fusionada, en orden de procesado. La tira
 *  Signal Path es la pantalla principal: cada etapa es un toque a su editor
 *  (FUSIÓN, ruta fused_operators). El estado activo/neutro se lee de
 *  FusedControls en HomeSonidoScreen, no de este modelo. */
data class SignalPathStage(val clave: String, val titulo: String)

val SIGNAL_PATH_STAGES: List<SignalPathStage> = listOf(
    SignalPathStage("orbe", "ORBE"),
    SignalPathStage("holos", "HOLOS"),
    SignalPathStage("sala", "SALA VIVA"),
    SignalPathStage("volterra", "VOLTERRA"),
    SignalPathStage("armonia", "ARMONÍA"),
    SignalPathStage("pulso", "PULSO"),
    SignalPathStage("neuro", "NEURO"),
)

/**
 * Renombres canónicos. Los que viven en archivos de otro frente
 * (MagistralScreens.kt: "GRABAR BARRIDO", "ABRIR FUSIÓN") se registran aquí
 * y se aplican en ese frente; los de IvannaNavigation.kt (míos) se aplican
 * en este cambio. Ningún renombre inventa una acción: el nuevo nombre dice
 * lo que el botón HACE.
 */
val RENOMBRES: Map<String, String> = mapOf(
    // No graba nada: navega a CONTROL donde está el botón real (A.2 #18).
    "GRABAR BARRIDO" to "IR A CONTROL · BARRIDO GENEZI",
    // Obsoleto: FUSIÓN ya no es un destino escondido; es la cadena de Home.
    "ABRIR FUSIÓN" to "— (obsoleto: FUSIÓN es la cadena de Home)",
    // "4 MAESTROS" duplica exacto 4 controles de FUSIÓN (A.3).
    "4 MAESTROS" to "RESUMEN DE CADENA (legacy, ver reorg)",
    // La flota era visible en SYSTEM pero su ruta estaba tras DevGate.
    "VISTA DE DIOS · FLOTA" to "FLOTA DEL CONSEJO",
)

/** Registro completo de destinos. `toquesDesdeHome` es el camino corto. */
val ALL_DESTINATIONS: List<HomeDestination> = listOf(
    // ── Tabs (nivel 0, siempre visibles) ──
    HomeDestination(IvannaRoute.HOME_SONIDO, "SONIDO", "Escenario · Transporte · Cadena", NavLevel.L1, "Home", 0),
    HomeDestination(IvannaRoute.MUSICA_LOCAL, "MÚSICA", "Música local · BridgePlayer", NavLevel.L2, "Música", 1),
    HomeDestination("tab_system", "SISTEMA", "Mi sistema · Laboratorio", NavLevel.L2, "Sistema", 1),
    // ── Nivel 2 diario (≤2 toques) ──
    HomeDestination(IvannaRoute.HOME_BUSCAR, "BUSCAR", "Buscar en los 413 controles", NavLevel.L2, "Búsqueda", 1),
    HomeDestination(IvannaRoute.FUSED_OPERATORS, "FUSIÓN · CADENA", "7 operadores · editores por etapa", NavLevel.L2, "Cadena DSP", 1),
    HomeDestination(IvannaRoute.PROFILES, "PRESETS", "Perfiles de banda · perfil activo", NavLevel.L2, "Presets", 1),
    HomeDestination(IvannaRoute.ESCUCHA_MAGISTRAL, "ESCUCHA MAGISTRAL", "Orbe vivo · Archivo IVANNA · Resumen de cadena", NavLevel.L2, "Escucha", 2),
    HomeDestination(IvannaRoute.MI_SALA, "MI SALA", "Medición · Corrección · RIR", NavLevel.L2, "Mi sala", 2),
    HomeDestination(IvannaRoute.MI_EQUIPO, "MI EQUIPO", "Salida · Bocinas · Perfil Genezi · Hi-Res", NavLevel.L2, "Mi equipo", 2),
    HomeDestination(IvannaRoute.FISICA_NUEVA, "FÍSICA NUEVA", "Ω · Σ · LGN · GENEZI por secciones", NavLevel.L2, "Física Nueva", 2),
    HomeDestination(IvannaRoute.SALUD_SISTEMA, "SALUD DEL SISTEMA", "Magisk · Ruta B · Térmica · Latencia", NavLevel.L2, "Salud", 2),
    HomeDestination(IvannaRoute.APRENDE, "APRENDE", "Guía en español · Glosario", NavLevel.L2, "Aprende", 2),
    HomeDestination(IvannaRoute.HEAD_MEASURE, "MEDIR CABEZA", "Foto + tarjeta · radio de cabeza", NavLevel.L2, "Calibración", 2),
    HomeDestination("hires", "AUDIO HI-RES", "Frecuencia 16–384 kHz y bits", NavLevel.L2, "Mi equipo", 2),
    HomeDestination("magisk", "MAGISK · RUTA B", "Daemon RT · Sesión", NavLevel.L2, "Salud", 2),
    HomeDestination(IvannaRoute.FLEET_VIEW, "FLOTA DEL CONSEJO", "Ciclos del consejo · Rondas · Veredictos", NavLevel.L2, "Sistema", 2),
    // CONTROL clásico: su contenido no se borra (regla). Sus controles
    // diarios viven en Home L1; el panel entero queda a 2 toques con nombre
    // propio hasta que Mi Sala aloje el launcher de medición nativamente.
    HomeDestination(IvannaRoute.CONTROL_CLASICO, "CONTROL CLÁSICO", "Panel CONTROL completo (legacy, sin borrar)", NavLevel.L2, "Control clásico", 2),
    // ── Setup (solo calibración inicial) ──
    HomeDestination(IvannaRoute.SETUP_CALIBRACION, "CONFIGURAR MI SONIDO", "Calibración en 2 etapas", NavLevel.SETUP, "Setup", 2),
    // ── Laboratorio (entrada visible y nombrada en SISTEMA; cada destino
    // sigue tras DevGate; toques contados desde la entrada Laboratorio) ──
    HomeDestination(IvannaRoute.LABORATORIO, "LABORATORIO", "Diagnóstico interno · 26 destinos", NavLevel.LAB, "Laboratorio", 2),
    HomeDestination("music_intelligence", "MUSIC INTELLIGENCE", "Análisis musical en tiempo real", NavLevel.LAB, "Laboratorio · Inteligencia", 3),
    HomeDestination("visualizer", "VISUALIZADOR DE ESPECTRO", "FFT 64-Band · Bark Perceptual", NavLevel.LAB, "Laboratorio · Motores", 3),
    HomeDestination("adaptive", "ADAPTATIVO (MOTOR)", "Motor adaptativo (legacy, ver reorg)", NavLevel.LAB, "Laboratorio · Motores", 3),
    HomeDestination("lab", "LABORATORIO DSP", "Sweep · LUFS · THD+N · SNR", NavLevel.LAB, "Laboratorio · Motores", 3),
    HomeDestination(IvannaRoute.ABX_TEST, "PRUEBA ABX", "Validación perceptual", NavLevel.LAB, "Laboratorio · Validación", 3),
    HomeDestination("benchmark", "BENCHMARK & EVIDENCE", "Telemetría y validación acústica", NavLevel.LAB, "Laboratorio · Validación", 3),
    HomeDestination("phase7", "FASE 7: HEGEMONÍA", "Computer Vision & AutoEQ", NavLevel.LAB, "Laboratorio · Inteligencia", 3),
    HomeDestination("cognitive_dash", "COGNITIVO", "Dashboard cognitivo (Activity)", NavLevel.LAB, "Laboratorio · Inteligencia", 3),
    HomeDestination("wfs_calibration", "WFS · CALIBRACIÓN DE SALA", "Posición X/Y/Z · Preset 7ch (legacy, ver reorg)", NavLevel.LAB, "Laboratorio · Espacial", 3),
    HomeDestination(IvannaRoute.AUDIO_CONTROL_HUB, "SOFA · AF · RIR · SAF", "Motores avanzados (vía alternativa, ver reorg)", NavLevel.LAB, "Laboratorio · Sala/HRTF", 3),
    HomeDestination("engines_status", "ESTADO DE MOTORES", "RouteDspCalibrator · USB Pro · HRTF · Backend · Daemon", NavLevel.LAB, "Laboratorio · Motores", 3),
    HomeDestination("oem_dashboard", "CENTRO DE CONTROL OEM++", "Dashboard OEM", NavLevel.LAB, "Laboratorio · OEM++", 3),
    HomeDestination("oem_spatial", "OEM++ ESPACIAL", "Anchura · Ángulo · HRTF", NavLevel.LAB, "Laboratorio · OEM++", 3),
    HomeDestination("oem_acoustic", "OEM++ ACÚSTICO", "Nivel de sala · Difusión", NavLevel.LAB, "Laboratorio · OEM++", 3),
    HomeDestination("oem_ai", "OEM++ IA", "Adaptación IA", NavLevel.LAB, "Laboratorio · OEM++", 3),
    HomeDestination("oem_thermal", "OEM++ TÉRMICO", "Térmica", NavLevel.LAB, "Laboratorio · OEM++", 3),
    HomeDestination("oem_telemetry", "OEM++ TELEMETRÍA", "Telemetría OEM", NavLevel.LAB, "Laboratorio · OEM++", 3),
    HomeDestination(IvannaRoute.IVANNA_ASSISTANT, "IVANNA ASSISTANT", "Inteligencia acústica conversacional", NavLevel.LAB, "Laboratorio · Inteligencia", 3),
    HomeDestination(IvannaRoute.NETWORK, "ESTADO DE RED", "Latencia · Socket IPC · Puertos", NavLevel.LAB, "Laboratorio · Motores", 3),
    HomeDestination(IvannaRoute.SUPREME_AXES_HUB, "5 EJES DE SUPREMACÍA", "Celosía · CVNN · SNN-HOA · Pinna INR · Farrow", NavLevel.LAB, "Laboratorio · 5 Ejes", 3),
    HomeDestination(IvannaRoute.SUPREME_AXIS_1_LATTICE, "EJE 1 · CELOSÍA", "Warped Lattice", NavLevel.LAB, "Laboratorio · 5 Ejes", 4),
    HomeDestination(IvannaRoute.SUPREME_AXIS_2_CVNN, "EJE 2 · CVNN", "Transarmónico CVNN+DDSP", NavLevel.LAB, "Laboratorio · 5 Ejes", 4),
    HomeDestination(IvannaRoute.SUPREME_AXIS_3_SNN_HOA, "EJE 3 · SNN-HOA", "Upmixer SNN-HOA", NavLevel.LAB, "Laboratorio · 5 Ejes", 4),
    HomeDestination(IvannaRoute.SUPREME_AXIS_4_PINNA_INR, "EJE 4 · PINNA INR", "Pinna Manifold", NavLevel.LAB, "Laboratorio · 5 Ejes", 4),
    HomeDestination(IvannaRoute.SUPREME_AXIS_5_SHM_FARROW, "EJE 5 · FARROW", "Farrow MSO · SHM", NavLevel.LAB, "Laboratorio · 5 Ejes", 4),
    HomeDestination(IvannaRoute.ROCK_CONCERTS, "CONCIERTOS LEGENDARIOS", "Los 30 mejores conciertos de rock", NavLevel.LAB, "Laboratorio · Entretenimiento", 3),
    // ── Oculto pero encontrable (sin menú; solo búsqueda) ──
    HomeDestination("dashboard", "DASHBOARD (LEGACY)", "Ruta raíz histórica · aloja MainScaffold", NavLevel.OCULTO, "", 0),
)

/** Destinos LAB agrupados para LaboratorioScreen (etiqueta nombrada por grupo). */
val LAB_GROUPS: List<Pair<String, List<HomeDestination>>> =
    ALL_DESTINATIONS.filter { it.nivel == NavLevel.LAB && it.route != IvannaRoute.LABORATORIO }
        .groupBy { it.grupo }
        .toList()
        .sortedBy { it.first }

/** Búsqueda: una entrada por control/destino encontrable. `llano` son
 *  sinónimos en lenguaje llano (v1: coincidencia por subcadena, sin
 *  embeddings — la búsqueda semántica real es NUEVA FUNCIÓN, ver §7 del
 *  informe). Cada entrada cita su sección de la auditoría. */
data class SearchEntry(
    val titulo: String,
    val explicacion: String,
    val ruta: String,
    val llano: List<String>,
)

val SEARCH_INDEX: List<SearchEntry> = listOf(
    SearchEntry("Ancho", "Ensanchas la escena sin tocar el balance (ORBE, A.1 #4).", IvannaRoute.FUSED_OPERATORS, listOf("hazlo más ancho", "más ancho", "más abierto", "más espacio", "estéreo más amplio")),
    SearchEntry("Calidez", "Redondea el campo hacia lo analógico (HOLOS, A.1 #21).", IvannaRoute.FUSED_OPERATORS, listOf("más cálido", "más calido", "más cálido", "sonido más cálido", "menos frío", "más analógico")),
    SearchEntry("Graves", "Da forma a los graves, ±18 dB (ARMONÍA, A.1 #33).", IvannaRoute.FUSED_OPERATORS, listOf("más graves", "más bajos", "más bajo", "más pegada abajo", "falta bajo")),
    SearchEntry("Claridad (Presencia)", "Presencia 8–12 kHz (ARMONÍA, A.1 #36).", IvannaRoute.FUSED_OPERATORS, listOf("más claro", "menos turbio", "más nítido", "más detalle", "más aire")),
    SearchEntry("Volumen maestro", "Sube o baja todo sin tocar curva ni campo (CONTROL, A.2 #3).", IvannaRoute.HOME_SONIDO, listOf("más fuerte", "más bajo", "volumen", "suena bajo")),
    SearchEntry("Bypass maestro", "Apaga la cadena: compara procesado contra limpio en 1 toque (TODO NEUTRO, A.1 #47).", IvannaRoute.HOME_SONIDO, listOf("apagar todo", "sin efectos", "comparar", "original", "silencio de efectos")),
    SearchEntry("Presets", "Perfil de banda completo: EQ + campo + Φ + Volterra + neuro (A.2 #19).", IvannaRoute.PROFILES, listOf("cambiar perfil", "rock", "otro sonido", "guardar sonido")),
    SearchEntry("Salida: Audífonos / Bocinas", "Decir qué salida está conectada; la cadena adapta lo binaural y lo general (A.1 #5).", IvannaRoute.HOME_SONIDO, listOf("audífonos", "auriculares", "bocinas", "genezi", "altavoces")),
    SearchEntry("Captura del sistema", "Escuchar lo que suena en otras apps por Ruta A (A.2 #2).", IvannaRoute.HOME_SONIDO, listOf("qobuz", "tidal", "spotify", "otra app", "escuchar youtube")),
    SearchEntry("Ruta AUTO / A / B", "Elegir la ruta de audio; AUTO deja decidir al árbitro por beacon (A.13).", IvannaRoute.HOME_SONIDO, listOf("ruta a", "ruta b", "cambiar ruta", "no suena")),
    SearchEntry("Medir sala", "Mide la sala con el micrófono, ~35 s, tonos por las bocinas (A.2 #16).", IvannaRoute.MI_SALA, listOf("medir mi sala", "calibrar sala", "la sala suena mal", "corrección de sala")),
    SearchEntry("Medir cabeza", "Mide el radio de la cabeza para HRTF y parallax reales (A.1 #13).", IvannaRoute.HEAD_MEASURE, listOf("medir mi cabeza", "medir cabeza", "foto cabeza")),
    SearchEntry("Barrido Genezi", "Reproduce dos barridos ESS al Genezi y graba el micrófono para su kernel Volterra (A.2 #18).", IvannaRoute.MI_SALA, listOf("barrido", "grabar barrido", "genezi sweep", "kernel volterra")),
    SearchEntry("Cancelación de diafonía (XTC)", "Evita que el canal izquierdo llegue al oído derecho en bocinas (A.1 #9).", IvannaRoute.FUSED_OPERATORS, listOf("diafonía", "crosstalk", "xtc", "se escucha cruzado")),
    SearchEntry("Wet HRTF", "Mezcla HRTF para colocar sonidos en 3D, con audífonos (A.1 #7).", IvannaRoute.FUSED_OPERATORS, listOf("hrtf", "3d audífonos", "sonido 3d")),
    SearchEntry("Seguimiento de cabeza", "El sonido queda fijo en la sala al girar la cabeza (A.1 #8).", IvannaRoute.FUSED_OPERATORS, listOf("head tracking", "girar cabeza", "seguimiento")),
    SearchEntry("Compresor", "Umbral y ratio: cuándo actúa y cuánto reduce (PULSO, A.1 #41–42).", IvannaRoute.FUSED_OPERATORS, listOf("compresor", "comprime mucho", "dinámica", "aplastado")),
    SearchEntry("Exciter", "Añade presencia y brillo percibidos (PULSO, A.1 #43).", IvannaRoute.FUSED_OPERATORS, listOf("exciter", "más brillo", "brillo")),
    SearchEntry("Seguridad (limitador)", "Evita saturación al subir otros controles; nunca apagar (PULSO, A.1 #40).", IvannaRoute.FUSED_OPERATORS, listOf("limitador", "distorsiona", "satura", "que no distorsione")),
    SearchEntry("Trim (cierre LUFS)", "Cierra la ganancia neta a 0.0 dB sin tocar la curva (A.1 #32).", IvannaRoute.FUSED_OPERATORS, listOf("trim", "lufs", "ganancia neta")),
    SearchEntry("Curva tonal", "Hacia qué balance tiende el EQ: Plana / Harman 2018 / Élite (A.1 #31).", IvannaRoute.FUSED_OPERATORS, listOf("curva", "harman", "balance tonal")),
    SearchEntry("Loudness ISO 226", "Compensa que a volumen bajo el oído pierde graves y agudos (A.1 #37).", IvannaRoute.FUSED_OPERATORS, listOf("loudness", "volumen bajo", "suena flojo bajito")),
    SearchEntry("Voz / prosodia", "Destaca la voz hablada o cantada; podcast o diálogo, no música (A.1 #44).", IvannaRoute.FUSED_OPERATORS, listOf("voz", "diálogo", "podcast", "no se entiende la voz")),
    SearchEntry("Sala viva: RT60 / tamaño / Wet RIR", "Reverberación y tamaño de la sala del oyente (A.1 #24–26).", IvannaRoute.FUSED_OPERATORS, listOf("reverb", "eco", "sala", "reverberación")),
    SearchEntry("Volterra: corrección", "Linealiza el altavoz: quita su distorsión propia (A.1 #28).", IvannaRoute.FUSED_OPERATORS, listOf("volterra", "distorsión altavoz", "linealizar")),
    SearchEntry("Modo AUX · Altavoces", "Graves en fase por AUX/amplificador (A.2 #14).", IvannaRoute.CONTROL_CLASICO, listOf("aux", "amplificador", "auxiliar")),
    SearchEntry("Hi-Res 192 kHz", "Reinyectar a 192 kHz y elegir frecuencia de muestreo (A.9).", "hires", listOf("hi-res", "192 khz", "alta resolución", "muestreo")),
    SearchEntry("Física Nueva", "Ω · Σ · LGN · GENEZI por secciones (A.6).", IvannaRoute.FISICA_NUEVA, listOf("física nueva", "omega", "lgn", "nueva física")),
    SearchEntry("5 Ejes de Supremacía", "Celosía · CVNN · SNN-HOA · Pinna INR · Farrow (A.5, laboratorio).", IvannaRoute.SUPREME_AXES_HUB, listOf("5 ejes", "supremacía", "ejes")),
    SearchEntry("Prueba ABX", "Prueba ciega A/B/X para validar audiblemente (A.13).", IvannaRoute.ABX_TEST, listOf("abx", "prueba ciega", "comparar a ciegas")),
    SearchEntry("Organismo Perceptual", "El micrófono mide la sala y devuelve la corrección al motor (A.2).", IvannaRoute.CONTROL_CLASICO, listOf("organismo", "micrófono mide", "medición viva")),
)

/** Búsqueda v1: subcadena insensible a mayúsculas sobre título, explicación,
 *  ruta y sinónimos llanos. Sin embeddings ni ranking semántico (NUEVO). */
fun buscarControles(query: String): List<SearchEntry> {
    val q = query.trim().lowercase()
    if (q.length < 2) return emptyList()
    return SEARCH_INDEX.filter { e ->
        e.titulo.lowercase().contains(q) ||
            e.explicacion.lowercase().contains(q) ||
            e.llano.any { it.contains(q) }
    }
}
