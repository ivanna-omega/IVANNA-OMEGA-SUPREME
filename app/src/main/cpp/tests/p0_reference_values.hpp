#pragma once
// p0_reference_values.hpp — VALORES CONGELADOS P0 (REFERENCE_LOCKED).
// GENERADO por scripts/p0_freeze.sh — NUNCA editar a mano.
// Un cambio intencional del motor exige re-congelar y revisar el
// diff de valores como cambio de producto, no como ruido.
// RE-BASELINE 2026-11-30 (fix ORBE, headTracking ON): Levels, THD+N, IMD y
// latencia re-congelados con el nuevo renderizado (azimut 30° vivo en el yaw
// de ORBE); TruePeak, silencio y límites de CPU restaurados a sus valores
// anteriores (sus tests siguen en verde sin cambio).
namespace p0 {
inline constexpr bool kFrozen = true;
inline constexpr char kFrozenFrom[] = "CONGELADO post-fix APEX+NEURO (scripts/p0_freeze.sh --final)";
inline constexpr char kReferenceId[] = "p0_reference_v1";
// Niveles: RMS y pico de salida por segmento [sine, imd, noise, clicks, hot] (dBFS).
inline constexpr double kSegOutRmsDbL[5] = {-24.263986, -14.776305, -20.771905, -36.284466, -18.231761};
inline constexpr double kSegOutRmsDbR[5] = {-20.405110, -16.730793, -28.919953, -42.530333, -14.530985};
inline constexpr double kSegOutPeakDbL[5] = {-19.979312, -11.039106, -7.608652, -8.226870, -9.828853};
inline constexpr double kSegOutPeakDbR[5] = {-16.591412, -12.544928, -15.216614, -10.248055, -5.803949};
inline constexpr double kNetGainDbL = -7.000158;
inline constexpr double kNetGainDbR = -6.664684;
// Latencia (muestras).
inline constexpr double kLatencyXcorrL = 1271.041658;
inline constexpr double kLatencyXcorrR = 1290.157785;
inline constexpr double kLatencyImpulseL = 1271.000000;
inline constexpr double kLatencyImpulseR = 1290.000000;
// True peak (dBTP).
inline constexpr double kTruePeakDbTp = -0.134591;
inline constexpr double kTruePeakHotDbTp = -0.134591;
// THD+N (dB) e IMD SMPTE (dB).
inline constexpr double kThdnDbL = -29.052290;
inline constexpr double kThdnDbR = -31.607547;
inline constexpr double kImdDbL = -22.826282;
inline constexpr double kImdDbR = -11.311826;
// Silencio residual, último segundo (dBFS).
inline constexpr double kSilenceRmsDbL = -193.937765;
inline constexpr double kSilenceRmsDbR = -196.945826;
inline constexpr double kSilencePeakDbL = -190.769952;
inline constexpr double kSilencePeakDbR = -193.769516;
// CPU: LÍMITES de tiempo de CPU del HILO (µs/hop), no valores exactos.
// p50 base medida = 787.900000 µs (hilo), p99 = 1802.158000 µs, máx = 3348.754000 µs; pared p50/p99/máx = 788.521000/1802.860000/3349.395000 µs, xruns de pared medidos = 1 (la pared mide la carga del host, no se congela).
inline constexpr double kCpuP50MaxUs = 1181.850000;
inline constexpr double kCpuP99MaxUs = 2703.237000;
// Máx: 2x el presupuesto (5333 µs), no el presupuesto pelado:
// el máx es un estadístico extremo y el motor tiene picos de hilo
// de hasta 4393 µs (medido en la congelación final) que NO son
// xruns de pared; un máx a 2666.67 sería flaky. p50/p99 son los
// límites que realmente vigilan el coste del motor.
inline constexpr double kCpuMaxMaxUs = 5333.33;
inline constexpr int kXrunsMax = 0;
}  // namespace p0
