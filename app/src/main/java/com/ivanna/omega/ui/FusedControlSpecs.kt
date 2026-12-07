package com.ivanna.omega.ui

/**
 * FusedControlSpecs — etiquetas de los 46 controles únicos (§6, v2.5.473).
 *
 * Fuente: PROPOSER §6 (tabla qué es / para qué sirve / cómo se usa) y
 * `ControlHelpCatalog.kt` (8 grupos, tono honesto) donde la fila lo marca
 * con [catálogo]. Cada entrada es un [SpecInfo] (qué es / para qué sirve /
 * cuándo usarlo / cuándo NO usarlo) y se muestra con el botón "i"
 * ([SpecInfoButton] en tarjetas, [SpecInfoButtonSmall] junto a sliders).
 * Nada vago: cada ficha dice realmente qué es, para qué sirve y cuándo
 * sí y cuándo no. Nada promete lo no medido.
 */
object FusedControlSpecs {
    val profileBand = SpecInfo(
        title = "Perfil de banda",
        what = "Un conjunto de ajustes pensado para una banda y un tema de referencia.",
        purpose = "Carga de una vez EQ, campo, Φ, Volterra y neuro para esa música.",
        whenUse = "Elige en Perfiles; compara un perfil cada vez y vuelve a Steve Miller si notas distorsión o fatiga.",
        whenAvoid = "No mezcles dos perfiles a mano: un perfil es un todo, no una lista de piezas."
    )
    val masterVolume = SpecInfo(
        title = "Volumen maestro",
        what = "Nivel de salida de la cadena DSP (0 dB = neutro).",
        purpose = "Sube o baja todo sin tocar la curva ni el campo.",
        whenUse = "Desliza; 0 dB es el neutro. Si algo distorsiona, baja aquí antes de tocar el EQ.",
        whenAvoid = "No lo uses como sustituto del EQ: subirlo todo no arregla un balance roto."
    )
    val outputMode = SpecInfo(
        title = "Salida: Audífonos / Genezi",
        what = "Qué está conectado a la salida: audífonos o el Genezi por DAC USB.",
        purpose = "La puerta de bocinas adapta la cadena: en Genezi deja pasar lo binaural (ORBE/HOLOS, anchura, armónicos, AntiDolby) y pone a neutro lo general (compresor, loudness, exciter). Tercer modo GENEZI, v2.5.483.",
        whenUse = "Tócalo al cambiar de salida; el cambio es inmediato y se guarda.",
        whenAvoid = "No lo dejes en Genezi con audífonos puestos: la cadena es de bocinas (con diafonía) y la escena se oye mal."
    )
    val systemCapture = SpecInfo(
        title = "Captura del sistema",
        what = "Escucha lo que suena en otras apps (Qobuz/Tidal en navegador) por la Ruta A.",
        purpose = "Sin ella solo suena la música local de IVANNA.",
        whenUse = "Actívala solo cuando vayas a escuchar fuera de la app; te pedirá el permiso de captura.",
        whenAvoid = "No la dejes encendida siempre: captura todo lo que suena en el teléfono."
    )
    // ── Re-señalización A.2 (CONTROL, 2026-11-30) ────────────────────────
    // Fichas nuevas para controles de CONTROL sin ficha propia. Niveles
    // literales del mapa; sin nivel definible, la entrada plainLabelFor
    // lleva null + motivo (no se inventa).
    val auxField = SpecInfo(
        title = "MODO AUX · Altavoces",
        what = "Graves en fase y misma presión en ambos lados por AUX/amplificador (Linkwitz-Riley 4º orden).",
        purpose = "Que los graves suenen coherentes por el amplificador; la HRTF, el HOA y el WFS binaural quedan en pausa.",
        whenUse = "Solo con salida por AUX/amplificador; apagado, el audio queda intacto.",
        whenAvoid = "No lo enciendas con audífonos: es un modo de altavoces por AUX."
    )
    val organismMaster = SpecInfo(
        title = "Organismo automático",
        what = "El micrófono escucha la sala y la sesión viaja sola al organismo perceptual.",
        purpose = "Medir la sala en vivo y alimentar al DSP con lo que el mic oye.",
        whenUse = "Enciéndelo cuando quieras que la app escuche la sala; apagarlo corta todo envío.",
        whenAvoid = "No lo dejes encendido si no quieres que el mic escuche: corta el envío apagándolo."
    )
    val orbeAmount = SpecInfo(
        title = "ORBE · Cantidad",
        what = "Intensidad del campo cercano esférico (0 = apagado, 1 = pleno).",
        purpose = "Abre la escena en 3D alrededor de la cabeza.",
        whenUse = "1.0 es la referencia; en Genezi también pasa (modo GENEZI, v2.5.483).",
        whenAvoid = "No la subas para 'más efecto' en una mezcla ya espacial: se desarma la imagen."
    )
    val orbeAzimuth = SpecInfo(
        title = "ORBE · Azimut",
        what = "Dirección horizontal de la escena (−180°..180°).",
        purpose = "Gira el escenario a izquierda o derecha.",
        whenUse = "Déjalo en 0° (centrado) salvo que la mezcla te pida girarla.",
        whenAvoid = "No lo uses para centrar una voz descentrada: eso es paneo, no azimut de escena."
    )
    val orbeDistance = SpecInfo(
        title = "ORBE · Distancia",
        what = "A qué distancia virtual está la fuente (0.15–2.0 m).",
        purpose = "Acerca o aleja el sonido: campo cercano íntimo o sala amplia.",
        whenUse = "0.35 m es la referencia de Steve Miller; alarga solo si la mezcla se siente encima.",
        whenAvoid = "No la alejes para 'dar aire': a 2 m la escena pierde el cuerpo del campo cercano."
    )
    val orbeWidth = SpecInfo(
        title = "ORBE · Ancho",
        what = "Apertura del campo (1 = neutro).",
        purpose = "Ensancha o estrecha la escena sin tocar el balance.",
        whenUse = "1.0 neutro; sube poco a poco y conserva la voz al centro.",
        whenAvoid = "No lo subas con la voz al centro en riesgo: el centro se vacía."
    )
    val orbeHrtfWet = SpecInfo(
        title = "ORBE · Wet HRTF",
        what = "Cuánta HRTF (cabeza/oído) se mezcla (0 = seco, 1 = pleno).",
        purpose = "Coloca los sonidos en 3D con audífonos.",
        whenUse = "1.0 es la referencia; baja si la imagen se vuelve difusa.",
        whenAvoid = "Con bocinas no hace nada útil: la HRTF es para audífonos."
    )
    val orbeHeadTracking = SpecInfo(
        title = "ORBE · Seguimiento de cabeza",
        what = "La escena sigue (o no) el giro de tu cabeza.",
        purpose = "Con head-tracking el sonido queda fijo en la sala al girar.",
        // FIX 518 (FIX 8): el default pasó de OFF a TRUE en la v2.5.513
        // (FusedControls.kt:136) — la ficha decía «Apagado por defecto»
        // y mentía. Ahora es encendido por defecto.
        whenUse = "Encendido por defecto (desde v2.5.513): mide tu cabeza (\"Medir cabeza\") para que el radio sea el tuyo, no un promedio.",
        whenAvoid = "No lo uses sin medida de cabeza: la escena se mueve con un radio inventado."
    )
    val orbeMeasureHead = SpecInfo(
        title = "ORBE · Medir cabeza",
        what = "Foto + tarjeta para medir el radio de tu cabeza.",
        purpose = "La HRTF y el parallax usan tu medida real, no un promedio.",
        whenUse = "Hazla una vez, con buena luz; el valor queda guardado.",
        whenAvoid = "No la repitas a cada rato: la medida no cambia, y una mala foto empeora el radio."
    )
    val orbeXtc = SpecInfo(
        title = "ORBE · XTC",
        what = "Cancelación de diafonía entre altavoces.",
        purpose = "En bocinas evita que el canal izquierdo llegue al oído derecho (y viceversa).",
        whenUse = "En audífonos no hace nada (se fuerza OFF); en Genezi se enciende sola.",
        whenAvoid = "No la fuerces con audífonos: no hay diafonía que cancelar."
    )
    val tOmega = SpecInfo(
        title = "TΩ · Matriz XTC 2×2",
        what = "La matriz transaural 2×2 de TΩ (APEX volumétrica) para altavoces.",
        purpose = "Cancela la diafonía con kernel 2×2 64-bit; es la etapa que da el sonido IVANNA en bocinas.",
        whenUse = "Encendida (default) para escucha en vivo en Genezi. Apágala solo para renders de archivo: la matriz cuesta ~4 dB de aire medida (Fase A) y con ella prendida los criterios de render son inalcanzables.",
        whenAvoid = "No la apagues para escucha en vivo: sin ella la escena en bocinas pierde la cancelación de diafonía. En audífonos no hace nada."
    )
    val orbeUpmix = SpecInfo(
        title = "ORBE · Upmixer HOA / Inmersividad",
        what = "Reparte el estéreo en un campo espacial de orden superior.",
        purpose = "Experimentar con espacialidad más allá del estéreo.",
        whenUse = "Para una mezcla estéreo fiel, compáralo apagado; es experimental.",
        whenAvoid = "No lo dejes encendido por defecto: cambia la mezcla que el ingeniero entregó."
    )
    val orbeWfs = SpecInfo(
        title = "ORBE · Apertura WFS",
        what = "Síntesis de frente de onda para un arreglo virtual de altavoces.",
        purpose = "Crea un frente de onda en la habitación (con arreglo compatible).",
        whenUse = "0 = apagado. Con audífonos no crea un frente físico.",
        whenAvoid = "No esperes un frente físico con audífonos: el WFS necesita altavoces."
    )
    val orbeParallax = SpecInfo(
        title = "ORBE · Parallax",
        what = "Cuánto mueve el head-tracking la escena (0 = nada, 1 = pleno).",
        purpose = "Ajusta la respuesta al giro de cabeza sin tocar la cantidad de ORBE.",
        whenUse = "1.0 es la referencia; baja si la escena se mueve demasiado.",
        whenAvoid = "No lo bajes a 0 con el tracking encendido: el giro dejaría de responder."
    )
    val holosAmount = SpecInfo(
        title = "HOLOS · Cantidad",
        what = "Intensidad del campo acústico unificado (0 = apagado, 0.5 = referencia).",
        purpose = "Da cuerpo y coherencia de sala a toda la mezcla.",
        whenUse = "0.5 es la referencia; en Genezi también pasa (modo GENEZI, v2.5.483).",
        whenAvoid = "No lo subas para 'más cuerpo': pasado 0.5 el campo se come los transitorios."
    )
    // ── CUERPO RESONANTE (v2.5.532) ──────────────────────────────────────
    // Seis fichas, una por control, mismo formato que HOLOS/ORBE.
    val resonatorAmount = SpecInfo(
        title = "CUERPO RESONANTE · Cantidad",
        what = "Intensidad del cuerpo resonante (0 = apagado, 1 = pleno).",
        purpose = "Da cuerpo y presencia física al sonido, como si sonara dentro de un instrumento.",
        whenUse = "0.0 es el apagado por defecto; sube poco a poco desde 0.2 y quédate donde el cuerpo aparezca sin tapar la voz.",
        whenAvoid = "No lo subas para 'más cuerpo' en una mezcla ya pesada: el grave se embarra y la voz se hunde."
    )
    val resonatorMaterial = SpecInfo(
        title = "CUERPO RESONANTE · Material",
        what = "De qué está hecho el cuerpo que resuena: madera, membrana, metal, campana o híbrido.",
        purpose = "Cada material colorea la resonancia de forma distinta: la madera calienta, el metal brilla, la campana canta.",
        whenUse = "Membrana es el material por defecto; prueba la madera si buscas calidez y el metal si buscas brillo.",
        whenAvoid = "No cambies de material buscando volumen: el material colorea, no sube el nivel."
    )
    val resonatorResonance = SpecInfo(
        title = "CUERPO RESONANTE · Resonancia",
        what = "Cuánto resuena el cuerpo tras cada nota (0 = seco, 1 = resonancia plena).",
        purpose = "Controla la cola de la resonancia: cuánto vive el cuerpo después del ataque.",
        whenUse = "0.5 es la referencia; baja si la resonancia se arrastra sobre la siguiente nota.",
        whenAvoid = "No la subas al máximo en pasajes rápidos: las notas se pisan entre sí."
    )
    val resonatorBrightness = SpecInfo(
        title = "CUERPO RESONANTE · Brillo",
        what = "Cuánto brillo aporta la resonancia (0 = oscuro, 1 = brillante).",
        purpose = "Abre o cierra el agudo del cuerpo sin tocar el EQ.",
        whenUse = "0.5 es la referencia; sube si el cuerpo suena apagado, baja si suena metálico.",
        whenAvoid = "No lo uses como agudos del EQ: el brillo es del cuerpo, no de la mezcla."
    )
    val resonatorBodyHz = SpecInfo(
        title = "CUERPO RESONANTE · Cuerpo",
        what = "Frecuencia fundamental del cuerpo (60–400 Hz): la nota sobre la que resuena.",
        purpose = "Afina el cuerpo a la música: el cuerpo resuena en su frecuencia fundamental.",
        whenUse = "120 Hz es la referencia; afínala al grave dominante de lo que suena.",
        whenAvoid = "No la muevas a ciegas: una frecuencia fuera de la música deja el cuerpo sonando hueco."
    )
    val resonatorMix = SpecInfo(
        title = "CUERPO RESONANTE · Mezcla",
        what = "Cuánto del sonido con cuerpo se mezcla con el sonido original (0 = original, 1 = solo cuerpo).",
        purpose = "Dosifica el efecto: del toque sutil al cuerpo total.",
        whenUse = "0.5 es la referencia; baja si el efecto tapa el original.",
        whenAvoid = "No la subas a 1.0 para escuchar 'solo el cuerpo': pierdes el sonido original."
    )
    val phiAmount = SpecInfo(
        title = "Φ · Cantidad",
        what = "Intensidad del Hiper-Operador de Estado (0 = apagado, 0.5 = referencia).",
        purpose = "Bucle cerrado neural: pre-distorsión y sensado que afinan el sonido muestra a muestra.",
        whenUse = "0.5 es la referencia; es el operador que SÍ suena en Genezi.",
        whenAvoid = "No lo apagues para comparar 'con y sin': Φ es el corazón de la cadena, no un adorno."
    )
    val phiPreset = SpecInfo(
        title = "Φ · Preset",
        what = "Para qué salida está afinado Φ: Teléfono / Sala / Auto.",
        purpose = "Cada entorno tiene su curva y su geometría.",
        whenUse = "Teléfono con audífonos, Sala con el Genezi; no lo cambies a mano si ya elegiste la salida.",
        whenAvoid = "No pongas 'Sala' con audífonos: la geometría es de bocinas, no de cabeza."
    )
    val holosHarmonics = SpecInfo(
        title = "HOLOS · Armónicos",
        what = "Armónicos del campo (0–0.002, rango validado).",
        purpose = "Aire y brillo del campo sin usar el exciter genérico.",
        whenUse = "0.0012 es la referencia; no subas del máximo: fuera de rango no está validado.",
        whenAvoid = "Nunca subas del máximo 0.002: fuera de rango no está validado y el campo se endurece."
    )
    val holosCoherence = SpecInfo(
        title = "HOLOS · Coherencia",
        what = "Cuánto se mantiene unido el campo (0–1).",
        purpose = "Evita que la escena se desarme en pasajes complejos.",
        whenUse = "0.8 es la referencia; baja si el campo suena rígido.",
        whenAvoid = "No la bajes para 'soltar' el campo: la escena se desarma en los pasajes densos."
    )
    val holosGamma = SpecInfo(
        title = "HOLOS · Campo Γ",
        what = "Fuerza del campo Γ, Ley 1 (0–2, 1 = neutro).",
        purpose = "Escala global del campo unificado.",
        whenUse = "Déjalo en 1.0 salvo que sepas qué estás midiendo.",
        whenAvoid = "No lo toques por curiosidad: es la escala global del campo, no un tono."
    )
    val holosWarmth = SpecInfo(
        title = "HOLOS · Calidez",
        what = "Calidez del campo (0–1).",
        purpose = "Redondea el campo hacia lo analógico.",
        whenUse = "0.5 es la referencia del perfil.",
        whenAvoid = "No la subas para 'calentar' una mezcla fría: eso lo hace el EQ, no el campo."
    )
    val holosDynamics = SpecInfo(
        title = "HOLOS · Dinámica",
        what = "Dinámica propia del campo (1 = sin compresión extra).",
        purpose = "Deja respirar al campo o lo aprieta.",
        whenUse = "1.0 es la referencia; baja solo si el campo bombea.",
        whenAvoid = "No la bajes para comprimir la mezcla: para eso está el compresor de PULSO."
    )
    val holosRt60 = SpecInfo(
        title = "HOLOS · RT60",
        what = "Reverberación de la sala del campo (0.05–1.5 s).",
        purpose = "Tamaño de la sala virtual que envuelve la mezcla.",
        whenUse = "0.34 s es la referencia; más largo = sala mayor, no mejor.",
        whenAvoid = "No lo alargues para 'más ambiente': una sala mayor no es una sala mejor."
    )
    val holosPumping = SpecInfo(
        title = "HOLOS · Bombeo",
        what = "Bombeo del campo (objetivo 0.0).",
        purpose = "Indica si el campo respira con la música (defecto) o se mantiene firme.",
        whenUse = "Sin control: fijo en 0.0 por diseño. Si oyes bombeo, es otro módulo.",
        whenAvoid = "No busques un control para esto: no existe, es una lectura de diseño."
    )
    val salaRoom = SpecInfo(
        title = "SALA VIVA · RT60 / Tamaño / Wet RIR",
        what = "Reverberación, tamaño y mezcla de la sala del oyente.",
        purpose = "Adapta la sala virtual a donde escuchas.",
        whenUse = "0.34 s / 5.0 m / 0.22 es la referencia; mide tu sala para afinarlo.",
        whenAvoid = "No copies los valores de otra sala: cada sala tiene su RT60 y su tamaño."
    )
    val salaHearing = SpecInfo(
        title = "SALA VIVA · Perfil auditivo",
        what = "Curva de audición: Plana / Harman / Personalizada.",
        purpose = "Compensa tu audición al renderizar la sala.",
        whenUse = "Plana si no tienes medición; Harman es la referencia élite.",
        whenAvoid = "No elijas 'Personalizada' sin una medición real: sería una curva inventada."
    )
    val salaSignatureRoom = SpecInfo(
        title = "SALA VIVA · Sala firma",
        what = "Una sala medida de verdad (catálogo SOFA): una cabeza artificial grabada en una sala sin eco.",
        purpose = "Usa la respuesta medida de una sala real como sala de escucha, en vez de la sala sintetizada.",
        whenUse = "Pruébala una por vez con tu música de referencia; si ninguna te convence, déjala en Ninguna.",
        whenAvoid = "No la elijas esperando 'la mejor': el código no recomienda una sala; cada una es una medición distinta."
    )
    val salaMeasure = SpecInfo(
        title = "SALA VIVA · Medir sala",
        what = "Medición acústica con el micrófono (tonos + corrección).",
        purpose = "Estima la corrección de tu sala y tus bocinas.",
        whenUse = "Hazla en silencio, con el teléfono en el punto de escucha; concede el micrófono solo entonces.",
        whenAvoid = "No la hagas con ruido de fondo o con el teléfono en la mano: la medición sale torcida."
    )
    val salaCorrection = SpecInfo(
        title = "SALA VIVA · Corrección de sala",
        what = "Aplica (o no) la corrección medida.",
        purpose = "Corrige el balance tonal amplio de tu sala (50 Hz–6 kHz).",
        whenUse = "Úsala con altavoces; en audífonos no sustituye una calibración de audífonos.",
        whenAvoid = "No la enciendas sin medición: sin datos no hay nada que corregir."
    )
    val salaSweep = SpecInfo(
        title = "SALA VIVA · Grabar barrido Genezi",
        what = "Reproduce los dos barridos ESS al Genezi y graba el micrófono en WAV.",
        purpose = "Identifica la física real del Genezi (H1/H2/H3) para su kernel Volterra.",
        whenUse = "Con el DAC al Genezi, volumen fijo, sala en silencio; dura ~30 s; guarda genezi_rec_lo/hi.wav en Download.",
        whenAvoid = "No lo grabes con música sonando o el volumen moviéndose: el barrido sale inservible."
    )
    val volterraCorrection = SpecInfo(
        title = "VOLTERRA · Corrección",
        what = "Intensidad del corrector de transductor (0 = apagado, 1 = pleno).",
        purpose = "Linealiza el altavoz/bafle: quita distorsión propia del transductor.",
        whenUse = "1.0 es la referencia; el kernel (PZ1D/Genezi) lo elige la salida, no tú.",
        whenAvoid = "No la bajes para 'oír el altavoz tal cual': el corrector es la linealización, no un efecto."
    )
    val volterraTemporal = SpecInfo(
        title = "VOLTERRA · Dinámica temporal",
        what = "Modulación espacial de los transitorios (0–1).",
        purpose = "Da movimiento a la escena en los ataques.",
        whenUse = "0.0 es la referencia: la escena no debe moverse sola.",
        whenAvoid = "No la subas para 'más vida': la escena empieza a moverse sola en los ataques."
    )
    val volterraEmf = SpecInfo(
        title = "VOLTERRA · Back-EMF",
        what = "Sensado de la fuerza contra-electromotriz del altavoz.",
        purpose = "El corrector lee lo que el altavoz realmente hace.",
        whenUse = "Déjalo encendido; apagarlo es solo para diagnóstico.",
        whenAvoid = "No lo apagues en escucha normal: el corrector quedaría ciego."
    )
    val tonalCurve = SpecInfo(
        title = "ARMONÍA · Curva",
        what = "Curva tonal objetivo: Plana / Harman 2018 / Élite.",
        purpose = "Define hacia qué balance tiende el EQ.",
        whenUse = "Harman 2018 es la referencia; Plana es para medir, no para escuchar.",
        whenAvoid = "No escuches en Plana por defecto: es la referencia de medición, no de disfrute."
    )
    val tonalEq = SpecInfo(
        title = "ARMONÍA · EQ por banda",
        what = "EQ por banda: graves, medios, agudos y presencia (−12..+12 dB).",
        purpose = "Da forma al balance: graves, voz, brillo y aire por separado.",
        whenUse = "Ajusta una banda por vez y compara con bypass al mismo nivel.",
        whenAvoid = "No subas todas las bandas a la vez: eso es subir el volumen con otro nombre."
    )
    val tonalTrim = SpecInfo(
        title = "ARMONÍA · Trim",
        what = "Compensación de nivel (−6..+6 dB).",
        purpose = "Cierra la ganancia neta a 0.0 dB (Matched-LUFS) sin tocar la curva.",
        whenUse = "Solo se toca para cerrar el residual medido; nunca para \"sonar más fuerte\".",
        whenAvoid = "Nunca lo uses para sonar más fuerte: el trim es cierre, no ganancia."
    )
    val tonalLoudness = SpecInfo(
        title = "ARMONÍA · Loudness ISO 226",
        what = "Compensación de sonoridad a volumen bajo.",
        purpose = "A volumen bajo el oído pierde graves y agudos; esto lo compensa.",
        whenUse = "Déjala encendida; apágala solo si altera demasiado el balance.",
        whenAvoid = "No la apagues a volumen bajo: perderás graves y agudos sin darte cuenta."
    )
    val dynPunch = SpecInfo(
        title = "PULSO · Pegada",
        what = "Intensidad de la pegada (0–1).",
        purpose = "Añade golpe a los transitorios.",
        whenUse = "0.0 en Steve Miller (no es rock de pegada); súbela solo en música que lo pida.",
        whenAvoid = "No la subas en música que no la pide: el golpe se vuelve cartón."
    )
    val dynWidth = SpecInfo(
        title = "PULSO · Ancho M/S",
        what = "Ancho estéreo medio/lado (1 = neutro).",
        purpose = "Ensancha la imagen sin mover el centro.",
        whenUse = "1.05 es la referencia; en audífonos evita exagerar si la voz pierde el centro.",
        whenAvoid = "No lo exageres: la voz pierde el centro y el mono se vuelve hueco."
    )
    val dynSafety = SpecInfo(
        title = "PULSO · Limitador",
        what = "Seguridad: limita los picos (0–1, 1 = activo).",
        purpose = "Evita saturación al subir otros controles.",
        whenUse = "Déjalo en 1.0; es tu red de seguridad.",
        whenAvoid = "No lo apagues para 'más dinámica': lo que ganas es saturación, no dinámica."
    )
    val dynComp = SpecInfo(
        title = "PULSO · Umbral / Ratio",
        what = "Umbral (−60..0 dB) y ratio (1–20) del compresor.",
        purpose = "El umbral dice cuándo actúa; el ratio, cuánto reduce.",
        whenUse = "Para música dinámica usa compresión suave (−16 dB / 2.0:1); si suena aplastado, reduce.",
        whenAvoid = "No comprimas fuerte 'por si acaso': una mezcla aplastada no se deshace."
    )
    // v2.5.523 LEGACY: el slider Exciter se retiró de la superficie
    // (FusedOperatorsScreen) — el objeto es inaudible por diseño
    // (−54 dB a wet 0.3; 0.0 ≡ 0.3 bit-exacto). La ficha se conserva
    // para el catálogo de ayuda; el campo sigue en el modelo/formato/JNI.
    val dynExciter = SpecInfo(
        title = "PULSO · Exciter",
        what = "Realce de armónicos (0–1).",
        purpose = "Añade presencia y brillo percibidos.",
        whenUse = "0.48 es la referencia; demasiado vuelve ásperas voces y platillos.",
        whenAvoid = "No lo subas para 'más detalle': el exceso se oye como sibilancia."
    )
    val dynVoice = SpecInfo(
        title = "PULSO · Voz",
        what = "Realce de voz/prosodia (0–1).",
        purpose = "Destaca la voz hablada o cantada.",
        whenUse = "0.0 en música; útil en podcast o diálogo, no aquí.",
        whenAvoid = "No lo subas en música: la voz se despega de la mezcla."
    )
    val brainMode = SpecInfo(
        title = "NEURO · Modo AUTO/MANUAL",
        what = "AUTO adapta, MANUAL solo observa.",
        purpose = "AUTO deja que el cerebro gobierne; MANUAL congela todo para comparar.",
        whenUse = "AUTO para escuchar; MANUAL para pruebas A/B repetibles.",
        whenAvoid = "No escuches en MANUAL esperando que el cerebro actúe: en MANUAL solo observa."
    )
    val brainAdaptation = SpecInfo(
        title = "NEURO · Adaptación",
        what = "Fuerza con que el cerebro adapta (0–1).",
        purpose = "Limita cuánto puede mover el cerebro los parámetros.",
        whenUse = "0.5 es la referencia; si percibes bombeo o escena inestable, baja.",
        whenAvoid = "No la subas a 1.0 para 'más cerebro': la escena se vuelve inestable."
    )
    val antiDolby = SpecInfo(
        title = "NEURO · Guardián AntiDolby",
        what = "Telemetría de solo lectura (widener, boost EQ, spread, intensidad).",
        purpose = "Muestra lo que el guardián está haciendo, sin que lo toques.",
        whenUse = "Solo mira: un guion significa \"sin dato válido\", no cero.",
        whenAvoid = "No intentes 'ajustar' al guardián: no tiene controles, es solo lectura."
    )
    val thd = SpecInfo(
        title = "THD+N cadena",
        what = "Distorsión + ruido medidos de la cadena (solo lectura, en FUSIÓN).",
        purpose = "Dice si la cadena está limpia o si algo distorsiona.",
        whenUse = "\"—\" significa sin lectura; no es cero.",
        whenAvoid = "No compares este número con el de otros aparatos: es la cadena activa, no un banco de pruebas."
    )
    val neutralReset = SpecInfo(
        title = "TODO NEUTRO / RESTABLECER",
        what = "TODO NEUTRO apaga la cadena (bit-transparente); RESTABLECER vuelve a los valores de fábrica fusionados.",
        purpose = "Comparar procesado vs. limpio, y volver a un punto conocido.",
        whenUse = "TODO NEUTRO para A/B; RESTABLECER cuando te pierdas entre sliders.",
        whenAvoid = "No pulses RESTABLECER esperando recuperar tu perfil: restaura los valores fusionados, no tu perfil."
    )
    val captureMix = SpecInfo(
        title = "Mezcla captura",
        what = "Cuánto del procesado se reinyecta frente al original de la app que suena al 100%.",
        purpose = "Funde la copia procesada con el original para que no suene como eco.",
        whenUse = "0.60 es el valor vivo; por encima de 0.50 el eco / comb filtering vuelve.",
        whenAvoid = "No la subas por encima de 0.50: el original suena al 100% y la copia ya no se funde como cuerpo."
    )
    // ── Fase 2 UI (reorganización, 2026-11-30) ──────────────────────────
    // Controles nuevos del §C.1 del mapa: campos que viajaban por JNI sin
    // ningún control. Niveles: solo el valor por defecto del código; sin
    // referencia de escucha no se inventa recomendación.
    val orbeUpmixImmersivity = SpecInfo(
        title = "ORBE · Inmersividad upmix",
        what = "Cuánto empuja el upmixer HOA la escena (0–2).",
        purpose = "Intensidad del upmix: cuánto se abre el estéreo en campo espacial.",
        whenUse = "Solo con el upmixer HOA encendido.",
        whenAvoid = "No lo subas con el upmixer apagado: no hace nada."
    )
    val holosOmni = SpecInfo(
        title = "HOLOS · OmniField",
        what = "Cantidad del campo omnidireccional OmniField (0–1, 1 = pleno).",
        purpose = "El campo que envuelve por igual en todas direcciones; base de HOLOS.",
        whenUse = "1.0 es el valor por defecto.",
        whenAvoid = "No lo confundas con la cantidad de HOLOS: son dos mandos del mismo campo."
    )
    val holosDiffuse = SpecInfo(
        title = "HOLOS · Difusión",
        what = "Cola difusa del campo HOLOS (0–1).",
        purpose = "Cuánta reverberación difusa aporta el campo.",
        whenUse = "0.85 es el valor por defecto (ATREVIDA 502).",
        whenAvoid = "No la subas para 'más sala': eso lo manda SALA VIVA, no la cola difusa."
    )
    val salaRoomCorr = SpecInfo(
        title = "SALA VIVA · Corrección por banda",
        what = "Corrección de sala en 10 bandas (31.5 Hz–16 kHz), solo corte (−12..0 dB).",
        purpose = "Recorta lo que la sala y las bocinas exageran, banda por banda.",
        whenUse = "En 0.0 dB en las 10 bandas manda la medición guardada (si está activada); al mover una banda, manda tu ajuste.",
        whenAvoid = "Nunca subas: solo corta. Sin medición, 0.0 dB en todo es lo correcto."
    )
    val dynUpmixImmersivity = SpecInfo(
        title = "PULSO · Inmersividad upmix (dinámica)",
        what = "Inmersividad del upmixer en la dinámica (0–2, 0 = apagado).",
        purpose = "Cuánto empuja la dinámica al upmix espacial.",
        whenUse = "Solo con upmixer activo.",
        whenAvoid = "No lo toques sin comparar: es el segundo mando de inmersividad (el primero está en ORBE)."
    )
    // ── Re-señalización A.4 (MOTOR ADAPTATIVO, 2026-11-30) ──────────────
    // Cadena legacy adaptativa, distinta de la fusionada: sus EQ /
    // compresor / exciter / ancho / master son OTRA vía al mismo DSP
    // (mapa §B.2). Sin referencia de nivel en el código: todas las
    // entradas plainLabelFor llevan null + motivo (no se inventa).
    val adaptVoice = SpecInfo(
        title = "Motor adaptativo · Protección de voz",
        what = "Reduce el exciter solo cuando el clasificador detecta voz.",
        purpose = "Que la voz no se castigue con el exciter mientras suena música.",
        whenUse = "Déjala encendida si escuchas voz o podcast; el motor decide solo.",
        whenAvoid = "No esperes que proteja la voz si el exciter está a 0: no hay nada que reducir."
    )
    val adaptMode = SpecInfo(
        title = "Motor adaptativo · Modo",
        what = "Cómo se comporta el motor adaptativo: OFF, NATURAL, STUDIO o EXTREME.",
        purpose = "Elegir cuánto interviene el motor en el sonido.",
        whenUse = "Cámbialo solo si sabes qué modo quieres; el cambio se notifica al motor nativo.",
        whenAvoid = "No lo cambies a EXTREME sin comparar con NATURAL: cada modo interviene distinto."
    )
    val adaptIntensity = SpecInfo(
        title = "Motor adaptativo · Intensidad",
        what = "Cuánto manda el motor adaptativo, de 0 a 100%.",
        purpose = "Subir o bajar la intervención del motor.",
        whenUse = "Mientras el motor adaptativo gobierna; el valor se guarda y se notifica al motor nativo.",
        whenAvoid = "No la subas al 100% esperando que suene mejor: más intervención no es mejor sonido."
    )
    val adaptManual = SpecInfo(
        title = "Motor adaptativo · Modo manual",
        what = "Pausa el Motor A y te entrega el pipeline (AudioState → Modulador → DSP).",
        purpose = "Ajustar compresor, EQ, exciter, ancho y ganancia a mano.",
        whenUse = "Para ajustes manuales; al apagarlo, el Motor A recupera el control con el estado actual.",
        whenAvoid = "No lo dejes encendido siempre: en manual el motor no corrige nada solo."
    )
    val adaptThreshold = SpecInfo(
        title = "Motor adaptativo · Umbral del compresor",
        what = "Nivel en dB a partir del cual actúa el compresor adaptativo.",
        purpose = "Decir cuándo empieza a comprimir.",
        whenUse = "Solo en modo manual; más bajo = comprime antes.",
        whenAvoid = "No lo bajes sin tocar el ratio: umbral y ratio van juntos."
    )
    val adaptRatio = SpecInfo(
        title = "Motor adaptativo · Ratio del compresor",
        what = "Cuánto reduce el compresor adaptativo cuando actúa.",
        purpose = "Decir cuánto aprieta el compresor.",
        whenUse = "Solo en modo manual, junto al umbral.",
        whenAvoid = "No lo subas solo: sin umbral que lo dispare, el ratio no actúa."
    )
    val adaptAttack = SpecInfo(
        title = "Motor adaptativo · Ataque del compresor",
        what = "Lo rápido que el compresor reacciona al pico, en milisegundos.",
        purpose = "Cazar los picos sin matar el ataque natural.",
        whenUse = "Solo en modo manual.",
        whenAvoid = "No lo toques sin escuchar el ataque: un ataque mal puesto mata los transitorios."
    )
    val adaptRelease = SpecInfo(
        title = "Motor adaptativo · Liberación del compresor",
        what = "Lo que tarda el compresor en soltar tras el pico, en milisegundos.",
        purpose = "Que la ganancia vuelva suave tras comprimir.",
        whenUse = "Solo en modo manual.",
        whenAvoid = "No la alargues sin escuchar: una liberación larga deja la música apagada."
    )
    val adaptEqBass = SpecInfo(
        title = "Motor adaptativo · Graves (vía legacy)",
        what = "Graves del EQ legacy, por nativeSetParams (índices 8, 9, 10).",
        purpose = "Dar forma a los graves desde la vía adaptativa.",
        whenUse = "Solo en modo manual; una banda por vez, compara con bypass.",
        whenAvoid = "No lo uses como EQ principal: la vía canónica es FUSIÓN · ARMONÍA."
    )
    val adaptEqMid = SpecInfo(
        title = "Motor adaptativo · Medios (vía legacy)",
        what = "Medios del EQ legacy, por nativeSetParams (índices 8, 9, 10).",
        purpose = "Dar forma a la voz desde la vía adaptativa.",
        whenUse = "Solo en modo manual; una banda por vez, compara con bypass.",
        whenAvoid = "No lo uses como EQ principal: la vía canónica es FUSIÓN · ARMONÍA."
    )
    val adaptEqTreble = SpecInfo(
        title = "Motor adaptativo · Agudos (vía legacy)",
        what = "Agudos del EQ legacy, por nativeSetParams (índices 8, 9, 10).",
        purpose = "Dar forma a los agudos desde la vía adaptativa.",
        whenUse = "Solo en modo manual; una banda por vez, compara con bypass.",
        whenAvoid = "No lo uses como EQ principal: la vía canónica es FUSIÓN · ARMONÍA."
    )
    val adaptExciter = SpecInfo(
        title = "Motor adaptativo · Exciter (vía legacy)",
        what = "Exciter de la vía adaptativa.",
        purpose = "Añadir presencia y brillo percibidos.",
        whenUse = "Solo en modo manual.",
        whenAvoid = "No lo uses como exciter principal: la vía canónica es FUSIÓN · PULSO."
    )
    val adaptWidth = SpecInfo(
        title = "Motor adaptativo · Ancho estéreo (vía legacy)",
        what = "Ancho estéreo de la vía adaptativa (0–2).",
        purpose = "Ensanchar la imagen sin mover el centro.",
        whenUse = "Solo en modo manual.",
        whenAvoid = "No lo uses como ancho principal: la vía canónica es FUSIÓN · ORBE Ancho."
    )
    val adaptMaster = SpecInfo(
        title = "Motor adaptativo · Ganancia master (vía legacy)",
        what = "Ganancia master de la vía adaptativa (0.1–2×).",
        purpose = "Subir o bajar todo desde la vía adaptativa.",
        whenUse = "Solo en modo manual; si algo distorsiona, baja aquí.",
        whenAvoid = "No la confundas con el MASTER dB de CONTROL: son rutas distintas."
    )

