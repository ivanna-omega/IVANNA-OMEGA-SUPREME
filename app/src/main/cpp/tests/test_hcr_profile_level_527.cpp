// test_hcr_profile_level_527.cpp — 2.5.527: el plan HCR lleva el nivel
// real del perfil cargado y la telemetría lo reporta, así que la UI
// desbloquea los sliders N1/N2.
//
// Regresión del bug de la 526: autoLoad cargaba el APROX N2 (archivo
// instalado en /data/adb/ivanna_omega/portal_hcr_profile.json, validado
// por checksum) y el JNI ponía g_hcrProfileLevel=2, pero FusedChain
// sanitizaba a N1 fijo y compileN0Plan()/compile() estampaban
// profileLevel 0: telemetry().profileLevel era 0 y el Portal mostraba
// "Perfil N0" con los sliders N1/N2 bloqueados, con la APK y el módulo
// 526 ya instalados. El fix: setHcrProfile() (el JNI lo fija en cada
// push) + sanitize al nivel cargado + estampado del plan con ese nivel.
// El sonido no cambia: el plan N0 sigue siendo el N0 especificado y el
// genérico el mismo; solo el nivel estampado es el real.
#include <gtest/gtest.h>

#include "../fused/fused_chain.hpp"
#include "../portal/hcr/PortalHcrTypes.hpp"

namespace {

portal::hcr::HcrControlsV2 controlsN2Aprox() {
    portal::hcr::HcrControlsV2 c =
        portal::hcr::HcrControlsV2::defaultsActive20();
    c.roomCorrection = 50.0f;  // 2.5.537: APROX la lleva a 0 en sanitize
                               // (control 21 exige H medida)
    c.maxBoostDb = 2.0f;       // APROX: sanitize lo fuerza a 0
    return c;
}

}  // namespace

// Sin perfil fijado rige N1 (comportamiento previo); con el APROX N2 el
// plan y la telemetría llevan 2, el boost APROX queda en 0 (solo corte)
// y la corrección de sala queda en 0 (2.5.537: el control 21 exige H
// medida; APROX no es una respuesta medida).
TEST(HcrProfileLevel527, AproxN2StampsPlanAndTelemetry) {
    ivanna::fused::FusedChain chain;
    chain.prepare(48000.0);
    chain.setRouteTag("RutaA");
    chain.setHcrControls(portal::hcr::HcrControlsV2::defaultsActive20());
    ASSERT_TRUE(chain.hcrArmed());
    EXPECT_EQ(chain.hcrTelemetry().profileLevel, 1u);

    chain.setHcrProfile(2, 0.0f, true);  // como hcrPushRouteA tras autoLoad
    chain.setHcrControls(controlsN2Aprox());
    ASSERT_TRUE(chain.hcrArmed());
    EXPECT_EQ(chain.hcrTelemetry().profileLevel, 2u);
    EXPECT_FLOAT_EQ(chain.hcrControls().maxBoostDb, 0.0f);
    EXPECT_FLOAT_EQ(chain.hcrControls().roomCorrection, 0.0f);
}

// Mismos controles, nivel distinto: el plan debe recompilarse (el
// early-return por controles iguales no vale si cambió el nivel).
TEST(HcrProfileLevel527, LevelChangeRecompilesSameControls) {
    ivanna::fused::FusedChain chain;
    chain.prepare(48000.0);
    chain.setRouteTag("RutaA");
    chain.setHcrProfile(1, 0.0f, false);
    chain.setHcrControls(portal::hcr::HcrControlsV2::defaultsActive20());
    ASSERT_TRUE(chain.hcrArmed());
    EXPECT_EQ(chain.hcrTelemetry().profileLevel, 1u);

    chain.setHcrProfile(2, 0.0f, true);
    chain.setHcrControls(portal::hcr::HcrControlsV2::defaultsActive20());
    ASSERT_TRUE(chain.hcrArmed());
    EXPECT_EQ(chain.hcrTelemetry().profileLevel, 2u);
}

// N0 sigue siendo N0 (el plan activo N0 no se disfraza de medido).
TEST(HcrProfileLevel527, N0StaysN0) {
    ivanna::fused::FusedChain chain;
    chain.prepare(48000.0);
    chain.setRouteTag("RutaA");
    chain.setHcrProfile(0, 0.0f, false);
    chain.setHcrControls(portal::hcr::HcrControlsV2::defaultsActive20());
    ASSERT_TRUE(chain.hcrArmed());
    EXPECT_EQ(chain.hcrTelemetry().profileLevel, 0u);
    // En N0 la apertura temporal queda bloqueada en 60 ms.
    EXPECT_FLOAT_EQ(chain.hcrControls().temporalApertureMs, 60.0f);
}

