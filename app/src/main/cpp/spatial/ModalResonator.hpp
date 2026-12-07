// © 2026 Luis Uriel Pimentel Pérez — GORE TNS. All rights reserved.
// ModalResonator — CUERPO RESONANTE (2.5.532): síntesis física de percusión
// SIN muestras. Los transientes de la música en vivo golpean un banco de 8
// modos resonantes afinados + un resonador corporal en el fundamental; cada
// golpe SUMA energía al cuerpo que sigue sonando (los estados de los filtros
// persisten: redobles y flams se acumulan como en un instrumento real).
// Código original, desde primeros principios (resonador de 2 polos con
// ganancia unidad en resonancia, derivada en el .cpp). Las tablas de modos
// por material son relaciones físicas publicadas (ceros de Bessel para
// membrana, (n+1/2)^2 para barra, parciales de campana); NO se copia código
// de FAUST-STK, STK ni SIMIAN.
// Tiempo real: cero malloc, cero locks, cero I/O en process(); todo se
// preasigna en prepare(). Estado por instancia, nunca global.
// Bypass bit-exacto: con amount = 0 y la cola ya silenciada, process() no
// toca los buffers.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace ivanna::spatial {

// Material del cuerpo: mueve las relaciones entre modos y sus decaimientos.
enum class ResonatorMaterial : int {
    Wood = 0,      // madera / barra: parciales (n+1/2)^2, decaimiento corto
    Membrane = 1,  // membrana / tambor: ceros de Bessel, decaimiento medio
    Metal = 2,     // metal / placa: parciales densos, decaimiento largo
    Bell = 3,      // campana: parciales inarmónicos, decaimiento muy largo
    Hybrid = 4,    // híbrido: interpolación membrana <-> metal
};

struct ResonatorParams {
    float amount = 0.0f;     // 0..1: cantidad (0 = bypass bit-exacto)
    int material = 1;        // ResonatorMaterial 0..4 (default membrana)
    float resonance = 0.5f;  // 0..1: escala del decaimiento (T60)
    float brightness = 0.5f; // 0..1: peso de los modos altos en el excitador
    float bodyHz = 120.0f;   // 60..400 Hz: fundamental del cuerpo (tamaño)
    float mix = 0.5f;        // 0..1: mezcla del cuerpo sobre la señal seca

    void clamp() noexcept;
    bool isNeutral() const noexcept { return amount <= 0.0f; }
};

class ModalResonator {
public:
    static constexpr int kNumModes = 8;

    ModalResonator();
    void prepare(float sr);
    void reset() noexcept;
    void setParams(const ResonatorParams& p) noexcept;
    void setAmount(float amount) noexcept;
    ResonatorParams params() const noexcept { return params_; }
    // Cola activa = algún modo aún suena por encima de -90 dB. Con amount 0
    // y sin cola, process() es passthrough bit-exacto.
    bool hasActiveTail() const noexcept;
    bool isNeutral() const noexcept { return params_.amount <= 0.0f && !hasActiveTail(); }

    // process() acepta cualquier n > 0; siempre escribe exactamente n
    // muestras. Núcleo double; envoltorio float para tests/JNI.
    void process(double* l, double* r, int n) noexcept;
    void process(float* l, float* r, int n) noexcept;

    // Solo tests: dispara un golpe de velocidad dada sin pasar por el
    // detector (el detector se prueba con transientes reales aparte).
    void strikeForTest(double velocity) noexcept;

private:
    struct Mode {
        double s1 = 0.0;  // y[n-1]
        double s2 = 0.0;  // y[n-2]
        double a1 = 0.0;  // 2*R*cos(theta)
        double a2 = 0.0;  // -R^2
        double b0 = 0.0;  // 2*(1-R)*sin(theta): ganancia unidad en resonancia
        double sinTheta = 0.0;  // sin(theta): escala del impulso de excitación
        double freq = 0.0;
        double t60 = 0.0;
    };

    void rebuildModes() noexcept;
    void strike(double velocity) noexcept;
    static double modeEnergy(const Mode& m) noexcept;

    std::array<Mode, kNumModes> modesL_{};
    std::array<Mode, kNumModes> modesR_{};
    Mode bodyL_{};
    Mode bodyR_{};
    // Excitación por golpe, por canal (ganancia por modo en rebuildModes).
    std::array<double, kNumModes> exciteGain_{};

    ResonatorParams params_{};
    float sampleRate_ = 48000.0f;
    bool prepared_ = false;

    // Detector de transientes (mono, por muestra).
    double envFast_ = 0.0;
    double envSlow_ = 0.0;
    int refractory_ = 0;  // muestras restantes de refractario (30 ms)
    // Pestillo del golpe: el flujo cruza el umbral al INICIO de la subida
    // (antes del pico del transiente). Se arma, se sigue el pico durante
    // 5 ms y recién ahí se inyecta, con la velocidad del pico real. Sin el
    // pestillo la velocidad saldría del flujo al cruce (~0.15 con un pico
    // de 0.9) y el cuerpo sonaría débil.
    bool strikeArmed_ = false;
    double strikePeak_ = 0.0;
    int strikeCountdown_ = 0;
    // Impulso de excitación pendiente por modo y canal (un solo golpe lo
    // pone; la siguiente muestra lo consume). Amplitud = velocidad *
    // ganancia del modo * sin(theta) * 0.7: el pico del modo queda en
    // ~velocidad * ganancia (respuesta al impulso del resonador).
    std::array<double, kNumModes> impulseL_{};
    std::array<double, kNumModes> impulseR_{};
    std::uint32_t rngL_ = 0x12345678u;
    std::uint32_t rngR_ = 0x87654321u;
    // Ganancia de cola: sigue a amount*mix con slew de 30 ms (mismo patrón
    // de slew de la casa). Con ella en 0 y los modos silenciados, passthrough.
    double tailGain_ = 0.0;
    double tailGainStep_ = 0.0;
    // Cola viva cacheada: solo cambia cuando se procesan muestras (los
    // estados no decaen mientras se salta), así el chequeo de salto es O(1).
    bool tailActive_ = false;
};

}  // namespace ivanna::spatial