    // ── Re-señalización A.5 (5 EJES, 2026-11-30) ────────────────────
    // Ejes experimentales: el código no fija nivel recomendable ni estado
    // ON/OFF recomendado para ninguno (mapa §A.5). Todas las entradas
    // plainLabelFor llevan null + motivo (no se inventa).
    val axis1Lattice = SpecInfo(
        title = "Eje 1 · Celosía deformada",
        what = "La celosía deformada: invierte lo que el altavoz deforma (su excursión Bl(x)).",
        purpose = "Quitarle al altavoz su distorsión propia antes de que suene.",
        whenUse = "Solo si sabes que tu altavoz lo necesita; es un eje experimental.",
        whenAvoid = "No lo enciendas para 'más limpieza' sin comparar: cambia la física del altavoz."
    )
    val axis1BlDrive = SpecInfo(
        title = "Eje 1 · Compensación Bl(x)",
        what = "Cuánto compensa la no-linealidad del motor del altavoz (Bl(x)), de 0 a 100%.",
        purpose = "Enderezar la excursión del cono.",
        whenUse = "Con el eje 1 encendido; súbelo poco a poco.",
        whenAvoid = "No lo pongas al 100% sin escuchar: una compensación pasada deforma al revés."
    )
    val axis1Lambda = SpecInfo(
        title = "Eje 1 · Factor Bark λ",
        what = "Factor de deformación del filtro alopaso en escala Bark (λ, 0.50–0.85).",
        purpose = "Ajustar cuánto se deforma la celosía por frecuencia.",
        whenUse = "Con el eje 1 encendido.",
        whenAvoid = "No lo muevas sin la telemetría BARK λ(SR) delante: es un ajuste fino."
    )
    val axis1Chirp = SpecInfo(
        title = "Eje 1 · Micro-Chirp",
        what = "Un micro-chirp de −78 dBFS que se inyecta en los silencios (17.5–19 kHz).",
        purpose = "Mantener el sistema despierto en los silencios para medirlo.",
        whenUse = "Solo con el eje 1 encendido y si sabes para qué es el chirp.",
        whenAvoid = "No lo enciendas por curiosidad: es una señal de medición, no un efecto."
    )
    val axis2Cvnn = SpecInfo(
        title = "Eje 2 · Transarmónico CVNN+DDSP",
        what = "Síntesis transarmónica con red neuronal compleja (CVNN) + DDSP.",
        purpose = "Recrear armónicos coherentes en fase (k=2,3) por encima de 16 kHz.",
        whenUse = "Solo si escuchas contenido con armónicos altos; es un eje experimental.",
        whenAvoid = "No lo enciendas para 'más aire' sin comparar: añade síntesis, no grabación."
    )
    val axis2Gain = SpecInfo(
        title = "Eje 2 · Ganancia transarmónica",
        what = "Ganancia de los armónicos transarmónicos coherentes en fase (k=2,3).",
        purpose = "Cuánto de esa síntesis se mezcla.",
        whenUse = "Con el eje 2 encendido.",
        whenAvoid = "No la subas al 100% sin escuchar: los armónicos sintetizados se notan."
    )
    val axis2Imd = SpecInfo(
        title = "Eje 2 · Cancelación IMD",
        what = "Cancelación destructiva de la distorsión de intermodulación (Volterra 2º orden).",
        purpose = "Quitar la IMD que genera el propio sistema.",
        whenUse = "Con el eje 2 encendido.",
        whenAvoid = "No la subas esperando limpiar una grabación sucia: cancela la IMD del sistema, no la de la mezcla."
    )
    val axis2Tape = SpecInfo(
        title = "Eje 2 · Histéresis de cinta",
        what = "Histéresis magnética de cinta de 2 pulgadas (modelo Jiles-Atherton RK2).",
        purpose = "Darle a la señal el carácter de la cinta magnética.",
        whenUse = "Con el eje 2 encendido; si buscas color analógico.",
        whenAvoid = "No lo subas para 'calidez' sin comparar: es un modelo físico, no un preset."
    )
    val axis3Snn = SpecInfo(
        title = "Eje 3 · SNN-HOA Upmixer",
        what = "Upmixer SNN-HOA: separa la mezcla con una red de neuronas de pulsos y la reparte en 16 canales esféricos (HOA 4º orden).",
        purpose = "Crear campo espacial desde el estéreo con eventos, no con muestras.",
        whenUse = "Solo si quieres upmix por eventos; es un eje experimental.",
        whenAvoid = "No lo enciendas con el upmixer HOA de FUSIÓN a la vez sin comparar: son dos upmixers."
    )
    val axis3Immersivity = SpecInfo(
        title = "Eje 3 · Inmersividad HOA",
        what = "Cuánta inmersividad binaural esférica (HOA 4º orden) se mezcla.",
        purpose = "Abrir la escena esférica del upmixer SNN.",
        whenUse = "Con el eje 3 encendido.",
        whenAvoid = "No la subas al 100% sin escuchar: la escena se puede volver difusa."
    )
    val axis3Threshold = SpecInfo(
        title = "Eje 3 · Umbral LIF (V_th)",
        what = "Umbral de potencial de membrana de las neuronas LIF (V_th, 0.15–1.50 V).",
        purpose = "Decir cuándo dispara cada neurona de pulsos.",
        whenUse = "Con el eje 3 encendido.",
        whenAvoid = "No lo toques sin mirar los PULSOS LIF: es el ajuste fino de la red."
    )
    val axis3Sched = SpecInfo(
        title = "Eje 3 · Hilo RT SCHED_FIFO",
        what = "Sube el hilo SNN a SCHED_FIFO con prioridad 85 (tiempo real).",
        purpose = "Que la red de pulsos nunca se quede sin CPU.",
        whenUse = "Solo con el eje 3 encendido y si el sistema lo permite.",
        whenAvoid = "No lo actives en un teléfono cargado: un hilo de tiempo real con prioridad 85 no perdona."
    )
    val axis4Pinna = SpecInfo(
        title = "Eje 4 · Pinna Manifold (INR)",
        what = "Modelo de tu oreja (Pinna Manifold INR): una red que aprende tu pabellón y sintetiza un FIR de 32 taps.",
        purpose = "Hacer la HRTF a tu medida, no KEMAR.",
        whenUse = "Con audífonos y tras calibrar las tres latentes (z₀, z₁, z₂).",
        whenAvoid = "No lo enciendas sin calibrar: sin tus medidas, el modelo no es tuyo."
    )
    val axis4Wet = SpecInfo(
        title = "Eje 4 · Mezcla wet/dry FIR",
        what = "Mezcla seco/procesado del filtro FIR personalizado de tu oreja.",
        purpose = "Cuánto de tu FIR se oye frente al sonido sin filtrar.",
        whenUse = "Con el eje 4 encendido y calibrado.",
        whenAvoid = "No lo pongas al 100% sin comparar: el FIR cambia el timbre."
    )
    val axis4Concha = SpecInfo(
        title = "Eje 4 · Concha cavum (z₀)",
        what = "Profundidad de tu concha (cavum) como coordenada latente z₀ (−1..1).",
        purpose = "Decirle al modelo lo honda que es tu oreja.",
        whenUse = "Al calibrar el eje 4; mide tu oreja, no inventes el número.",
        whenAvoid = "No la muevas a ciegas: es una medida antropométrica, no un gusto."
    )
    val axis4Helix = SpecInfo(
        title = "Eje 4 · Hélix/anti-hélix (z₁)",
        what = "Curvatura de tu hélix/anti-hélix como coordenada latente z₁ (−1..1).",
        purpose = "Decirle al modelo la forma de tu oreja.",
        whenUse = "Al calibrar el eje 4.",
        whenAvoid = "No la muevas a ciegas: es una medida, no un gusto."
    )
    val axis4Width = SpecInfo(
        title = "Eje 4 · Ancho interaural (z₂)",
        what = "Ancho interaural de tu cabeza como coordenada latente z₂ (−1..1).",
        purpose = "Decirle al modelo lo ancha que es tu cabeza.",
        whenUse = "Al calibrar el eje 4.",
        whenAvoid = "No la muevas a ciegas: es una medida, no un gusto."
    )
    val axis5Farrow = SpecInfo(
        title = "Eje 5 · Farrow MSO",
        what = "Alineación de fase interaural MSO con filtro Farrow de 5º orden + arbitraje de memoria compartida (SHM).",
        purpose = "Alinear la fase entre oídos con retardo sub-nanosegundo.",
        whenUse = "Solo si sabes qué es el MSO; es un eje experimental.",
        whenAvoid = "No lo enciendas por curiosidad: toca la fase interaural, lo más delicado del estéreo."
    )
    val axis5Mso = SpecInfo(
        title = "Eje 5 · Alineación MSO",
        what = "Retardo interaural MSO en nanosegundos (−50000..+50000 ns).",
        purpose = "Mover la fase entre oídos con precisión fina.",
        whenUse = "Con el eje 5 encendido.",
        whenAvoid = "No lo muevas a lo loco: nanosegundos mal puestos descentran la imagen."
    )
    val axis5Ebpf = SpecInfo(
        title = "Eje 5 · Bypass eBPF/XDP",
        what = "Bypass del kernel eBPF/XDP: el audio va directo al HAL sin pasar por AudioFlinger.",
        purpose = "Saltarse el mezclador de Android para ir directo al hardware.",
        whenUse = "Solo si sabes lo que es eBPF y tu kernel lo soporta.",
        whenAvoid = "No lo actives sin saberlo: sin AudioFlinger no hay mezcla del sistema."
    )

