// living_room.hpp — P9 Sala Viva (Frente E, 2026-11-24).
//
// P9 del plan PLAN_P7_P10.md §4: la sala deja de ser una condición fija y
// se convierte en un instrumento con función objetivo perceptual.
//
// ALCANCE DE ESTE MÓDULO (simulador en host, código sin teléfono):
//   · Modelo de sala del gemelo: modos axiales por posición, frecuencia
//     de Schroeder, distancia crítica, Δsala por distancia del oyente.
//   · Gate del plan (§4.3): el simulador predice el cambio de Δsala al
//     mover al oyente 1 m.
//   · Los 7 modos de la tabla del plan como DATOS (nombre, función
//     objetivo, intervención), no como efectos activos: este módulo NO
//     procesa audio y NO aplica ningún modo.
//   · Escucha real en 3 posiciones por modo: BLOQUEADA en Esse.
//
// DATOS DE LA SALA (plan §4.2 + gemelo acústico):
//   · Sala 4.0 × 7.0 m, escucha a 3 m, RT60 ~0.34 s, Schroeder ~139 Hz,
//     distancia crítica ~0.82 m. Estos valores vienen del gemelo y del
//     plan; NO son una medición nueva.
//   · ALTURA NOMINAL 2.5 m: la altura de la sala NO está medida. El
//     volumen (70 m³) y todo lo que deriva de él (Schroeder, Dc, modos
//     verticales) usan 2.5 m como supuesto nominal documentado, no como
//     medición. Cuando P3 mida la sala, la altura se sustituye.
//   · Verificación de consistencia: con V=70 m³ y RT60=0.34 s,
//     Schroeder = 2000·√(0.34/70) ≈ 139.4 Hz y
//     Dc = 0.057·√(70/0.34) ≈ 0.82 m: coinciden con los valores del plan.
//
// ── P1 — TRIPLE COINCIDENCIA 171.5 Hz (Frente B 517, M1 VERIFICADO) ──
// Con altura 3.0 m (contexto fijo de M1: sala 4.0×7.0×3.0 m, V=84 m³),
// los tres axiales (4,0,0), (0,7,0) y (0,0,3) coinciden EXACTO en
// 171.5 Hz (c/2 = 171.5; 4/4.0 = 7/7.0 = 3/3.0 = 1.0 m⁻¹), más el
// oblicuo (3,4,1) a 171.51 Hz: CUATRO modos alimentan el mismo pico —
// la resonancia más fuerte de la sala. Predicción P1 (FISICA-NUEVA-
// MATEMATICA.md §15): barrido ESS con el mic del G85 en la escucha
// (2.00, 3.00, 1.10) muestra su pico modal más destacado en 171.5 Hz,
// prominencia ≥3 dB sobre los vecinos 147 Hz (0,6,0) y 196 Hz (0,8,0),
// tolerancia ±4 Hz con temperatura declarada (c = 343 m/s a 20 °C;
// a 25 °C +1.6 Hz, a 30 °C +3.0 Hz; ancho modal ≈6.5 Hz).
// CON LA ALTURA NOMINAL 2.5 m LA TRIPLE SE ROMPE: (0,0,3) se mueve a
// 205.8 Hz y solo queda la DOBLE coincidencia (4,0,0)+(0,7,0) en
// 171.5 Hz. tripleCoincidenceHz() reporta qué caso se da con la
// geometría que se le pase — NO asume la altura. La altura real se
// decide con cinta métrica en 30 s (M-0b); hasta entonces, el pico
// 171.5 Hz (doble) es el que está garantizado por las dos dimensiones
// medidas (4.0 y 7.0 m). La posición de escucha es antinodo de los
// tres axiales, así que el pico debe ser prominente ahí.
//
// LÍMITE HONESTO (plan §4.3): con un solo par de bocinas y un solo
// micrófono de teléfono, la Sala Viva es control de UN punto de escucha,
// no control de toda la sala. Este simulador predice en puntos, no en
// mapas: no existe mapa acústico multipunto con este hardware.
//
// El módulo NO procesa audio, NO toca buffers, NO tiene estado global y
// NO hace I/O: funciones puras (geometría + posición → predicción).
#pragma once

#include <array>
#include <cstddef>