// Sin tag RutaA no se compila nada (puerta de ruta intacta).
TEST(HcrProfileLevel527, NoCompileWithoutRutaA) {
    ivanna::fused::FusedChain chain;
    chain.prepare(48000.0);
    chain.setHcrProfile(2, 0.0f, true);
    chain.setHcrControls(controlsN2Aprox());
    EXPECT_FALSE(chain.hcrArmed());
    EXPECT_EQ(chain.hcrTelemetry().profileLevel, 0u);
}

// 2.5.528 ítem 1: con APROX N2 la curvatura/flujo sobreviven al sanitize
// de la cadena (tope 50) y el plan se recompila con la modulación: ξ
// sube con el flujo (telemetría) y el nivel sigue siendo 2 (APROX,
// nunca N3). Sin APROX, la cadena los sigue poniendo a 0.
TEST(HcrProfileLevel527, AproxN2CurvatureFlowSurviveChain) {
    ivanna::fused::FusedChain chain;
    chain.prepare(48000.0);
    chain.setRouteTag("RutaA");
    chain.setHcrProfile(2, 0.0f, true);  // APROX N2, como hcrPushRouteA
    portal::hcr::HcrControlsV2 c = controlsN2Aprox();
    c.wavefrontCurvature = 40.0f;
    c.energyFlow = 30.0f;
    chain.setHcrControls(c);
    ASSERT_TRUE(chain.hcrArmed());
    EXPECT_EQ(chain.hcrTelemetry().profileLevel, 2u);
    EXPECT_FLOAT_EQ(chain.hcrControls().wavefrontCurvature, 40.0f)
        << "la cadena conserva la curvatura APROX";
    EXPECT_FLOAT_EQ(chain.hcrControls().energyFlow, 30.0f)
        << "la cadena conserva el flujo APROX";
    EXPECT_FLOAT_EQ(chain.hcrControls().curvatureWeight, 20.0f)
        << "11 neutro sobrevive";
    EXPECT_FLOAT_EQ(chain.hcrControls().flowDirection, 50.0f)
        << "13 neutro sobrevive";
    // El flujo sube ξ en el plan (telemetría): sin flujo, ξ ≈ 0.06.
    const float xiWithFlow = chain.hcrTelemetry().xiMean;
    EXPECT_GT(xiWithFlow, 0.10f) << "el flujo APROX sube ξ en el plan";
    std::printf("[528] cadena APROX: xi con flujo 30 = %.4f\n",
                static_cast<double>(xiWithFlow));

    // Tope APROX también en la cadena: 90 -> 50.
    portal::hcr::HcrControlsV2 d = controlsN2Aprox();
    d.wavefrontCurvature = 90.0f;
    d.energyFlow = 80.0f;
    chain.setHcrControls(d);
    ASSERT_TRUE(chain.hcrArmed());
    EXPECT_FLOAT_EQ(chain.hcrControls().wavefrontCurvature, 50.0f);
    EXPECT_FLOAT_EQ(chain.hcrControls().energyFlow, 50.0f);
    EXPECT_EQ(chain.hcrTelemetry().profileLevel, 2u)
        << "el tope no sube el nivel a N3";
}

TEST(HcrProfileLevel527, NonAproxChainStillZeroesCurvatureFlow) {
    ivanna::fused::FusedChain chain;
    chain.prepare(48000.0);
    chain.setRouteTag("RutaA");
    chain.setHcrProfile(2, 0.0f, false);  // N2 medido (sin APROX)
    portal::hcr::HcrControlsV2 c = controlsN2Aprox();
    c.wavefrontCurvature = 40.0f;
    c.energyFlow = 30.0f;
    chain.setHcrControls(c);
    ASSERT_TRUE(chain.hcrArmed());
    // Sin APROX, nivel 2 < 3: el gate N3 sigue intacto.
    EXPECT_FLOAT_EQ(chain.hcrControls().wavefrontCurvature, 0.0f);
    EXPECT_FLOAT_EQ(chain.hcrControls().energyFlow, 0.0f);
    EXPECT_EQ(chain.hcrTelemetry().profileLevel, 2u);
}