    // ── Re-señalización A.6 (FÍSICA NUEVA, 2026-11-30) ─────────────
    // SIN DEFINIR en los 22 del mapa (§A.6): los defaults son aproximados,
    // no medidos (NewPhysicsV3ControlCard.kt:84). La Ganancia de etapa dice
    // cut-only en la tarjeta pero el rango permite +6 dB (discrepancia §B.5).
    // El selector RIR es fila extra de la tabla A.6 (fuera del conteo 22).
    val npMaster = SpecInfo(
        title = "Física Nueva · Interruptor maestro",
        what = "El interruptor que enciende o apaga toda la Física Nueva (Ω·Σ·LGN·GENEZY).",
        purpose = "Activar la física nueva completa.",
        whenUse = "Cuando quieras probar la Física Nueva.",
        whenAvoid = "Si suena raro, apágalo: con amount 0 es bypass bit-exacto."
    )
    val npMasterMix = SpecInfo(
        title = "Física Nueva · Mezcla Maestra",
        what = "Cuánta Física Nueva se mezcla (0–1.5).",
        purpose = "El volumen general de toda la física nueva.",
        whenUse = "Con el maestro encendido; súbelo poco a poco.",
        whenAvoid = "No la subas a 1.5 sin escuchar: por encima de 1.0 refuerza."
    )
    val npLgn = SpecInfo(
        title = "Física Nueva · LGN 3D Pinna",
        what = "Mezcla del modelo LGN 3D de tu oreja (0–1).",
        purpose = "Añadir la forma 3D de tu oreja al sonido.",
        whenUse = "Con audífonos.",
        whenAvoid = "Con bocinas no hace nada útil: la pinna es de audífonos."
    )
    val npBright = SpecInfo(
        title = "Física Nueva · Amortiguación Bright-Spot",
        what = "Cuánto se amortigua el punto brillante (0–1).",
        purpose = "Suavizar el punto donde el sonido se concentra demasiado.",
        whenUse = "Con audífonos, si un punto suena chillón.",
        whenAvoid = "No la subas si no hay punto brillante: amortigua algo que no molesta."
    )
    val npTorso = SpecInfo(
        title = "Física Nueva · Eco de Torso",
        what = "Mezcla del eco de tu torso (retardo torso, 0–0.5).",
        purpose = "Añadir el rebote del sonido en tu propio cuerpo.",
        whenUse = "Con audífonos, para que el sonido no flote en el aire.",
        whenAvoid = "Con bocinas no hace nada útil: el torso ya está en la sala."
    )
    val npAzimuth = SpecInfo(
        title = "Física Nueva · Azimut Ω",
        what = "Hacia dónde se oye la fuente: izquierda/derecha, −180..180°.",
        purpose = "Mover la fuente en el plano horizontal.",
        whenUse = "Con audífonos, para colocar la fuente donde quieras.",
        whenAvoid = "No lo muevas para 'centrar': el centro es 0°; si suena descentrado, el problema es otro."
    )
    val npElevation = SpecInfo(
        title = "Física Nueva · Elevación Ω",
        what = "Hacia dónde se oye la fuente: arriba/abajo, −40..70°.",
        purpose = "Mover la fuente en altura.",
        whenUse = "Con audífonos, para colocar la fuente en altura.",
        whenAvoid = "No la subas buscando 'aire': la altura no es brillo."
    )
    val npBoost = SpecInfo(
        title = "Física Nueva · Tope de Refuerzo Ω",
        what = "El máximo refuerzo permitido (0–9 dB).",
        purpose = "Ponerle un tope a lo que la física nueva puede reforzar.",
        whenUse = "Siempre que la Física Nueva esté activa: es el seguro.",
        whenAvoid = "No lo pongas en 9 dB sin escuchar: un tope alto deja reforzar demasiado."
    )
    val npAir = SpecInfo(
        title = "Física Nueva · Compensación de Aire",
        what = "Cuánto se compensa la absorción del aire (0–1).",
        purpose = "Devolverle al sonido lo que el aire se come en distancia.",
        whenUse = "Con bocinas y distancia larga.",
        whenAvoid = "De cerca no hace falta: el aire apenas absorbe a 3 m."
    )
    val npHeadRadius = SpecInfo(
        title = "Física Nueva · Radio Cabeza Personal",
        what = "El radio de tu cabeza en metros (0.065–0.115 m).",
        purpose = "Decirle al motor lo grande que es tu cabeza para calcular los tiempos.",
        whenUse = "Solo si lo mediste; la vía canónica es MEDIR CABEZA.",
        whenAvoid = "No lo muevas a ojo: es una medida, y esta es la segunda vía (legacy, §B.2)."
    )
    val npHarman = SpecInfo(
        title = "Física Nueva · Ω Firma Élite Harman2018",
        what = "Mezcla de la curva objetivo Harman 2018 (0–1).",
        purpose = "Acercar el timbre a la curva que prefiere la mayoría.",
        whenUse = "Si quieres un timbre de referencia probado.",
        whenAvoid = "No la subas al 100% si tu sala ya suena bien: la curva es un promedio, no tu sala."
    )
    val npXtc = SpecInfo(
        title = "Física Nueva · Pre-Compensación Diafonía Ec.7",
        what = "Cuánto se pre-compensa la diafonía entre bocinas (0–1.5).",
        purpose = "Quitarle a cada bocina lo que le llega de la otra (XTC, tercera vía).",
        whenUse = "Con bocinas 2.0+, si el estéreo se oye estrecho.",
        whenAvoid = "No la subas a 1.5 sin escuchar: una XTC pasada vacía el centro."
    )
    val npSigmaDist = SpecInfo(
        title = "Física Nueva · Σ Distancia / Escala",
        what = "La distancia/escala del modelo Σ (0.15–5.0 m).",
        purpose = "Decirle al motor a qué distancia está la fuente.",
        whenUse = "Si la fuente suena demasiado cerca o lejos.",
        whenAvoid = "No la muevas para 'más escena': es una distancia, no un efecto."
    )
    val npSpl = SpecInfo(
        title = "Física Nueva · Σ Nivel SPL Estimado",
        what = "El nivel estimado en dB (65–115 dB).",
        purpose = "Decirle al motor lo fuerte que suena para ajustar lo que depende del nivel.",
        whenUse = "Si el nivel real cambia mucho.",
        whenAvoid = "Es estimado, no medido: no lo uses como medidor de dB."
    )
    val npVolterra = SpecInfo(
        title = "Física Nueva · Genezi Volterra Laguerre H2",
        what = "Mezcla del modelo Volterra-Laguerre H2 del Genezi (0–1).",
        purpose = "Compensar la distorsión de 2º orden de tu Genezi.",
        whenUse = "Con el Genezi; si está medido (K2: MEDIDO) mejor.",
        whenAvoid = "Sin kernel es identidad: si dice K2: IDENTIDAD, el slider no hace nada."
    )
    val npFreeEnergy = SpecInfo(
        title = "Física Nueva · Lazo F",
        what = "Mezcla de la heurística de energía libre (MOC + onsets, 0–1).",
        purpose = "Que el motor anticipe los ataques (onsets) y ajuste.",
        whenUse = "Con la Física Nueva activa.",
        whenAvoid = "No la subas buscando 'más pegada': es una heurística, no un compresor."
    )
    val v3StageSwitch = SpecInfo(
        title = "V3 · Etapa sub-graves",
        what = "El interruptor de cada etapa de sub-graves modal (5 editables; la 0 es automática).",
        purpose = "Encender o apagar esa etapa del modal.",
        whenUse = "Si esa frecuencia modal molesta en tu sala.",
        whenAvoid = "No apagues todas: los sub-graves modales son la corrección de tu sala."
    )
    val v3StageFreq = SpecInfo(
        title = "V3 · Frecuencia de etapa",
        what = "La frecuencia de la etapa (15–120 Hz).",
        purpose = "Decir en qué frecuencia actúa la etapa.",
        whenUse = "Si el modo de tu sala no está en la frecuencia del default.",
        whenAvoid = "No la muevas sin medir: los modos se calculan con f = c/2L de tu sala."
    )
    val v3StageQ = SpecInfo(
        title = "V3 · Q de etapa",
        what = "Lo estrecha que es la etapa (Q 0.3–18).",
        purpose = "Decir si la etapa actúa en una franja estrecha o ancha.",
        whenUse = "Si el modo es muy puntual (Q alta) o ancho (Q baja).",
        whenAvoid = "No la subas a 18 sin medir: una Q altísima solo pica una frecuencia."
    )
    val v3StageGain = SpecInfo(
        title = "V3 · Ganancia de etapa",
        what = "Cuánto se corta (o se sube) esa frecuencia (−12..+6 dB).",
        purpose = "Bajar el modo que resuena en tu sala.",
        whenUse = "Si un modo retumba: corta solo lo que molesta.",
        whenAvoid = "La tarjeta dice cut-only, pero el rango permite +6 dB: no subas nunca, solo corta (discrepancia §B.5)."
    )
    val v3TailMix = SpecInfo(
        title = "V3 · Mezcla de cola",
        what = "Cuánta cola de sala (RIR real) se mezcla (0–1).",
        purpose = "Añadir la reverberación medida de una sala real.",
        whenUse = "Con bocinas, si quieres cola de sala real en vez de sintética.",
        whenAvoid = "No la subas al 100% sin escuchar: la cola se come la claridad."
    )
    val v3H3Mix = SpecInfo(
        title = "V3 · Mezcla H3",
        what = "Mezcla del Klippel H3 + térmica de bobina (0–1).",
        purpose = "Compensar la distorsión de 3er orden y el calentamiento de la bobina.",
        whenUse = "Con bocinas y volumen alto, si la bobina se calienta.",
        whenAvoid = "Con audífonos la térmica está en espera: el slider no hace nada."
    )
    val v3RirSelector = SpecInfo(
        title = "V3 · Selector RIR",
        what = "Elegir la sala real (de 200 habitaciones medidas) cuya cola se oye.",
        purpose = "Ponerle a tu música la cola de una sala real concreta.",
        whenUse = "Con la mezcla de cola subida; la sala de Esse es rir_0101.",
        whenAvoid = "No cambies de sala en cada canción: cada sala suena distinto."
    )

