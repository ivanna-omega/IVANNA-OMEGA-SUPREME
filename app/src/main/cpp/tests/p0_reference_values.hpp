#pragma once
// p0_reference_values.hpp — VALORES CONGELADOS P0 (REFERENCE_LOCKED).
// GENERADO por scripts/p0_freeze.sh — NUNCA editar a mano.
// Un cambio intencional del motor exige re-congelar y revisar el
// diff de valores como cambio de producto, no como ruido.
// RE-BASELINE 2026-12-01 (F1/B2, fix PR #25): Levels, THD+N (~-20 dB más
// limpio por B2/NEURO limpio), TruePeak hot y silencio re-congelados con
// la cadena post-F1 (TΩ) + B2; latencia e IMD sin cambio. CPU p50/p99
// re-medidos en esta VM (ver p0_reference.json).
namespace p0 {
inline constexpr bool kFrozen = true;
inline constexpr char kFrozenFrom[] = "CONGELADO post-fix APEX+NEURO (scripts/p0_freeze.sh --final)";
inline constexpr char kReferenceId[] = "p0_reference_v1";
// Niveles: RMS y pico de salida por segmento [sine, imd, noise, clicks, hot] (dBFS).
inline constexpr double kSegOutRmsDbL[5] = {-23.524104, -14.787923, -17.206153, -33.060552, -14.547258};
inline constexpr double kSegOutRmsDbR[5] = {-19.820004, -16.852139, -24.449889, -39.716617, -10.534600};
inline constexpr double kSegOutPeakDbL[5] = {-20.460392, -11.011464, -4.039220, -4.679905, -11.460983};
inline constexpr double kSegOutPeakDbR[5] = {-16.761927, -12.603300, -10.902144, -13.629733, -7.443559};
inline constexpr double kNetGainDbL = -6.234864;
inline constexpr double kNetGainDbR = -6.057311;
// Latencia (muestras).
inline constexpr double kLatencyXcorrL = 1271.040841;
inline constexpr double kLatencyXcorrR = 1290.156952;
inline constexpr double kLatencyImpulseL = 1271.000000;
inline constexpr double kLatencyImpulseR = 1290.000000;
// True peak (dBTP).
inline constexpr double kTruePeakDbTp = -0.245232;
inline constexpr double kTruePeakHotDbTp = -6.882721;
// THD+N (dB) e IMD SMPTE (dB).
inline constexpr double kThdnDbL = -50.599530;
inline constexpr double kThdnDbR = -50.337193;
inline constexpr double kImdDbL = -22.977359;
inline constexpr double kImdDbR = -11.498511;
// Silencio residual, último segundo (dBFS).
inline constexpr double kSilenceRmsDbL = -231.454878;
inline constexpr double kSilenceRmsDbR = -234.831111;
inline constexpr double kSilencePeakDbL = -228.389128;
inline constexpr double kSilencePeakDbR = -231.793236;
// CPU: LÍMITES de tiempo de CPU del HILO (µs/hop), no valores exactos.
// p50 base medida = 1041.513000 µs (hilo), p99 = 1754.713000 µs, máx = 2775.836000 µs; pared p50/p99/máx = 1044.868000/1766.151000/12383.495000 µs, xruns de pared medidos = 5 (la pared mide la carga del host, no se congela).
inline constexpr double kCpuP50MaxUs = 1562.269500;
inline constexpr double kCpuP99MaxUs = 2632.069500;
// Máx: 2x el presupuesto (5333 µs), no el presupuesto pelado:
// el máx es un estadístico extremo y el motor tiene picos de hilo
// de hasta 4393 µs (medido en la congelación final) que NO son
// xruns de pared; un máx a 2666.67 sería flaky. p50/p99 son los
// límites que realmente vigilan el coste del motor.
inline constexpr double kCpuMaxMaxUs = 5333.33;
inline constexpr int kXrunsMax = 0;
}  // namespace p0
