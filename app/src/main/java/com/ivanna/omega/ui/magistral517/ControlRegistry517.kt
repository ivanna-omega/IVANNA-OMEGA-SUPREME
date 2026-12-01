package com.ivanna.omega.ui.magistral517

/**
 * ControlRegistry517 — la organización de TODOS los controles, en un solo
 * sitio y sin duplicados.
 *
 * Cada spec de control se DEFINE una sola vez en [com.ivanna.omega.ui.FusedControlSpecs]
 * (191 specs). Este registro dice DÓNDE vive cada uno en la UI 517: en qué
 * pestaña y en qué sección, y con qué orden. Es la fuente de verdad que lee
 * el script de verificación (`scripts/verify_ui_517.py`):
 * - Un id no puede repetirse DENTRO de una misma pestaña.
 * - Un id debe existir en FusedControlSpecs.
 * - Los ids que aparecen en las DOS pestañas son SOLO los del conjunto
 *   [SHARED_BETWEEN_TABS]: es el diseño «un solo estado» (§2.5): CONTROL y
 *   FUSIÓN renderizan el MISMO estado fusionado, no dos controles distintos.
 *   Un id fuera de ese conjunto que aparezca en ambas pestañas es un bug.
 *
 * Los 191 specs NO caben todos en CONTROLES/FUSIÓN: los de Física Nueva
 * (np*), v3 (v3*), SOFA/RIR/SAF, WFS, 5 ejes, OEM, etc. viven en sus
 * pantallas propias (Física Nueva, Mi sala, Mi equipo, ejes, laboratorio) y
 * se alcanzan desde el dock o desde SISTEMA. El registro documenta esa
 * residencia en [RESIDENT_SCREENS]: ningún spec queda sin hogar.
 */
object ControlRegistry517 {

    data class Section517(val id: String, val title: String, val specIds: List<String>)

    /** CONTROLES: lo que se toca a diario. Un control por efecto. */
    val controlesSections: List<Section517> = listOf(
        Section517(
            "salida-volumen", "Salida y volumen",
            listOf("profileBand", "outputMode", "systemCapture", "masterVolume", "captureMix")
        ),
        Section517(
            "tono", "Tono",
            listOf("tonalEq", "tonalTrim")
        ),
        Section517(
            "dinamica", "Dinámica",
            listOf("dynComp", "dynExciter", "dynWidth")
        ),
        Section517(
            "sala", "Sala",
            listOf("salaCorrection", "salaSweep", "auxField")
        ),
        Section517(
            "sistema", "Sistema",
            listOf("navVoiceProtection")
        )
    )

    /** FUSIÓN: los 7 operadores, cada uno en su sección. */
    val fusionSections: List<Section517> = listOf(
        Section517(
            "orbe", "ORBE · Espacio",
            listOf(
                "orbeAmount", "orbeAzimuth", "orbeDistance", "orbeWidth",
                "orbeXtc", "orbeUpmix", "orbeUpmixImmersivity", "orbeWfs",
                "orbeParallax", "orbeHrtfWet", "orbeHeadTracking", "orbeMeasureHead",
                "outputMode"
            )
        ),
        Section517(
            "holos", "HOLOS · Campo",
            listOf(
                "holosAmount", "holosOmni", "holosDiffuse", "holosHarmonics",
                "holosCoherence", "holosGamma", "holosWarmth", "holosDynamics",
                "holosRt60", "holosPumping"
            )
        ),
        Section517(
            "phi", "Φ · Fase",
            listOf("phiAmount", "phiPreset")
        ),
        Section517(
            "sala-viva", "SALA VIVA",
            listOf("salaRoom", "salaHearing", "salaSignatureRoom", "salaRoomCorr", "salaSweep")
        ),
        Section517(
            "volterra", "VOLTERRA · Transductor",
            listOf("volterraCorrection", "volterraTemporal", "volterraEmf")
        ),
        Section517(
            "armonia", "ARMONÍA · Tono",
            listOf("tonalCurve", "tonalEq", "tonalTrim", "tonalLoudness")
        ),
        Section517(
            "pulso", "PULSO · Dinámica",
            listOf(
                "dynPunch", "dynWidth", "dynSafety", "dynComp",
                "dynExciter", "dynVoice", "dynUpmixImmersivity"
            )
        ),
        Section517(
            "neuro", "NEURO · Cerebro",
            listOf(
                "brainMode", "brainAdaptation", "antiDolby",
                "adaptVoice", "adaptMode", "thd", "neutralReset"
            )
        )
    )

    /**
     * Los únicos ids que pueden aparecer en CONTROLES y en FUSIÓN a la vez:
     * el mismo estado, dos vistas. Cualquier otro id compartido es un
     * duplicado real y el script de verificación lo caza.
     */
    val sharedBetweenTabs: Set<String> = setOf(
        "outputMode", "tonalEq", "tonalTrim",
        "dynComp", "dynExciter", "dynWidth", "salaSweep"
    )

    /**
     * Residencia de los specs que NO viven en CONTROLES ni en FUSIÓN:
     * familia de spec → pantalla 517 que la alberga. Ningún spec queda
     * huérfano: si una familia no está aquí, su pantalla no existe en la
     * navegación y el script lo reporta como hueco.
     */
    val residentScreens: Map<String, String> = mapOf(
        "np*" to "Física Nueva (fisica_nueva)",
        "v3*" to "Física Nueva (fisica_nueva)",
        "sofa*" to "Audio Control Hub (audio_control_hub)",
        "rir*" to "Audio Control Hub (audio_control_hub)",
        "saf*" to "Audio Control Hub (audio_control_hub)",
        "hybrid*" to "Audio Control Hub (audio_control_hub)",
        "wfs*" to "WFS · Calibración de sala (wfs_calibration)",
        "axis*" to "5 Ejes de Supremacía (supreme_axes_hub)",
        "spk*" to "Mi equipo (mi_equipo)",
        "genezy*" to "Mi equipo (mi_equipo)",
        "hires*" to "Audio Hi-Res (hires)",
        "mi*" to "Music Intelligence (music_intelligence)",
        "fd*" to "Fase 7 (phase7)",
        "consv*" to "Conservación (music_intelligence)",
        "fotoholo*" to "Paneles clásicos (paneles_clasicos)",
        "cochlear*" to "Paneles clásicos (paneles_clasicos)",
        "pinna*" to "Paneles clásicos (paneles_clasicos)",
        "phase7*" to "Fase 7 (phase7)",
        "oem*" to "Centro de control OEM++ (oem_dashboard)",
        "abx*" to "Prueba ABX (abx_test)",
        "cma*" to "Benchmark (benchmark)",
        "fft*" to "Visualizador (visualizer)",
        "ml*" to "Music Intelligence (music_intelligence)",
        "cog*" to "Cognitivo (cognitive_dash)",
        "asst*" to "Ivanna Assistant (ivanna_assistant)",
        "lab*" to "Laboratorio (lab)",
        "iso*" to "Paneles clásicos (paneles_clasicos)",
        "adapt*" to "Motor adaptativo (adaptive)",
        "route*" to "Control (selector de ruta)",
        "profile*" to "Perfiles (profiles)"
    )

    /** Todos los ids del registro, en orden de aparición. */
    fun allRegisteredIds(): List<String> =
        controlesSections.flatMap { it.specIds } + fusionSections.flatMap { it.specIds }
}