    // ── Re-señalización A.7 (SOFA/AF/RIR/SAF, 2026-11-30) ──────────
    // TODAS SIN DEFINIR (§A.7). Los botones de acción (APLICAR SUJETO,
    // RELOAD HRTF, feedback SAF, ITERAR, RESETEAR, dataset RIR) quedan fuera.
    val sofaHrtfMix = SpecInfo(
        title = "SOFA · Intensidad de mezcla HRTF",
        what = "Cuánta HRTF medida (SOFA) se mezcla en el sonido (0–100%).",
        purpose = "Ponerle a cada oído su parte de la sala medida.",
        whenUse = "Con audífonos y un sujeto HRTF cargado.",
        whenAvoid = "Sin dataset HRTF cargado, el slider no hace nada."
    )
    val rirToggle = SpecInfo(
        title = "RIR · Convolución de sala",
        what = "La convolución de sala: la reverberación medida de una sala real.",
        purpose = "Ponerle a la música la cola de una sala de verdad.",
        whenUse = "Con bocinas, si quieres reverberación real en vez de sintética.",
        whenAvoid = "Sin dataset RIR cargado, no hay sala que convolver: primero carga el dataset."
    )
    val rirRoomSize = SpecInfo(
        title = "RIR · Tamaño de sala",
        what = "El tamaño de la sala RIR (3–40 m).",
        purpose = "Elegir si la sala suena pequeña o grande.",
        whenUse = "Con la convolución de sala activa.",
        whenAvoid = "No lo muevas para 'más eco': el tamaño no es la cantidad de eco."
    )
    val rirWet = SpecInfo(
        title = "RIR · Mezcla Dry/Wet",
        what = "Cuánta reverberación se mezcla frente al sonido seco (0–100%).",
        purpose = "Decir cuánto de sala se oye.",
        whenUse = "Con la convolución de sala activa.",
        whenAvoid = "No la subas al 100%: sin seco no se entiende nada."
    )
    val safToggle = SpecInfo(
        title = "SAF · Motor SAF Activo",
        what = "El motor SAF: un optimizador que ajusta el sonido solo, por gradiente.",
        purpose = "Dejar que el sistema busque solo el mejor ajuste.",
        whenUse = "Si quieres que el sistema se auto-ajuste mientras escuchas.",
        whenAvoid = "No lo enciendas y lo apagues a cada rato: el optimizador necesita iteraciones para converger."
    )
    val safQ = SpecInfo(
        title = "SAF · Intensidad de modificación (q)",
        what = "La intensidad de modificación del parámetro latente q (0–1).",
        purpose = "Cuánto deja el SAF cambiar el sonido en cada paso.",
        whenUse = "Con el motor SAF activo.",
        whenAvoid = "No la subas al máximo: un paso demasiado grande no converge."
    )
    val hybridToggle = SpecInfo(
        title = "Híbrido · Renderizador Híbrido Magistral",
        what = "El renderizador híbrido magistral: VBAP 3D + Ambisonics + HRTF KEMAR de 128 taps + sala Schroeder/Moorer.",
        purpose = "Renderizar el sonido en 3D con todo a la vez.",
        whenUse = "Si quieres el render 3D completo.",
        whenAvoid = "No lo enciendas con la HRTF SOFA a la vez sin comparar: son dos renderizadores binaurales."
    )
    val hybridBinaural = SpecInfo(
        title = "Híbrido · Mezcla Binaural HRTF",
        what = "Cuánta HRTF binaural se mezcla en el render híbrido (0–100%).",
        purpose = "Decir cuánto de audífonos lleva el render 3D.",
        whenUse = "Con el híbrido activo y audífonos.",
        whenAvoid = "Con bocinas no hace nada útil: lo binaural es de audífonos."
    )
    val hybridAzimuth = SpecInfo(
        title = "Híbrido · Azimut Virtual 3D",
        what = "El azimut virtual 3D del render híbrido (5–90°).",
        purpose = "Colocar la fuente virtual a la izquierda o a la derecha.",
        whenUse = "Con el híbrido activo y audífonos.",
        whenAvoid = "No lo muevas para 'centrar': el centro no es un azimut de 5–90°."
    )
    val hybridElevation = SpecInfo(
        title = "Híbrido · Elevación Virtual 3D",
        what = "La elevación virtual 3D del render híbrido (−45..45°).",
        purpose = "Colocar la fuente virtual arriba o abajo.",
        whenUse = "Con el híbrido activo y audífonos.",
        whenAvoid = "No la muevas buscando 'aire': la altura no es brillo."
    )
    val hybridRoomSize = SpecInfo(
        title = "Híbrido · Tamaño Sala Schroeder/Moorer",
        what = "El tamaño de la sala Schroeder/Moorer del render híbrido (0.1–1).",
        purpose = "Decir lo grande que suena la sala híbrida.",
        whenUse = "Con el híbrido activo y bocinas.",
        whenAvoid = "No lo muevas para 'más eco': el tamaño no es la cantidad de eco."
    )
    val hybridRoomWet = SpecInfo(
        title = "Híbrido · Mezcla Sala Híbrida (Wet)",
        what = "Cuánta sala híbrida (wet) se mezcla (0–60%).",
        purpose = "Decir cuánta reverberación híbrida se oye.",
        whenUse = "Con el híbrido activo y bocinas.",
        whenAvoid = "No la subas al 60% sin escuchar: la sala se come la claridad."
    )

