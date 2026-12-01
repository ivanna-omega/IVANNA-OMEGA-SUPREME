# IVANNA 517 — UI «Aurora Magistral»

La UI nueva de IVANNA, construida desde cero sobre main `5a34d3f` (la 515).
NO usa la UI de la rama `feature/ui-magistral` (la 516, rechazada por Esse)
ni la copia: el paquete `com.ivanna.omega.ui.magistral517` es el único dueño
del lenguaje visual nuevo. Las pantallas viejas siguen existiendo como
destinos de navegación, no como base visual.

## 1. Qué se investigó (antes de escribir una línea)

| Fuente | Qué dice | Qué se aplicó |
|---|---|---|
| Material 3 Expressive, Google (mayo 2025; estable en material3 **1.5.0**, 18 nov 2026) — developer.android.com, release notes compose-material3 1.5.0 | Motion por muelles (`MotionScheme.expressive()` / `.standard()`), 35 formas, tipografía enfatizada, color más saturado en contenedores, Button groups, FAB menu, wavy progress, loading indicator. Investigación: 46 estudios, 18.000 participantes; el elemento clave se encuentra hasta 4× más rápido. | Los PRINCIPIOS, implementados a mano con el stack actual (ver §2). |
| appmama.app/blog/material-3-expressive, setproduct.com/blog/material-3-expressive-guide, design.ainurhq.com (M3E a un año) | Valores de los muelles (fast spatial 0.6/800, default 0.8/380; efectos amortiguados 1.0), reglas de uso (expresivo para héroes, estándar para superficies densas), `MaterialExpressiveTheme`. | Los valores exactos están en `Motion517.kt`, con los mismos nombres que tendrán en 1.5.0. |
| Poweramp / Musicolet (androidpolice.com, feb 2026) | Poweramp gana por fluidez a 120 Hz, transiciones, arte que se adapta, botones grandes al alcance del pulgar. Musicolet gana en organización mínima. | Héroe grande + controles grandes + transiciones con muelle; organización mínima en SISTEMA. |
| Diseño de UI de audio (robotplanet.dk) | Frecuencias y tiempos logarítmicos, volumen con ley cúbica, medidores lineales en dB, un control por banda con la curva visible. | Un control por efecto, valor siempre visible junto a la etiqueta, zona recomendada marcada en el slider. |
| UI Challenges: ecualizador (uichallenges.design) | La pantalla debe sentirse una superficie de afinación viva, no un formulario: preset chips arriba, curva visible, estados de arrastre. | El héroe de ESCUCHA es el volumen con su número vivo; los datos vivos (RMS/pico/latencia) son la «curva» de la app. |

### Qué NO se aplicó y por qué (verdad primero)

La M3E **completa** exige `material3 1.5.0` + Compose BOM 2026.11.01 +
AGP ≥ 9.1.2 + compileSdk 37. El repo usa Compose 1.6.0 / material3 1.2.0 /
AGP 8.5.2 / compileSdk 35 / Kotlin 2.4.21. Esa migración de toolchain NO
cabe en este frente: sin Android SDK en el host no se puede compilar para
verificarla, y rompería el build y la CI. En su lugar se aplicaron los
principios M3E con el stack actual (`spring()` de Compose 1.6, formas y
tipografía propias). Cuando el repo migre a material3 1.5.0, `Motion517`
se sustituye 1:1 por `MotionScheme.expressive()` sin tocar las pantallas.
Tampoco se aplicaron: FAB menu (no hay acción flotante en IVANNA),
`MaterialShapes` decorativas (35 formas: son experimentales en 1.5.0 y
IVANNA es una herramienta de precisión, no un escaparate), dynamic color
(la identidad Aurora Obsidiana es fija, no depende del fondo de pantalla).

## 2. Cómo se ve (descripción visual)

**Identidad:** Aurora Obsidiana — fondo negro absoluto (`#020208`),
superficies azul noche, acentos cian aurora (`#6FF3FF`) y oro magistral
(`#D9B76C`, wordmark con degradado dorado `#8F743D → #D9B76C → #FDF3C8`).
El cian es «lo que se toca / lo que está vivo»; el oro es «lo importante».

**Jerarquía (una sola lectura por pantalla):**
1. Kicker `IVANNA / SECCIÓN` en gris seguro + punto de color.
2. Título enfatizado (un peso más, tracking cerrado) — uno por pantalla.
3. Subtítulo en gris secundario.
4. Línea de color que separa la sección de la anterior.