namespace ivanna::fused::living_room {

// Geometría de la sala de Esse. La altura es NOMINAL (no medida).
struct RoomGeometry {
    double lengthM = 7.0;   // largo (eje de escucha)
    double widthM = 4.0;    // ancho
    double heightM = 2.5;   // alto — NOMINAL, no medido
    double rt60Sec = 0.34;  // RT60 ~0.34 s (referencia del gemelo/plan)
    double speedOfSoundMps = 343.0;
};

inline constexpr std::size_t kNumModes = 7;

// 7 modos de la tabla del plan (§4.1). Solo datos: ningún modo se aplica
// en este módulo.
enum class RoomMode : std::size_t {
    kConservation = 0,  // mínima intervención
    kReference = 1,     // máxima neutralidad verificable
    kMonumental = 2,    // escala y energía controladas
    kIntimate = 3,      // proximidad y baja dispersión
    kHistorical = 4,    // recreación de una firma de época
    kDirector = 5,      // punto de escucha adaptable (sigue al oyente)
    kBlind = 6,         // sin pistas visuales ni expectativas (protocolo)
};

struct ModeInfo {
    const char* name = "";
    const char* objective = "";     // función objetivo
    const char* intervention = "";  // intervención que describe el modo
    // true si el modo se puede probar con el hardware actual (G85 + JieLi
    // + Genezi + sala 4×7). Todos son probables por escucha; ninguno exige
    // hardware que Esse no tenga.
    bool testableWithCurrentHardware = true;
};

ModeInfo modeInfo(RoomMode mode) noexcept;

// Volumen de la sala en m³ (con altura nominal).
double roomVolumeM3(const RoomGeometry& room) noexcept;
// Frecuencia de Schroeder en Hz: 2000·√(RT60/V).
double schroederHz(const RoomGeometry& room) noexcept;
// Distancia crítica en m: 0.057·√(V/RT60).
double criticalDistanceM(const RoomGeometry& room) noexcept;

// Frecuencia del modo axial n (1, 2, 3, ...) en el eje dado.
// axis: 0 = largo, 1 = ancho, 2 = alto. n < 1 → 0.0 (inválido).
double axialModeHz(const RoomGeometry& room, int axis, int n) noexcept;

// Δsala en dB a una distancia d del oyente: energía reverberante
// relativa al sonido directo, 10·log10(1 + (d/Dc)²). d debe ser > 0 y
// finito; si no, devuelve 0.0 y valid=false vía roomDelta().
struct RoomDeltaResult {
    double deltaDb = 0.0;
    bool valid = false;
};

RoomDeltaResult roomDeltaDb(const RoomGeometry& room,
                            double listenerDistanceM) noexcept;

// Gate P9 (§4.3): cambio predicho de Δsala al mover al oyente de fromM
// a toM (p. ej. 1 m). valid=false si alguna distancia es inválida.
struct DeltaChangeResult {
    double changeDb = 0.0;  // roomDelta(to) − roomDelta(from)
    bool valid = false;
};

DeltaChangeResult predictDeltaChange(const RoomGeometry& room, double fromM,
                                     double toM) noexcept;

// Posiciones de escucha del plan: referencia 3.0 m; segunda posición
// 1.5 m y 4.5 m.
inline constexpr double kReferenceListenerM = 3.0;
inline constexpr double kNearListenerM = 1.5;
inline constexpr double kFarListenerM = 4.5;

// ── P1: triple coincidencia modal 171.5 Hz (M1 VERIFICADO) ───────────────
// Frecuencia base a 20 °C (c = 343 m/s): los axiales (4,0,0), (0,7,0) y
// (0,0,3) de la sala 4.0×7.0×3.0 m. Con altura 2.5 m solo los dos
// primeros coinciden; ver tripleCoincidenceHz().
inline constexpr double kTripleCoincidenceBaseHz = 171.5;
// Criterio P1: prominencia mínima del pico sobre los vecinos 147/196 Hz.
inline constexpr double kModalProminenceMinDb = 3.0;
// Tolerancia P1 en frecuencia (con temperatura declarada).
inline constexpr double kModalPeakToleranceHz = 4.0;
// Ancho modal del pico (P1): Q del notch = f0 / ancho ≈ 26.4.
inline constexpr double kModalPeakWidthHz = 6.5;

// Velocidad del sonido (m/s) a tempC °C. Convención M1: c = 343.0 m/s
// a 20 °C; pendiente +0.606 m/s por °C. Desplazamiento del pico:
// +1.5 Hz a 25 °C y +3.0 Hz a 30 °C (el documento cita +1.6 Hz a 25 °C;
// la diferencia de 0.1 Hz es redondeo de c(T) y queda dentro de la
// tolerancia ±4 Hz). tempC fuera de [−10, 45] se clampa.
double speedOfSoundMps(double tempC) noexcept;

// Coincidencia modal en 171.5 Hz para la geometría dada, con corrección
// por temperatura. NO asume la altura: la calcula desde room.
//   peakHz: frecuencia de los axiales que coinciden ((4,0,0)+(0,7,0),
//     y (0,0,3) si también coincide); 0.0 si ni siquiera esos dos.
//   verticalHz: el axial (0,0,3) (205.8 Hz con altura 2.5 m).
//   isTriple: los tres axiales dentro de ±kModalPeakToleranceHz.
//   isDouble: (4,0,0) y (0,7,0) dentro de la tolerancia (garantizado
//     por las dimensiones medidas 4.0×7.0 m, sea cual sea la altura).
//   valid: false si alguna dimensión es inválida.
struct TripleCoincidenceResult {
    double peakHz = 0.0;
    double verticalHz = 0.0;
    bool isTriple = false;
    bool isDouble = false;
    bool valid = false;
};

TripleCoincidenceResult tripleCoincidenceHz(const RoomGeometry& room,
                                            double tempC = 20.0) noexcept;

// Espec. del notch modal estrecho que compensa el pico P1 (para
// ModalPeakNotch, spatial/ModalPeakNotch.hpp — biquad peaking RBJ).
// La FRECUENCIA es verificada (triple/doble coincidencia + temperatura);
// la PROFUNDIDAD es la prominencia MEDIDA (M-1, barrido ESS): sin
// medición no hay corte (fail-closed).
//   freqHz: pico coincidente a tempC (0.0 si no hay coincidencia).
//   q: freqHz / kModalPeakWidthHz (≈26.4 a 171.5 Hz).
//   gainDb: −prominenceDb, clampado a [−12, 0] (cut-only).
//   valid: false si prominenceDb <= 0 (sin medir) o no hay coincidencia.
// prominenceDb > 12 se clampa a 12 (el notch no recorta más de −12 dB).
struct ModalNotchSpec {
    double freqHz = 0.0;
    double q = 1.0;
    double gainDb = 0.0;
    bool valid = false;
};

ModalNotchSpec modalNotchSpec(const RoomGeometry& room, double prominenceDb,
                              double tempC = 20.0) noexcept;

}  // namespace ivanna::fused::living_room