    // ── Re-señalización A.8 (WFS, 2026-11-30) ──────────────────────
    // TODAS SIN DEFINIR (§A.8). La posición del oyente es la medida real
    // del asiento, no un valor fijo recomendable. Las 5 fichas 4D se
    // reutilizan en A.10 (FourDPredictionPanel es el canónico; WFS es el
    // duplicado legacy, mapa §B.2).
    val wfsX = SpecInfo(
        title = "WFS · Oyente X",
        what = "Dónde está tu cabeza a lo ancho de la sala (0–3.5 m).",
        purpose = "Decirle al sistema si tu asiento queda a la izquierda o a la derecha del centro.",
        whenUse = "Si tu asiento queda desplazado del centro.",
        whenAvoid = "Si escuchas centrado, déjalo en 1.75 m: el nivel es tu posición real, no un gusto."
    )
    val wfsY = SpecInfo(
        title = "WFS · Oyente Y (altura)",
        what = "A qué altura están tus oídos (0–3.5 m).",
        purpose = "Decirle al sistema la altura de referencia de los altavoces virtuales.",
        whenUse = "Si tus oídos quedan muy por encima o por debajo de los altavoces.",
        whenAvoid = "En audífonos, la altura la manda el HRTF, no este control."
    )
    val wfsZ = SpecInfo(
        title = "WFS · Oyente Z (distancia)",
        what = "A qué distancia estás del frente de la sala (0–7 m).",
        purpose = "Situar el punto de escucha entre el frente y el fondo.",
        whenUse = "Si conoces la distancia real asiento–frente.",
        whenAvoid = "Si no conoces la distancia, usa el preset 7ch."
    )
    val wfsYaw = SpecInfo(
        title = "WFS · Orientación (yaw)",
        what = "Hacia dónde miras: el giro horizontal (0–360°).",
        purpose = "Girar el marco de referencia si escuchas mirando hacia un lado.",
        whenUse = "Si escuchas mirando hacia un lado.",
        whenAvoid = "Si miras al frente, déjalo en 0°."
    )
    val wfs4dOn = SpecInfo(
        title = "WFS · Campo 4D",
        what = "El campo 4D: un campo anticipado que prepara el sonido antes de que llegue.",
        purpose = "Activar el campo 4D.",
        whenUse = "Si quieres probar el campo anticipado.",
        whenAvoid = "No lo enciendas esperando una mejora audible verificada: aplicar no equivale a mejorar."
    )
    val wfs4dDepth = SpecInfo(
        title = "WFS · Profundidad 4D",
        what = "La profundidad del campo 4D (0–1).",
        purpose = "Cuánto campo anticipado se mezcla.",
        whenUse = "Con el 4D activo.",
        whenAvoid = "No la subas al 100% sin escuchar: es un campo experimental."
    )
    val wfs4dLead = SpecInfo(
        title = "WFS · Antelación 4D (lead)",
        what = "La antelación del campo 4D (5–10 ms).",
        purpose = "Cuánto antes se abre el campo.",
        whenUse = "Con el 4D activo.",
        whenAvoid = "No la muevas sin escuchar: milisegundos de más descentran el campo."
    )
    val wfs4dArc = SpecInfo(
        title = "WFS · Arco 4D",
        what = "El arco narrativo del 4D.",
        purpose = "Activar el arco que sigue la narrativa de la música.",
        whenUse = "Con el 4D activo.",
        whenAvoid = "No lo enciendas sin el 4D: el arco es parte del campo."
    )
    val wfs4dArcDepth = SpecInfo(
        title = "WFS · Profundidad del arco 4D",
        what = "La profundidad del arco narrativo (0–1).",
        purpose = "Cuánto arco se mezcla.",
        whenUse = "Con el arco activo.",
        whenAvoid = "No la subas sin escuchar: es un campo experimental."
    )

    // ── Re-señalización A.9 (MI SALA / MI EQUIPO, 2026-11-30) ───────
    // 5 SIN DEFINIR (§A.9: phon ×2, satélites, HiRes ×2) + 6 con nivel
    // definido en el mapa (ON/OFF, Estéreo 2.0). El botón APLICAR y los
    // botones de navegación (RIR·SAF·SOFA, GRABAR BARRIDO, AUDIO HI-RES,
    // CAMBIAR SALIDA) quedan fuera. Los dos desplegables Hi-Res (frecuencia
    // y profundidad) comparten una ficha: el mapa los cuenta como una fila.
    val isoNael = SpecInfo(
        title = "ISO 226 · NAEL",
        what = "La compensación de sonoridad a volumen bajo (ISO 226 / NAEL).",
        purpose = "Que a volumen bajo no se pierdan los graves ni los agudos.",
        whenUse = "Siempre: es la compensación de escucha a bajo volumen.",
        whenAvoid = "No la apagues para 'oír plano': a bajo volumen el oído no oye plano."
    )
    val isoListenPhon = SpecInfo(
        title = "ISO 226 · Nivel de escucha (phon)",
        what = "El nivel al que escuchas, en phon (40–85).",
        purpose = "Decirle al calibrador lo fuerte que suena en tus oídos.",
        whenUse = "Al calibrar, con el volumen que usas de verdad.",
        whenAvoid = "No lo pongas al azar: es tu nivel real de escucha, no un gusto."
    )
    val isoRefPhon = SpecInfo(
        title = "ISO 226 · Nivel de referencia (phon)",
        what = "El nivel de referencia de la calibración, en phon (70–90).",
        purpose = "Decir contra qué nivel se calcula la compensación.",
        whenUse = "Al calibrar (80 phon = estudio, 85 phon = broadcast).",
        whenAvoid = "No lo muevas sin saber qué es el nivel de referencia."
    )
    val spkLineOut = SpecInfo(
        title = "Mi equipo · DAC → Genezi",
        what = "Declarar que el DAC va por línea estéreo al Sony Genezi.",
        purpose = "Decirle a IVANNA que la salida es el equipo estéreo, no audífonos.",
        whenUse = "Con el DAC USB al Genezi.",
        whenAvoid = "Con audífonos en el mismo DAC, apágalo: Android no distingue la carga."
    )
    val spkMode = SpecInfo(
        title = "Mi equipo · Estéreo / Surround",
        what = "Declarar si la disposición es Estéreo (2.0) o Surround.",
        purpose = "Decirle al motor cuántas bocinas hay y cómo se reparten.",
        whenUse = "Con el Genezi, Estéreo (2.0): 2 frontales + 2 satélites que duplican + sub.",
        whenAvoid = "No elijas Surround con el Genezi: no hay 5 canales PCM discretos."
    )
    val spkSatellites = SpecInfo(
        title = "Mi equipo · Bocinas sin subwoofer",
        what = "Cuántas bocinas sin subwoofer se declaran (2–8).",
        purpose = "Decirle al motor el conteo de bocinas.",
        whenUse = "Solo en modo Surround.",
        whenAvoid = "En Estéreo (2.0) no se toca: el conteo solo matiza el ancho, no crea canales."
    )
    val spkSubwoofer = SpecInfo(
        title = "Mi equipo · Subwoofer",
        what = "Declarar que el equipo tiene subwoofer activo.",
        purpose = "Decirle al motor que hay sub.",
        whenUse = "Si el equipo tiene sub activo.",
        whenAvoid = "El switch solo lo declara: el sub es un botón físico del Genezi."
    )
    val genezyProfile = SpecInfo(
        title = "Genezi · Perfil como referencia espacial",
        what = "Usar el perfil físico del Genezi MHC-PZ1D como referencia espacial.",
        purpose = "Aplicar el ajuste de anchura del Genezi (hasta +8%).",
        whenUse = "Con el Genezi.",
        whenAvoid = "Sin Genezi no hace nada: el perfil es de ese equipo."
    )
    val genezyLateral = SpecInfo(
        title = "Genezi · Extensión lateral de satélites",
        what = "La extensión lateral de satélites L/R del Genezi.",
        purpose = "Abrir la anchura con los satélites laterales.",
        whenUse = "Con el Genezi y el perfil activo.",
        whenAvoid = "No la apagues sin comparar: es el default del perfil."
    )
    val hiresReinject = SpecInfo(
        title = "Hi-Res · Reinyectar 192 kHz",
        what = "Reinyectar la pista a 192 kHz (Ruta A).",
        purpose = "Subir la pista de salida a la tasa del DAC USB.",
        whenUse = "Solo con DAC USB que anuncie más de 48 kHz.",
        whenAvoid = "No lo enciendas sin DAC: sin DAC sigue a 48 kHz; y no crea información nueva (la fuente llega a 48 kHz)."
    )
    val hiresRateDepth = SpecInfo(
        title = "Hi-Res · Frecuencia y profundidad",
        what = "Elegir la frecuencia de muestreo (16–384 kHz) y la profundidad (bits).",
        purpose = "Decir a qué tasa y con cuántos bits sale el audio.",
        whenUse = "Con USB-DAC para 384 kHz/32-bit bit-perfect; por Bluetooth manda el codec A2DP.",
        whenAvoid = "No elijas 384 kHz esperando más calidad en la bocina: la captura por software procesa a 48 kHz fijos."
    )

    // ── Re-señalización A.10 (MÚSICA/INTELIGENCIA/4D/CONSERVACIÓN) ──
    // 18 SIN DEFINIR (§A.10: inteligencia ×8 + 4D ×10) + 6 con nivel
    // definido en el mapa (estilo AUTO −1; conservación OFF/0.0/1.0/0.5/0.82).
    // Los 5 controles 4D duplicados de A.8 reutilizan sus fichas wfs4d*
    // (FourDPredictionPanel es el canónico; WFS el duplicado legacy).
    val miScene = SpecInfo(
        title = "Inteligencia · Reconstrucción de escena",
        what = "La reconstrucción de escena: el sistema identifica qué música suena y reconstruye la escena.",
        purpose = "Que IVANNA sepa si es un concierto, un estudio o una calle.",
        whenUse = "Siempre que quieras que la inteligencia musical actúe.",
        whenAvoid = "No la apagues para 'oír la música tal cual': sin escena, la inteligencia no sabe qué hacer."
    )
    val miStyle = SpecInfo(
        title = "Inteligencia · Arquetipo de escena",
        what = "El arquetipo de escena: 12 estilos que el sistema detecta solo (AUTO) o que fijas tú a mano.",
        purpose = "Decirle al motor qué tipo de música suena.",
        whenUse = "En AUTO casi siempre; a mano solo si el sistema se equivoca de estilo.",
        whenAvoid = "No fijes un estilo a mano y lo olvides: se queda fijo hasta que vuelvas a AUTO."
    )
    val miDereverb = SpecInfo(
        title = "Inteligencia · De-Reverberación Estadística",
        what = "La de-reverberación estadística (Lebart/Habets M5): quita la reverb de la grabación con estadística.",
        purpose = "Limpiar la cola de la grabación para reconstruir la escena.",
        whenUse = "Con bocinas, si la grabación suena embarrada de reverb.",
        whenAvoid = "No la enciendas con grabaciones secas: no hay reverb que quitar."
    )
    val miEarlyRefl = SpecInfo(
        title = "Inteligencia · Reflexiones Tempranas Físicas 3D",
        what = "Las reflexiones tempranas físicas 3D (6 fuentes imagen M7).",
        purpose = "Recrear las primeras reflexiones de una sala real.",
        whenUse = "Con bocinas, si quieres reflexiones de sala física.",
        whenAvoid = "No la enciendas con el RIR de A.7 a la vez sin comparar: son dos salas."
    )
    val miShaper = SpecInfo(
        title = "Inteligencia · Excitador Armónico Chebyshev",
        what = "El excitador armónico polinomial Chebyshev T2+T3 (M9).",
        purpose = "Añadir armónicos pares (triodo) e impares (cinta) con anti-IMD.",
        whenUse = "Si quieres color armónico con control.",
        whenAvoid = "No lo enciendas para 'más calidez' sin comparar: añade armónicos, no grabación."
    )
    val miWfsCouple = SpecInfo(
        title = "Inteligencia · Acoplamiento a WFS",
        what = "El acoplamiento automático a WFS: sincroniza la apertura de campo de ondas y la ganancia armónica con el arquetipo.",
        purpose = "Que el WFS siga al estilo de música.",
        whenUse = "Con WFS y un arquetipo activo.",
        whenAvoid = "No lo enciendas sin WFS: no hay nada que acoplar."
    )
    val miWarmth = SpecInfo(
        title = "Inteligencia · Calidez de usuario",
        what = "La calidez de usuario: el balance entre armónicos pares (T2) e impares (T3).",
        purpose = "Decir cuánta calidez par o impar quieres.",
        whenUse = "Si el balance automático del estilo no te convence.",
        whenAvoid = "No la muevas para 'más graves': la calidez es armónica, no es ecualización."
    )
    val miCeilingGain = SpecInfo(
        title = "Inteligencia · Ganancia inversa máx.",
        what = "El techo de ganancia inversa máxima (maxInvGain, 10–45%).",
        purpose = "Ponerle un tope a cuánto puede limpiar la sala.",
        whenUse = "Si la limpieza de sala suena agresiva.",
        whenAvoid = "No lo subas al 45% sin escuchar: un techo alto deja limpiar demasiado."
    )
    val miCeilingWet = SpecInfo(
        title = "Inteligencia · Wet de proyección máx.",
        what = "El techo de wet de proyección máxima (maxProjWet, 8–40%).",
        purpose = "Ponerle un tope a cuánta proyección 3D se mezcla.",
        whenUse = "Si la proyección 3D suena exagerada.",
        whenAvoid = "No lo subas al 40% sin escuchar: la proyección se puede volver difusa."
    )
    val fdHaptics = SpecInfo(
        title = "4D · Háptica multibanda",
        what = "La háptica multibanda predictiva: el teléfono vibra al ritmo del campo 4D.",
        purpose = "Sentir el golpe antes de oírlo.",
        whenUse = "Con el 4D activo y si quieres sentir la música.",
        whenAvoid = "No la enciendas en una llamada: la vibración es del campo, no una notificación."
    )
    val fdHapticScale = SpecInfo(
        title = "4D · Escala háptica",
        what = "La escala háptica (0–0.85).",
        purpose = "Cuánto vibra el teléfono con el campo.",
        whenUse = "Con la háptica activa.",
        whenAvoid = "No la subas al máximo sin probar: la vibración fuerte cansa."
    )
    val fdCrosstalk = SpecInfo(
        title = "4D · Cancelación transaural",
        what = "La cancelación transaural del 4D: quita la diafonía entre bocinas.",
        purpose = "Que cada oído oiga solo su bocina.",
        whenUse = "Solo con bocinas externas declaradas.",
        whenAvoid = "Sin bocinas externas no hace nada: el propio control lo comprueba."
    )
    val fdLatency = SpecInfo(
        title = "4D · Latencia de salida",
        what = "La latencia de salida del dispositivo (0–40 ms).",
        purpose = "Decirle al motor cuánto tarda en salir el sonido por el altavoz o el DAC.",
        whenUse = "Siempre que uses el 4D: sin este valor el campo llega tarde.",
        whenAvoid = "No la pongas a ojo: es la latencia real de tu salida."
    )
    val fdDosimeter = SpecInfo(
        title = "4D · Calibración dosímetro",
        what = "La calibración del dosímetro (70–145 dB SPL a fondo de escala).",
        purpose = "Decirle al dosímetro a qué nivel está el fondo de escala.",
        whenUse = "Si usas el dosímetro (WHO/NIOSH/OSHA).",
        whenAvoid = "No la muevas sin un medidor: es una calibración, no un volumen."
    )
    val consvOn = SpecInfo(
        title = "Conservación · Árbitro de conservación",
        what = "El árbitro de conservación perceptual: el campo que los 7 operadores respetan.",
        purpose = "Que nada cree energía ni rompa la causalidad.",
        whenUse = "Apagado por defecto (fail-closed): enciéndelo solo si sabes qué es.",
        whenAvoid = "No lo enciendas para 'más seguridad': con amount 0 es bypass bit-exacto."
    )
    val consvAmount = SpecInfo(
        title = "Conservación · Cantidad",
        what = "Cuánto aplica la conservación (0–1).",
        purpose = "Decir cuánto recorta el árbitro.",
        whenUse = "Con el árbitro activo.",
        whenAvoid = "No lo subas al 1.0 sin escuchar: la conservación solo recorta, nunca amplifica."
    )
    val consvEnergyCap = SpecInfo(
        title = "Conservación · Techo de energía",
        what = "El techo de energía por banda (0–1).",
        purpose = "Ponerle un tope a la energía de cada banda.",
        whenUse = "Con el árbitro activo.",
        whenAvoid = "Déjalo en 1.0 si no sabes qué es: 1.0 es sin techo."
    )
    val consvPhaseCoherence = SpecInfo(
        title = "Conservación · Coherencia de fase",
        what = "La coherencia de fase: la suavidad del cambio de ganancia (0–1).",
        purpose = "Que la ganancia cambie sin tirones.",
        whenUse = "Con el árbitro activo.",
        whenAvoid = "No la muevas para 'más suavidad': 0.5 es el default medido."
    )
    val consvInertia = SpecInfo(
        title = "Conservación · Inercia",
        what = "La inercia del estado de campo (0–0.99).",
        purpose = "La continuidad temporal del campo.",
        whenUse = "Con el árbitro activo.",
        whenAvoid = "No la subas a 0.99 sin saberlo: demasiada inercia congela el campo."
    )