**Formas (M3E: la forma es señal):** 48 dp solo para el héroe, 32 dp para
tarjetas de sección, 20 dp para tarjetas de control, 16 dp para controles
pequeños. Una forma distinta = un nivel distinto.

**Tipografía:** 15 roles base (los de siempre) + 4 roles enfatizados
(`displayEmphasized` para el número héroe, `headlineEmphasized`,
`titleEmphasized`, `labelEmphasized`, `wordmark` serif dorado). Regla: UN
elemento enfático por pantalla; si todo es enfático, nada lo es.

**Color con contraste reparado (medido, WCAG):** el gris viejo `TextMuted`
(`#57708F`) medía **3.39–4.07:1 y FALLABA el 4.5:1** en todas las
superficies. La 517 usa `TextMuted517` (`#9DB1CC`): 7.90–9.48:1. Peor par
del tema nuevo: NeonMagenta sobre Raised, 5.17:1 (pasa).

**Motion (cada animación con su PORQUÉ):**
- Muelle expresivo rápido (0.6/800): el dedo acaba de tocar algo.
- Muelle expresivo por defecto (0.8/380): algo cambia de lugar/tamaño
  (cambio de tab, tarjeta que se expande, icono del dock que crece).
- Muelle lento (0.8/200): el héroe respira.
- Efectos (color/opacidad) siempre amortiguados (1.0): un color que rebota
  parece un error.
- Squish al pulsar (0.96): el botón confirma el toque antes de que el DSP
  responda (~120 ms de debounce).
- Cambio de tab: fade calmado + scale 0.98 con muelle (sentir que se cambia
  de habitación, no un parpadeo).

## 3. Estructura (5 pestañas, en orden de uso)

| Tab | Contenido |
|---|---|
| **ESCUCHA** (nueva, héroe) | Wordmark dorado · Volumen maestro en número gigante (46 sp enfatizado) con slider SAFMUS y zona recomendada −12…0 dB en verde · Datos vivos (RMS, pico, latencia, frecuencia, DSP, captura) · Interruptor maestro del Organismo · Ruta de audio (AUTO/Ruta A/Ruta B en grupo de botones) · Captura del sistema · Accesos: Fusión, Mi sala, Mi equipo, Escucha magistral, Aprende, Medir cabeza (Ψ), Música local. |
| **CONTROLES** | Encabezado 517 + el panel existente íntegro (`ControlTabScreen`/`IvannaControlPanel`: mismo cableado verificado de la 515 — DSPState + FusedControls + sala + barrido + archivo .ivanna). Los controles no se movieron: moverlos rompería el cableado. |
| **FUSIÓN** | Los 7 operadores (`FusedOperatorsScreen`), sin cambios funcionales. |
| **MÚSICA** | Música local (`LocalMusicScreen`), sin cambios. |
| **SISTEMA** (nuevo hub) | 4 grupos ordenados por uso: Escucha diaria (6) · Mi equipo y mi sala (4) · Sistema y salud (3 + Acerca de) · Ajustes colapsados (sensor, VoiceProtection, restablecer) · Modo desarrollador (16 destinos, tras 7 toques en la versión). |

**Organización de controles** (`ControlRegistry517.kt`): CONTROLES en 5
secciones (Salida y volumen · Tono · Dinámica · Sala · Sistema, 14 specs);
FUSIÓN en 8 secciones (ORBE · HOLOS · Φ · SALA VIVA · VOLTERRA · ARMONÍA ·
PULSO · NEURO, 51 specs). 7 specs aparecen en ambas pestañas por diseño
(«un solo estado», §2.5): `outputMode, tonalEq, tonalTrim, dynComp,
dynExciter, dynWidth, salaSweep`. El resto de los 191 specs vive en sus
pantallas propias (Física Nueva, Mi sala, Mi equipo, ejes, lab…),
documentado en `residentScreens`.

## 4. Archivos

Creados (paquete `app/src/main/java/com/ivanna/omega/ui/magistral517/`):
- `Theme517.kt` — colores (contraste reparado), formas expresivas
  (20/32/48 dp), tipografía + roles enfatizados, `Ivanna517Theme`.
- `Motion517.kt` — muelles M3E con `spring()` (0.6/800, 0.8/380, 1.0
  efectos), helpers `animateFloat517/Dp517/Color517`, `pressScale517`.
- `Components517.kt` — `SectionHeader517`, `ControlCard517`,
  `HelpLine517` (Para qué / Cuándo / Nivel), `LevelChip517`,
  `IvannaSlider517` (wrapper SAFMUS + valor + zona recomendada + ayuda),
  `ToggleGroup517` (grupo de botones M3E), `MasterSwitch517`,
  `StatusPill517`, `QuickLinkCard517`.