    // ── Re-señalización A.11 (FOTOHOLO/COCLEAR/PINNA/CABEZA) ────────
    // 7 SIN DEFINIR (§A.11) + 1 con nivel definido (bypass A/B OFF). Pinna
    // es UNA fila del mapa con 3 sliders: una ficha, 3 bloques. Los botones
    // de HeadMeasureScreen (captura foto, APLICAR, VOLVER AL ESTÁNDAR) son
    // acciones y quedan fuera. Phase7: llamador DSP no trazado en esta fase.
    val fotoholoEnabled = SpecInfo(
        title = "FotoHolo · Modular el ancho estéreo",
        what = "Modular el ancho estéreo con FotoHolo: el ancho sigue al espectro en vivo.",
        purpose = "Que el estéreo se abra y se cierre con la música.",
        whenUse = "Con audífonos.",
        whenAvoid = "Con bocinas no hace nada útil: la modulación de ancho es binaural."
    )
    val fotoholoIntensity = SpecInfo(
        title = "FotoHolo · Intensidad",
        what = "La intensidad de la modulación de ancho (0–100%).",
        purpose = "Cuánto se mueve el ancho con el espectro.",
        whenUse = "Con FotoHolo activo.",
        whenAvoid = "No la subas al 100% sin escuchar: el ancho se puede volver mareante."
    )
    val fotoholoBypass = SpecInfo(
        title = "FotoHolo · Bypass A/B",
        what = "El bypass A/B: oír sin modular para comparar.",
        purpose = "Comparar con y sin FotoHolo.",
        whenUse = "Para A/B: enciéndelo, escucha, apágalo.",
        whenAvoid = "No lo dejes encendido: en bypass FotoHolo no hace nada."
    )
    val fotoholoScene = SpecInfo(
        title = "FotoHolo · Escena",
        what = "La escena FotoHolo: el entorno que se le pone al sonido (estadio, estudio, iglesia…). Cada entorno recuerda sus ajustes: al cambiar de entorno se guardan tus operadores y al volver se restauran tal como los dejaste.",
        purpose = "Elegir en qué entorno suena la música, con sus ajustes guardados.",
        whenUse = "Con FotoHolo activo.",
        whenAvoid = "No cambies de escena en cada canción: cada escena escala el ancho distinto."
    )
    val cochlearEnabled = SpecInfo(
        title = "Coclear · Inversión coclear",
        what = "La inversión biomecánica coclear: descompresión OHC activa.",
        purpose = "Descomprimir lo que la cóclea comprime.",
        whenUse = "Con audífonos, si el sonido suena aplastado.",
        whenAvoid = "No la enciendas por curiosidad: es una inversión biomecánica, no un efecto."
    )
    val cochlearIntensity = SpecInfo(
        title = "Coclear · Intensidad de descompresión",
        what = "La intensidad de la descompresión coclear.",
        purpose = "Cuánto se descomprime.",
        whenUse = "Con la inversión coclear activa.",
        whenAvoid = "No la subas al máximo sin escuchar: demasiada descompresión suena raro."
    )
    val pinnaMetrics = SpecInfo(
        title = "Pinna · Geometría de tu oreja",
        what = "Las medidas de tu oreja: concha (20–45 mm), hélix (50–80 mm) y fosa (15–35 mm).",
        purpose = "Elegir el sujeto HRTF más cercano a tu oreja.",
        whenUse = "Al estrenar audífonos: mide tu oreja y pulsa el botón de aplicar.",
        whenAvoid = "No inventes las medidas: son milímetros reales de tu oreja."
    )
    val phase7Eq = SpecInfo(
        title = "Fase 7 · AutoEQ (Neutralización OEM)",
        what = "El AutoEQ (neutralización OEM): quita el color propio del audífono (HD650) para que el espacial suene como se diseñó.",
        purpose = "Que el HRTF y la sala no hereden el color del audífono.",
        whenUse = "Con el HD650 (u otro perfil, si lo cambias).",
        whenAvoid = "Si usas otro audífono sin su perfil, apágalo. El llamador DSP no se trazó en esta fase (hueco de trazado, no muerto)."
    )

    // ── Re-señalización A.12 (OEM++, 2026-11-30) ────────────────────
    // 7 SIN DEFINIR (§A.12) + 1 con nivel definido (ángulo 0°). Varias vías
    // son duplicados legacy de FUSIÓN (mapa §B.2): Nivel/Tamaño de sala y
    // Anchura/Ángulo duplican SALA VIVA/ORBE; HRTF duplica el modo
    // Audífonos. Difusión es la ÚNICA vía del campo diffuse. Los botones
    // de diagnóstico (modo experto, medir latencia, reset clips) quedan fuera.
    val oemRoomWet = SpecInfo(
        title = "OEM · Nivel de sala",
        what = "El nivel de sala OEM (0–1).",
        purpose = "Cuánta sala se oye en la vía OEM.",
        whenUse = "Con bocinas, si quieres sala por la vía OEM.",
        whenAvoid = "No la subas sin saberlo: este control duplica FUSIÓN · SALA VIVA (legacy, §B.2)."
    )
    val oemRoomSize = SpecInfo(
        title = "OEM · Tamaño de sala",
        what = "El tamaño de sala OEM (RT60 0.1–1.5 s).",
        purpose = "Decir lo grande que suena la sala OEM.",
        whenUse = "Con bocinas.",
        whenAvoid = "No lo muevas para 'más eco': el tamaño no es la cantidad de eco. Duplica FUSIÓN · SALA VIVA."
    )
    val oemDiffuse = SpecInfo(
        title = "OEM · Difusión",
        what = "La difusión del campo OEM (0–1).",
        purpose = "Decir lo difuso que suena el campo.",
        whenUse = "Si el campo suena demasiado directo.",
        whenAvoid = "No la muevas sin escuchar: es la única vía del campo diffuse (FUSIÓN no tiene control)."
    )
    val oemWidth = SpecInfo(
        title = "OEM · Anchura espacial",
        what = "La anchura espacial OEM (0–2×).",
        purpose = "Abrir o cerrar la escena.",
        whenUse = "Si la escena suena estrecha.",
        whenAvoid = "No la subas a 2× sin escuchar: duplica FUSIÓN · ORBE (legacy, §B.2)."
    )
    val oemAngle = SpecInfo(
        title = "OEM · Ángulo de la escena",
        what = "El ángulo de la escena OEM (−180..180°).",
        purpose = "Colocar la escena a la izquierda o a la derecha.",
        whenUse = "Si la escena suena descentrada.",
        whenAvoid = "Déjalo en 0° si escuchas al frente: el centro es 0°."
    )
    val oemHrtf = SpecInfo(
        title = "OEM · HRTF (SOFA)",
        what = "El HRTF OEM (SOFA): activar la HRTF por la vía OEM.",
        purpose = "Encender la HRTF medida.",
        whenUse = "Con audífonos.",
        whenAvoid = "No lo toques sin saberlo: duplica el modo Audífonos de FUSIÓN (legacy, §B.2)."
    )
    val oemAdapt = SpecInfo(
        title = "OEM · Adaptación IA",
        what = "La adaptación IA OEM: el clasificador decide y adapta.",
        purpose = "Que la IA adapte el sonido al contenido.",
        whenUse = "Si quieres que la IA trabaje sola.",
        whenAvoid = "No la enciendas esperando magia: en fallback no adapta nada."
    )
    val oemAux = SpecInfo(
        title = "OEM · Campo auxiliar (MODO AUX)",
        what = "El campo auxiliar OEM (MODO AUX · ALTAVOCES).",
        purpose = "Activar la salida por AUX / amplificador.",
        whenUse = "Con el DAC por AUX al amplificador.",
        whenAvoid = "No lo actives con audífonos: el AUX es para altavoces."
    )

    // ── Re-señalización A.13 (MISCELÁNEA, 2026-11-30) ───────────────
    // 8 SIN DEFINIR (§A.13) + 2 con nivel definido (selector de ruta AUTO;
    // perfil de la banda que se escucha). ABX es UNA fila con 2 sliders:
    // una ficha, 2 bloques. El maestro organismo NO se duplica: ya se hizo
    // en A.2 (OrganismCard). Los sliders de posición de los reproductores
    // (seek) son transporte, no controles DSP: quedan fuera. Corrección al
    // mapa: el slider CMA-ES SÍ llama nativeSetMutationRate en onValueChange.
    val abxScores = SpecInfo(
        title = "ABX · Puntuación (1-10)",
        what = "Puntuar la prueba ABX: localización y externalización (1–10) y naturalidad y fatiga (1–10).",
        purpose = "Decir cuánto te gustó lo que oíste, para el veredicto.",
        whenUse = "Tras cada comparación A/B/X.",
        whenAvoid = "No es un nivel DSP: la puntuación no cambia el sonido, solo va en el veredicto."
    )
    val cmaStepSize = SpecInfo(
        title = "CMA-ES · Step Size (σ)",
        what = "El paso del optimizador CMA-ES (σ, 0.01–0.5).",
        purpose = "Decir lo grande que es cada mutación por generación.",
        whenUse = "En el laboratorio, para calibrar.",
        whenAvoid = "Menor valor = mayor precisión, pero más lento. El mapa decía 'sin efecto directo', pero el slider SÍ llama nativeSetMutationRate en onValueChange (verificado en esta base)."
    )
    val fftFundHz = SpecInfo(
        title = "Osciloscopio · Frecuencia fundamental",
        what = "La frecuencia fundamental del osciloscopio (110–2000 Hz).",
        purpose = "Afinar la visualización del osciloscopio.",
        whenUse = "Solo para ver el osciloscopio afinado.",
        whenAvoid = "No es un control DSP: solo guarda el valor en prefs; ninguna función DSP lo consume (legacy, §B.1). Panel huérfano."
    )
    val mlFatigue = SpecInfo(
        title = "TinyML · Fatigue Index",
        what = "El Fatigue Index: baja el corte de agudos en sesiones largas (19500 − v·3500 Hz).",
        purpose = "Que las sesiones largas no cansen.",
        whenUse = "En sesiones largas.",
        whenAvoid = "No lo subas esperando 'más agudos': baja el corte, no lo sube. Panel huérfano."
    )
    val cogAggressiveness = SpecInfo(
        title = "Cerebro · Agresividad",
        what = "La agresividad del cerebro perceptual (0–100%).",
        purpose = "Decir lo agresivo que es el perfil de decisión.",
        whenUse = "Si quieres que el cerebro decida con más o menos fuerza.",
        whenAvoid = "No es DSP directo: es un perfil de decisión, sin escritura DSP directa verificada."
    )
    val asstOmniRoute = SpecInfo(
        title = "Asistente · OmniRoute",
        what = "Habilitar OmniRoute en el asistente: el cerebro gratis en tu propio servidor.",
        purpose = "Que el asistente use tu gateway OmniRoute.",
        whenUse = "Si tienes tu gateway OmniRoute con el combo ivanna-free.",
        whenAvoid = "Sin gateway, el asistente sigue con Gemini: no lo enciendas por curiosidad."
    )
    val labAutoMeasure = SpecInfo(
        title = "Laboratorio · Auto-medición cada 30s",
        what = "La auto-medición de laboratorio cada 30 segundos.",
        purpose = "Que el laboratorio se mida solo.",
        whenUse = "En el laboratorio, si quieres mediciones continuas.",
        whenAvoid = "El llamador DSP no se trazó en esta fase (hueco de trazado)."
    )
    val navVoiceProtection = SpecInfo(
        title = "Sistema · Voice Protection",
        what = "La protección de voz: protege la voz al cambiar de app.",
        purpose = "Que tu voz no se filtre al cambiar de aplicación.",
        whenUse = "Siempre que quieras proteger tu voz.",
        whenAvoid = "No la apagues sin saberlo: es una protección, no un efecto."
    )
    val routeSelector = SpecInfo(
        title = "Sistema · Selector de ruta",
        what = "Elegir la ruta de audio: AUTO, Ruta A o Ruta B.",
        purpose = "Decir por dónde suena IVANNA.",
        whenUse = "En AUTO casi siempre: el árbitro decide por beacon.",
        whenAvoid = "No fuerces Ruta B sin el módulo: sin daemon no suena."
    )
    val profileSelector = SpecInfo(
        title = "Sistema · Selector de perfil",
        what = "Aplicar un perfil de banda completo: tocar un perfil lo aplica entero.",
        purpose = "Cambiar todo el sonido de una vez, con el perfil de la banda.",
        whenUse = "Un perfil por vez: el de la banda que se escucha.",
        whenAvoid = "No apliques perfiles a ciegas: cada uno cambia ganancia, exciter, EQ y ancho a la vez."
    )

    // ── Etiquetas llanas A.2-A.13 (ui-magistral, SIN CABLEAR) ─────────────
    // Fichas de ui-magistral cuyos controles NO están en la re-señalización
    // de main. Donde el mapa dice SIN DEFINIR, la ficha existe pero su nivel
    // en plainLabelFor() es null ("Nivel: por definir").
    // (Fusionado en el rebase sobre main 5a34d3f: 74 fichas únicas; las 53
    // que ya existían en la re-señalización se conservaron con la versión de main.)

    // ── A.4 MOTOR ADAPTATIVO ──

    val adaptiveMode = SpecInfo(
        title = "Motor adaptativo · Modo",
        what = "Cómo se comporta el motor adaptativo: automático, manual u otro modo.",
        purpose = "Cambiar la forma en que el motor adapta el sonido.",
        whenUse = "El código no fija cuándo conviene cada modo ni un modo recomendado.",
        whenAvoid = "No cambies de modo buscando un sonido mejor sin comparar con bypass."
    )

    val adaptiveVoiceProtection = SpecInfo(
        title = "Protección de voz",
        what = "Protege la voz para que no se pierda entre los efectos.",
        purpose = "Que la voz hablada o cantada se mantenga clara.",
        whenUse = "El código no fija cuándo activarla ni un estado recomendado.",
        whenAvoid = "No la actives por defecto esperando que mejore la música: es protección, no mejora."
    )

    val adaptiveIntensity = SpecInfo(
        title = "Motor adaptativo · Intensidad",
        what = "Cuánto adapta el motor adaptativo, de 0 a 100%.",
        purpose = "Subir o bajar la fuerza de la adaptación.",
        whenUse = "El código no fija una intensidad recomendable.",
        whenAvoid = "No la subas al máximo para «más adaptación»: sin referencia, es a ciegas."
    )

    val adaptiveManual = SpecInfo(
        title = "Motor adaptativo · Modo manual",
        what = "Permite mover los ajustes del motor a mano.",
        purpose = "Ajustar el motor sin que él decida por ti.",
        whenUse = "Para ajustes manuales; el código no fija cuándo conviene.",
        whenAvoid = "No lo enciendas para escuchar normal: en manual el motor deja de ayudarte."
    )

    val adaptiveComp = SpecInfo(
        title = "Motor adaptativo · Umbral / Ratio",
        what = "Umbral y ratio del compresor del motor adaptativo.",
        purpose = "Decir cuándo actúa el compresor y cuánto reduce.",
        whenUse = "El código no fija valores de referencia en esta pantalla.",
        whenAvoid = "No copies los valores de FUSIÓN aquí: es otra vía al mismo efecto y esta pantalla no da referencia."
    )

    val adaptiveAttackRelease = SpecInfo(
        title = "Motor adaptativo · Ataque / Liberación",
        what = "Lo rápido que entra el compresor (ataque) y lo rápido que suelta (liberación).",
        purpose = "Afinar cómo responde el compresor a los golpes de la música.",
        whenUse = "El código no fija valores de referencia.",
        whenAvoid = "No muevas ataque y liberación a la vez: no sabrás cuál cambió el sonido."
    )

    val adaptiveMasterGain = SpecInfo(
        title = "Motor adaptativo · Ganancia master",
        what = "Volumen general del motor adaptativo (vía legacy, distinta del MASTER de CONTROL).",
        purpose = "Subir o bajar todo lo del motor adaptativo.",
        whenUse = "El código no fija un nivel recomendable; no es el mismo MASTER de CONTROL.",
        whenAvoid = "No lo confundas con el MASTER de CONTROL: son rutas distintas."
    )

    val adaptiveCardSpatial = SpecInfo(
        title = "Motor adaptativo · Control espacial (tarjeta)",
        what = "Control espacial de la tarjeta del motor adaptativo (sin montar en ninguna pantalla).",
        purpose = "Mover la espacialidad desde la tarjeta clásica.",
        whenUse = "La tarjeta no está montada en ninguna pantalla; el código no fija un valor recomendable.",
        whenAvoid = "No lo busques en la app: esta tarjeta no tiene llamadores."
    )

    val adaptiveExciter = SpecInfo(
        title = "Motor adaptativo · Exciter",
        what = "Exciter del motor adaptativo (vía legacy, distinta de FUSIÓN).",
        purpose = "Añadir presencia y brillo percibidos.",
        whenUse = "Esta pantalla no fija un nivel de referencia; la vía canónica es FUSIÓN · PULSO.",
        whenAvoid = "No lo uses como vía principal: el canónico es el Exciter de FUSIÓN."
    )

    val adaptiveWidth = SpecInfo(
        title = "Motor adaptativo · Ancho estéreo",
        what = "Ancho estéreo del motor adaptativo (vía legacy).",
        purpose = "Ensanchar la imagen sin mover el centro.",
        whenUse = "Esta pantalla no fija un nivel de referencia; la vía canónica es FUSIÓN.",
        whenAvoid = "No lo uses como vía principal: el canónico es el Ancho de FUSIÓN."
    )

    // ── A.5 5 EJES DE SUPREMACÍA ──

    val axis1WarpedLattice = SpecInfo(
        title = "Eje 1 · Celosía deformada",
        what = "Enciende la celosía deformada del Eje 1 (Warped Lattice).",
        purpose = "Probar la excursión no-lineal del altavoz con su inverso.",
        whenUse = "Eje experimental: el código no fija cuándo conviene ni un estado recomendado.",
        whenAvoid = "No lo enciendas esperando un sonido mejor sin comparar con bypass."
    )

    val axis1MicroChirp = SpecInfo(
        title = "Eje 1 · Micro-Chirp psicoacústico",
        what = "Un chirrido muy bajo (-78 dBFS, 17.5-19 kHz) que marca la escena.",
        purpose = "Ayudar al oído a ubicar la escena sin que se oiga el chirrido.",
        whenUse = "Eje experimental: sin estado recomendado en el código.",
        whenAvoid = "No lo enciendas si oyes un pitido agudo: el chirrido no debería oírse."
    )

    val axis2Transharmonic = SpecInfo(
        title = "Eje 2 · Transarmónico CVNN+DDSP",
        what = "Enciende el transarmónico con red neuronal y síntesis.",
        purpose = "Crear armónicos nuevos coherentes con la música.",
        whenUse = "Eje experimental: sin estado recomendado.",
        whenAvoid = "No lo enciendas esperando «más detalle» sin comparar con bypass."
    )

    val axis2CoherentGain = SpecInfo(
        title = "Eje 2 · Ganancia transarmónica",
        what = "Cuánto armónico nuevo (k=2,3) se suma en fase.",
        purpose = "Dar cuerpo con armónicos que no estaban en la grabación.",
        whenUse = "Eje experimental: sin nivel recomendable.",
        whenAvoid = "No lo subas mucho: los armónicos inventados se oyen artificiales."
    )

    val axis2ImdCancel = SpecInfo(
        title = "Eje 2 · Cancelación destructiva IMD",
        what = "Cuánto se cancela la distorsión entre tonos (Volterra 2o orden).",
        purpose = "Limpiar la mezcla cuando dos notas crean un tercer tono falso.",
        whenUse = "Eje experimental: sin nivel recomendable.",
        whenAvoid = "No lo subas sin comparar: puede comerse parte real de la música."
    )

    val axis2TapeHysteresis = SpecInfo(
        title = "Eje 2 · Histéresis magnética de cinta",
        what = "Cuánta saturación de cinta de 2 pulgadas se imita (Jiles-Atherton).",
        purpose = "Dar el color cálido de la cinta analógica.",
        whenUse = "Eje experimental: sin nivel recomendable.",
        whenAvoid = "No lo subas para «calentar» una mezcla fría: eso lo hace el EQ."
    )

    val axis3SnnHoa = SpecInfo(
        title = "Eje 3 · SNN-HOA Upmixer",
        what = "Enciende el upmixer con red de neuronas de pulsos (SNN) y campo esférico (HOA).",
        purpose = "Repartir el estéreo en un campo 3D con neuronas que disparan como el cerebro.",
        whenUse = "Eje experimental: sin estado recomendado.",
        whenAvoid = "No lo enciendas por defecto: cambia la mezcla que entregó el ingeniero."
    )

    val axis3HoaImmersivity = SpecInfo(
        title = "Eje 3 · Inmersividad binaural HOA",
        what = "Cuánta inmersión esférica (HOA 4o orden) se mezcla para audífonos.",
        purpose = "Envolver la cabeza con la escena en 3D.",
        whenUse = "Eje experimental: sin nivel recomendable; solo con audífonos.",
        whenAvoid = "Con bocinas no hace nada útil: el HOA binaural es para audífonos."
    )

    val axis3Vth = SpecInfo(
        title = "Eje 3 · Umbral de membrana LIF",
        what = "A qué voltaje dispara cada neurona de la red (V_th).",
        purpose = "Afinar lo sensible que es la red de pulsos.",
        whenUse = "Eje experimental: sin nivel recomendable; parámetro de laboratorio.",
        whenAvoid = "No lo toques por curiosidad: es el umbral interno de la red, no un tono."
    )

    val axis3SchedFifo = SpecInfo(
        title = "Eje 3 · SNN sched FIFO promoted",
        what = "Pone la red de neuronas en la cola rápida del sistema (FIFO).",
        purpose = "Que la red responda sin esperar turno.",
        whenUse = "Eje experimental: sin estado recomendado.",
        whenAvoid = "No lo toques si no sabes qué es el planificador: es ajuste interno del sistema."
    )

    val axis4PinnaManifold = SpecInfo(
        title = "Eje 4 · Pinna Manifold (INR)",
        what = "Enciende el modelo de la oreja (pinna) con red implícita.",
        purpose = "Usar la forma de tu oreja para colocar los sonidos en 3D.",
        whenUse = "Eje experimental: sin estado recomendado; solo con audífonos.",
        whenAvoid = "Con bocinas no hace nada útil: la pinna es para audífonos."
    )

    val axis4WetDry = SpecInfo(
        title = "Eje 4 · Mezcla wet/dry del FIR personalizado",
        what = "Cuánto del filtro de tu oreja se mezcla con el sonido directo.",
        purpose = "Ajustar lo presente que se siente tu oreja en la escena.",
        whenUse = "Eje experimental: sin nivel recomendable; solo con audífonos.",
        whenAvoid = "No lo subas al máximo: la escena se vuelve solo filtro y pierde el directo."
    )

    val axis4Z0 = SpecInfo(
        title = "Eje 4 · Profundidad de concha (z0)",
        what = "Lo profunda que el modelo cree tu concha (cavum), en latente z0.",
        purpose = "Afinar el modelo de tu oreja a tu medida real.",
        whenUse = "Eje experimental: sin nivel recomendable; es un número interno, no una medida en mm.",
        whenAvoid = "No pongas tu medida en mm aquí: z0 es un valor interno del modelo."
    )

    val axis4Z1 = SpecInfo(
        title = "Eje 4 · Curvatura del hélix (z1)",
        what = "Lo curvo que el modelo cree tu hélix y anti-hélix, en latente z1.",
        purpose = "Afinar el modelo de tu oreja.",
        whenUse = "Eje experimental: sin nivel recomendable.",
        whenAvoid = "No pongas tu medida en mm aquí: z1 es un valor interno del modelo."
    )

    val axis4Z2 = SpecInfo(
        title = "Eje 4 · Ancho interaural (z2)",
        what = "Lo ancha que el modelo cree tu cabeza entre oídos, en latente z2.",
        purpose = "Afinar el modelo de tu oreja a tu cabeza.",
        whenUse = "Eje experimental: sin nivel recomendable.",
        whenAvoid = "No pongas tu medida en cm aquí: z2 es un valor interno del modelo."
    )

    val axis5FarrowMso = SpecInfo(
        title = "Eje 5 · Farrow MSO",
        what = "Enciende la alineación de fase entre oídos (MSO) con filtro Farrow.",
        purpose = "Que lo que llega a cada oído llegue en fase, para una imagen centrada.",
        whenUse = "Eje experimental: sin estado recomendado; solo con audífonos.",
        whenAvoid = "Con bocinas no hace nada útil: el MSO es entre oídos."
    )

    val axis5ItdNs = SpecInfo(
        title = "Eje 5 · Alineación de fase interaural (ns)",
        what = "Cuántos nanosegundos se adelanta o atrasa un oído (-50000 a +50000 ns).",
        purpose = "Centrar la imagen moviendo el tiempo entre oídos.",
        whenUse = "Eje experimental: sin nivel recomendable; solo con audífonos.",
        whenAvoid = "No lo muevas mucho: unos pocos nanosegundos ya descentran la imagen."
    )

    val axis5EbpfBypass = SpecInfo(
        title = "Eje 5 · Bypass kernel eBPF/XDP",
        what = "Atajo del sonido directo al audio del sistema, sin pasar por la cadena normal.",
        purpose = "Probar si el camino directo suena mejor.",
        whenUse = "Eje experimental: sin estado recomendado.",
        whenAvoid = "No lo actives para escuchar normal: es un atajo de laboratorio, no una mejora."
    )

    // ── A.6 FÍSICA NUEVA ──

    val npLgnPinna = SpecInfo(
        title = "Física Nueva · LGN 3D Pinna",
        what = "Cuánto modelo de oreja en 3D (LGN) se aplica.",
        purpose = "Colocar los sonidos con la forma de la oreja.",
        whenUse = "Sin nivel recomendable; solo con audífonos.",
        whenAvoid = "Con bocinas no hace nada útil."
    )

    val npBrightSpot = SpecInfo(
        title = "Física Nueva · Amortiguación Bright-Spot",
        what = "Cuánto se suaviza el punto brillante del campo.",
        purpose = "Quitar el punto donde el sonido se concentra demasiado.",
        whenUse = "Sin nivel recomendable; solo con audífonos.",
        whenAvoid = "No lo subas si no oyes un punto brillante: no hay nada que suavizar."
    )

    val npTorsoEcho = SpecInfo(
        title = "Física Nueva · Eco de Torso",
        what = "Cuánto eco del torso (retardo) se mezcla.",
        purpose = "Dar la sensación de que el sonido rebota en tu propio cuerpo.",
        whenUse = "Sin nivel recomendable; solo con audífonos.",
        whenAvoid = "Con bocinas no hace nada útil."
    )

    val npBoostCap = SpecInfo(
        title = "Física Nueva · Tope de Refuerzo",
        what = "Cuánto refuerzo máximo se permite (0-9 dB).",
        purpose = "Poner un tope a lo que la Física Nueva puede realzar.",
        whenUse = "Sin nivel recomendable.",
        whenAvoid = "No subas el tope para «más refuerzo»: el tope es seguridad, no ganancia."
    )

    val npAirComp = SpecInfo(
        title = "Física Nueva · Compensación de Aire",
        what = "Cuánto se compensa lo que el aire se come a lo lejos.",
        purpose = "Devolver el aire que pierde el sonido al viajar.",
        whenUse = "Sin nivel recomendable.",
        whenAvoid = "No la subas en una sala pequeña: el aire casi no se come nada a 3 m."
    )

    val npHarmanSig = SpecInfo(
        title = "Física Nueva · Firma Élite Harman2018",
        what = "Cuánto de la firma Harman 2018 se aplica (menos su H_b).",
        purpose = "Acercar el balance a la referencia élite.",
        whenUse = "Sin nivel recomendable.",
        whenAvoid = "No lo subas para «sonar élite»: la firma es una referencia, no un botón de calidad."
    )

    val npXtcPrecomp = SpecInfo(
        title = "Física Nueva · Pre-Compensación Diafonía Ec.7",
        what = "Cuánta pre-compensación de diafonía (otra fórmula de XTC) se aplica.",
        purpose = "Evitar que el canal izquierdo llegue al oído derecho en bocinas.",
        whenUse = "Sin nivel recomendable; es un parámetro distinto del XTC de FUSIÓN y convive con él.",
        whenAvoid = "No lo confundas con el XTC de FUSIÓN: son dos parámetros distintos."
    )

    val npDistanceScale = SpecInfo(
        title = "Física Nueva · Distancia / Escala",
        what = "A qué distancia virtual está la fuente (0.15-5.0 m).",
        purpose = "Acercar o alejar el sonido.",
        whenUse = "Sin nivel recomendable.",
        whenAvoid = "No la alejes para «dar aire»: a 5 m la escena pierde el cuerpo."
    )

    val npSplEstimate = SpecInfo(
        title = "Física Nueva · Nivel SPL Estimado",
        what = "A cuántos dB cree el sistema que estás escuchando (65-115 dB).",
        purpose = "Decirle al motor lo fuerte que suena para que ajuste.",
        whenUse = "Sin nivel recomendable; es un estimado, no una medición.",
        whenAvoid = "No lo tomes como medición real: sin sonómetro, es un número estimado."
    )

    val npGeneziH2 = SpecInfo(
        title = "Física Nueva · Genezi Volterra Laguerre H2",
        what = "Cuánta corrección de segundo orden (H2) del Genezi se aplica.",
        purpose = "Limpiar la distorsión propia del Genezi.",
        whenUse = "Sin nivel recomendable; solo con el Genezi.",
        whenAvoid = "No lo confundas con la Corrección de VOLTERRA en FUSIÓN: esta es la mezcla H2 específica del Genezi."
    )