- `ControlRegistry517.kt` — organización de controles, fuente de verdad
  del script de verificación.
- `Home517Screen.kt` — pantalla héroe ESCUCHA.
- `System517Screen.kt` — hub SISTEMA reorganizado.
- `Navigation517.kt` — `Magistral517Scaffold` (5 tabs, dock expresivo,
  transiciones con muelle). Misma firma que el `MainScaffold` viejo.

Modificados:
- `app/src/main/java/com/ivanna/omega/ui/IvannaNavigation.kt` —
  `MainScaffold` delega en `Magistral517Scaffold` (firma idéntica;
  `MainActivity` no cambia). Se retiró el hub SYSTEM viejo
  (`SystemHubScreen`/`HubCard`/`HubHeader`, lista plana de ~30 tarjetas
  indistinguibles); su reemplazo es `System517Screen`.

Verificación:
- `scripts/verify_ui_517.py` — 19 aserciones (ver §5).

No se tocó: código C++, `MainActivity.kt`, `FusedOperatorsScreen`,
`IvannaControlPanel`, `ControlTabScreen`, `LocalMusicScreen`,
`FusedControlSpecs` (191 specs intactos), `MagistralScreens.kt`.

## 5. Verificación (AGL-CORE)

`python3 scripts/verify_ui_517.py` — **19 PASS, 0 FAIL**:

- A1: 0 `fontSize =` fuera de `Theme517.kt` (7 archivos 517).
- A2: 0 `TextMuted` viejo en la 517.
- A3: contraste ≥ 4.5:1 en todos los pares texto/fondo (peor par 5.17:1);
  A3b: el gris viejo falla (3.39:1) — la prohibición tiene base medida.
- A4: cada ruta de `IvannaRoute` montada en `MainActivity` (`tidal` es
  const legacy documentada sin pantalla, excluida a propósito); cada
  destino de la 517 existe; 5 tabs únicas con su `composable`.
- A5: 191 specs definidos una sola vez; 14 ids únicos en CONTROLES, 51 en
  FUSIÓN, todos existen; compartidos == `sharedBetweenTabs` (7).
- A6: 0 «Conéctate»/«Anclate».
- A7: sliders solo vía wrapper SAFMUS (1 uso directo del alias; 0 directos).
- A8: llaves/paréntesis/corchetes balanceados en los 7 archivos.
- A9: muelles M3E presentes (0.6/800, 0.8/380, efectos 1.0; 6 specs spring).
- A10 (informe): deuda legacy fuera de la 517: 609 `fontSize =`, 255
  `TextMuted` en el código viejo — fuera del alcance de este frente.

**Compilación:** en esta VM NO hay Android SDK, ni `java`, ni `kotlinc`, ni
Gradle (`ANDROID_HOME` vacío). No se pudo compilar en host y NO se inventa
un «build OK». La sintaxis Kotlin se verificó por balanceo (A8) y revisión
de firmas contra los archivos llamados. **La compilación la valida la CI**
(`build-apk`), como en los demás frentes.

## 6. Pendiente / limitado

1. **CI debe compilar** (`build-apk`): la 517 introduce 7 archivos nuevos
   y reescribe `IvannaNavigation.kt`. Si la CI reporta un error de tipos
   (p. ej. una firma), se corrige en esta misma rama.
2. **Migración a material3 1.5.0** (M3E completa: `MaterialExpressiveTheme`,
   `MotionScheme`, Button groups y wavy progress nativos): requiere AGP
   ≥ 9.1.2 + compileSdk 37 + BOM 2026.11.01. Decisión aparte, con SDK para
   verificar; `Motion517` está diseñado para sustituirse 1:1.
3. **Reorganización visual interna de `IvannaControlPanel`** (sus tarjetas
   `GlassCard`/`AuroraSlider` viejas): no se tocó para no romper el
   cableado verificado de la 515. El paso siguiente es migrar sus secciones
   a `ControlCard517`/`IvannaSlider517` una por una, con su ABX.
4. **Deuda legacy** (A10): 609 `fontSize =` y 255 `TextMuted` en el resto
   de `ui/` — el gris viejo sigue fallando contraste en pantallas viejas.
   Migración gradual, pantalla por pantalla, al tema 517.
5. **Medición en vivo**: la UI no se probó en el teléfono (prohibido sin
   luz verde para esa acción). Pendiente la revisión visual de Esse en el
   Moto G85.