    val npLoopF = SpecInfo(
        title = "Física Nueva · Lazo F",
        what = "Cuánto lazo F (heurística MOC + onsets) se aplica.",
        purpose = "Que el motor reaccione a los ataques de la música como el oído medio.",
        whenUse = "Sin nivel recomendable.",
        whenAvoid = "No lo subas buscando más reacción: es una heurística, no un efecto."
    )

    // ── A.7 SOFA / AF / RIR / SAF ──

    val sofaRoomToggle = SpecInfo(
        title = "SOFA · Convolución de sala",
        what = "Enciende la reverb de sala medida (RIR) del motor SOFA.",
        purpose = "Que suene la sala real medida, no una reverb inventada.",
        whenUse = "Sin nivel recomendable; es otra vía a la sala de FUSIÓN (motor SOFA).",
        whenAvoid = "No la enciendas sin una RIR cargada: sin sala medida no hay nada que convolver."
    )

    val sofaRoomSize = SpecInfo(
        title = "SOFA · Tamaño de sala",
        what = "Lo grande que suena la sala del motor SOFA.",
        purpose = "Ajustar el tamaño de la sala medida.",
        whenUse = "Sin nivel recomendable.",
        whenAvoid = "No copies el tamaño de otra sala: cada sala tiene el suyo."
    )

    val sofaRoomWet = SpecInfo(
        title = "SOFA · Mezcla Dry/Wet",
        what = "Cuánta sala medida se mezcla con el sonido directo.",
        purpose = "Decidir lo presente que se siente la sala.",
        whenUse = "Sin nivel recomendable.",
        whenAvoid = "No la subas al máximo: el directo se pierde entre reverb."
    )

    val safActive = SpecInfo(
        title = "SAF · Motor SAF Activo",
        what = "Enciende la adaptación SAF (la única vía viva al SAF).",
        purpose = "Que el motor se adapte solo con el parámetro latente q.",
        whenUse = "Sin nivel recomendable.",
        whenAvoid = "No lo enciendas esperando un cambio inmediato: el SAF adapta poco a poco."
    )

    val hybridActive = SpecInfo(
        title = "Híbrido · Renderizador Híbrido Magistral",
        what = "Enciende la convolución híbrida (128-Tap + sala).",
        purpose = "Mezclar HRTF y sala en un solo render.",
        whenUse = "Sin nivel recomendable.",
        whenAvoid = "No lo enciendas a la vez que el SOFA sin comparar: son dos motores de sala."
    )

    // ── A.8 WFS ──

    val fourDEnabled = SpecInfo(
        title = "4D · Activar 4D",
        what = "Enciende el campo 4D (predicción de la escena).",
        purpose = "Que el campo se adelante a la música.",
        whenUse = "Sin nivel recomendable; la vía canónica es Music Intelligence · 4D.",
        whenAvoid = "No lo enciendas en las dos pantallas a la vez sin saber cuál manda: WFS y Music Intelligence comparten el 4D."
    )

    val fourDDepth = SpecInfo(
        title = "4D · Profundidad",
        what = "Lo profundo que modula el campo 4D (0-1).",
        purpose = "Decidir lo intenso que se siente el campo.",
        whenUse = "Sin nivel recomendable; la vía canónica es Music Intelligence · 4D.",
        whenAvoid = "No la subas al máximo: el campo se vuelve inestable."
    )

    val fourDLead = SpecInfo(
        title = "4D · Antelación (lead)",
        what = "Cuántos milisegundos se adelanta el campo (5-10 ms).",
        purpose = "Abrir el campo antes de que llegue el sonido.",
        whenUse = "Sin nivel recomendable; la vía canónica es Music Intelligence · 4D.",
        whenAvoid = "No la subas buscando anticipación: más ms no es mejor."
    )

    val fourDArc = SpecInfo(
        title = "4D · Arco",
        what = "Enciende el arco del campo 4D.",
        purpose = "Dar forma de arco al campo.",
        whenUse = "Sin nivel recomendable; la vía canónica es Music Intelligence · 4D.",
        whenAvoid = "No lo enciendas sin comparar con el arco apagado."
    )

    val fourDArcDepth = SpecInfo(
        title = "4D · Profundidad del arco",
        what = "Lo profundo que modula el arco 4D (0-1).",
        purpose = "Decidir lo intenso que se siente el arco.",
        whenUse = "Sin nivel recomendable; la vía canónica es Music Intelligence · 4D.",
        whenAvoid = "No la subas al máximo sin comparar."
    )

    // ── A.9 MI SALA / MI EQUIPO ──

    val iso226Nael = SpecInfo(
        title = "Mi Sala · NAEL / ISO 226",
        what = "Compensación de sonoridad a volumen bajo (ISO 226), con el motor NAEL.",
        purpose = "Que a volumen bajo no se pierdan graves ni agudos.",
        whenUse = "Déjalo encendido siempre; es la herramienta de calibración por phon.",
        whenAvoid = "No lo apagues a volumen bajo: perderás graves y agudos sin darte cuenta."
    )

    val iso226Phon = SpecInfo(
        title = "Mi Sala · Nivel de escucha / referencia (phon)",
        what = "A cuántos phon escuchas y contra qué referencia se calibra.",
        purpose = "Calcular la compensación que hay que aplicar.",
        whenUse = "Pon tu nivel real de escucha; no hay un valor fijo recomendable.",
        whenAvoid = "No pongas un nivel inventado: la compensación sale de estos dos números."
    )

    val speakerDac = SpecInfo(
        title = "Mi Equipo · DAC a Sony MHC-PZ1D",
        what = "Declara que la salida va por línea estéreo al Genezi.",
        purpose = "Que el sistema trate la salida como equipo estéreo, no como audífonos.",
        whenUse = "Enciéndelo con el DAC al Genezi; apágalo con audífonos.",
        whenAvoid = "No lo dejes encendido con audífonos: la ruta sería de bocinas."
    )

    val speakerMode = SpecInfo(
        title = "Mi Equipo · Estéreo (2.0) / Surround",
        what = "Declara si el equipo es estéreo o surround.",
        purpose = "Que el motor sepa cuántas bocinas hay.",
        whenUse = "Estéreo (2.0) para el Genezi: 2 frontales + satélites que duplican + sub, sin 5 canales discretos.",
        whenAvoid = "No elijas Surround con el Genezi: no hay 5 canales PCM discretos."
    )

    val speakerSatellites = SpecInfo(
        title = "Mi Equipo · Satélites",
        what = "Cuántas bocinas declaras (2-8), solo en modo Surround.",
        purpose = "Decirle al motor cuántas bocinas hay.",
        whenUse = "Solo en modo Surround; el código no fija un número recomendable.",
        whenAvoid = "No declares bocinas que no tienes: el motor repartiría sonido a bocinas que no existen."
    )

    val speakerSub = SpecInfo(
        title = "Mi Equipo · Subwoofer activado",
        what = "Declara que el equipo tiene subwoofer activo.",
        purpose = "Que el motor cuente con el sub.",
        whenUse = "Enciéndelo con el Genezi; el sub es un botón físico del equipo y esto solo lo declara.",
        whenAvoid = "No lo apagues con el sub sonando: el motor dejaría de contar con él."
    )

    val geneziProfile = SpecInfo(
        title = "Mi Equipo · Perfil Genezi MHC-PZ1D",
        what = "Aplica el perfil físico del Genezi como referencia espacial.",
        purpose = "Ajustar la anchura (hasta +8%) a lo que el Genezi realmente hace.",
        whenUse = "Enciéndelo con el Genezi.",
        whenAvoid = "No lo enciendas sin el Genezi: el perfil es de ese equipo."
    )

    val geneziLateral = SpecInfo(
        title = "Mi Equipo · Extensión lateral de satélites",
        what = "Extiende los satélites L/R hacia los lados.",
        purpose = "Abrir la escena con el Genezi.",
        whenUse = "Enciéndelo con el Genezi; viene activado por defecto.",
        whenAvoid = "No lo apagues buscando una escena más estrecha sin comparar."
    )

    val hiresFormat = SpecInfo(
        title = "Hi-Res · Frecuencia / profundidad",
        what = "Elige la frecuencia de muestreo y los bits (16-384 kHz).",
        purpose = "Decirle al motor con qué resolución trabaja.",
        whenUse = "El código no fija una frecuencia recomendable.",
        whenAvoid = "No elijas la más alta por defecto: más kHz no es mejor sonido por sí solo."
    )

    // ── A.10 MÚSICA / INTELIGENCIA / 4D / CONSERVACIÓN ──

    val miPhysicalEr = SpecInfo(
        title = "Música · Reflexiones Tempranas Físicas 3D",
        what = "Añade las primeras reflexiones con 6 fuentes imagen (M7).",
        purpose = "Dar la sensación de una sala real con sus primeros rebotes.",
        whenUse = "El código no fija cuándo activarla.",
        whenAvoid = "No la enciendas a la vez que otra sala sin comparar: dos salas se pelean."
    )

    val miInvGainMax = SpecInfo(
        title = "Música · Ganancia inversa máx.",
        what = "El techo de la ganancia inversa que el motor puede aplicar.",
        purpose = "Poner un límite a lo que el motor puede realzar.",
        whenUse = "El código no fija un nivel recomendable.",
        whenAvoid = "No subas el techo buscando más realce: el techo es seguridad."
    )

    val miProjWetMax = SpecInfo(
        title = "Música · Wet de proyección máx.",
        what = "El techo de la mezcla de proyección que el motor puede aplicar.",
        purpose = "Poner un límite a lo presente que se siente la proyección.",
        whenUse = "El código no fija un nivel recomendable.",
        whenAvoid = "No subas el techo sin comparar: más wet no es mejor escena."
    )

    val fourDHaptics = SpecInfo(
        title = "4D · Háptica",
        what = "Enciende la vibración háptica del campo 4D.",
        purpose = "Sentir la música en el cuerpo, no solo oírla.",
        whenUse = "El código no fija cuándo activarla.",
        whenAvoid = "No la enciendas si la vibración te distrae de la música."
    )

    val fourDHapticScale = SpecInfo(
        title = "4D · Escala háptica",
        what = "Lo fuerte que vibra la háptica (0-0.85).",
        purpose = "Ajustar la vibración a lo que soportas.",
        whenUse = "El código no fija un nivel recomendable.",
        whenAvoid = "No la subas al máximo: la vibración fuerte cansa y distrae."
    )

    val fourDCrosstalk = SpecInfo(
        title = "4D · Diafonía 4D",
        what = "Diafonía del campo 4D (solo si la ruta es estéreo externa).",
        purpose = "Dejar pasar algo del canal contrario dentro del 4D.",
        whenUse = "El código no fija cuándo activarla; solo funciona en ruta estéreo externa.",
        whenAvoid = "No la enciendas con audífonos: no hay diafonía que dejar pasar."
    )

    val fourDOutputLatency = SpecInfo(
        title = "4D · Latencia de salida",
        what = "Cuánta latencia de salida añade el 4D (0-40 ms).",
        purpose = "Alinear el campo 4D con lo que oyes.",
        whenUse = "El código no fija un nivel recomendable.",
        whenAvoid = "No la subas buscando sincronía: más latencia es más retraso."
    )

    val fourDDosimeter = SpecInfo(
        title = "4D · Calibración dosímetro",
        what = "A cuántos dB SPL se calibra el dosímetro del 4D (70-145 dB).",
        purpose = "Decirle al dosímetro lo fuerte que suena de verdad.",
        whenUse = "El código no fija un nivel recomendable; es una calibración, no un ajuste de escucha.",
        whenAvoid = "No pongas un número inventado: sin sonómetro, la calibración es estimada."
    )
    val consvEnabled = SpecInfo(
        title = "Conservación · Encendido",
        what = "El interruptor que enciende el árbitro de conservación perceptual (apagado = bypass bit-exacto).",
        purpose = "Que el sonido no se degrade al aplicar los efectos.",
        whenUse = "Apagado por defecto (OFF): el árbitro es fail-closed, solo actúa si lo enciendes.",
        whenAvoid = "No lo enciendas si estás midiendo el sonido puro sin procesar."
    )
    // ── A.11 FOTOHOLO / COCLEAR / PINNA ──

    val fotoholoEnable = SpecInfo(
        title = "FotoHolo · Modular el ancho estéreo",
        what = "Enciende la modulación del ancho con la foto de tu oreja.",
        purpose = "Que el ancho siga a tu oreja, no a un promedio.",
        whenUse = "El código no fija cuándo activarla; solo con audífonos.",
        whenAvoid = "Con bocinas no hace nada útil."
    )

    val cochlearEnable = SpecInfo(
        title = "Coclear · Inverso coclear",
        what = "Enciende la descompresión coclear.",
        purpose = "Deshacer lo que la cóclea comprime, para oír más detalle.",
        whenUse = "El código no fija cuándo activarlo.",
        whenAvoid = "No lo enciendas esperando «más detalle» sin comparar con bypass."
    )

    // ── A.12 OEM++ ──

    val oemRoomLevel = SpecInfo(
        title = "OEM · Nivel de sala",
        what = "Cuánta sala (wet) lleva el motor OEM.",
        purpose = "Dar ambiente de sala al sonido.",
        whenUse = "El código no fija un nivel recomendable; es vía legacy de la sala de FUSIÓN.",
        whenAvoid = "No lo uses como vía principal: la canónica es SALA VIVA en FUSIÓN."
    )

    // ── A.13 MISCELÁNEA ──
    // A2-A13-END

    val abxSpatial = SpecInfo(
        title = "ABX · Localización y Externalización",
        what = "Tu puntuación (1-10) de lo bien que se localiza y externaliza el sonido en la prueba ciega.",
        purpose = "Puntuar la prueba ABX tras cada comparación.",
        whenUse = "Puntúa tras escuchar A, B y X; es una puntuación, no un nivel DSP.",
        whenAvoid = "No puntúes sin haber escuchado los tres: la puntuación sale de comparar."
    )

    val abxNatural = SpecInfo(
        title = "ABX · Naturalidad y Fatiga",
        what = "Tu puntuación (1-10) de lo natural que suena y lo poco que cansa.",
        purpose = "Puntuar la prueba ABX tras cada comparación.",
        whenUse = "Puntúa tras escuchar A, B y X; es una puntuación, no un nivel DSP.",
        whenAvoid = "No puntúes de memoria: escucha primero."
    )

    val tinyMlFatigue = SpecInfo(
        title = "Laboratorio · Índice de Fatiga",
        what = "Cuánto cansa la sesión; baja el corte de agudos cuando sube.",
        purpose = "Proteger tus oídos en sesiones largas bajando los agudos.",
        whenUse = "El código no fija un nivel recomendable; el panel no está montado en ninguna pantalla.",
        whenAvoid = "No lo subas a mano para «probar»: el corte de agudos baja con él."
    )

    val cognitiveAggressiveness = SpecInfo(
        title = "Cerebro · Agresividad",
        what = "Lo agresivo que decide el cerebro perceptual.",
        purpose = "Decirle al cerebro lo atrevido que puede ser con sus decisiones.",
        whenUse = "El código no fija un nivel recomendable; no escribe DSP directo verificado.",
        whenAvoid = "No la subas buscando un cerebro «más listo»: más agresividad no es más acierto."
    )

    val assistantOmniRoute = SpecInfo(
        title = "Asistente · OmniRoute",
        what = "Enciende OmniRoute dentro del asistente.",
        purpose = "Que el asistente use el puente OmniRoute.",
        whenUse = "El código no fija cuándo activarlo.",
        whenAvoid = "No lo enciendas si no usas el asistente: no hace nada fuera de él."
    )
}
