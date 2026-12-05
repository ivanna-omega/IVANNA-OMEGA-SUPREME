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
    c.roomCorrection = 50.0f;  // N2: sobrevive con APROX (es corte)
    c.maxBoostDb = 2.0f;       // APROX: sanitize lo fuerza a 0
    return c;
}

}  // namespace

// Sin perfil fijado rige N1 (comportamiento previo); con el APROX N2 el
// plan y la telemetría llevan 2, la corrección N2 sobrevive y el boost
// APROX queda en 0 (solo corte).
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
    EXPECT_FLOAT_EQ(chain.hcrControls().roomCorrection, 50.0f);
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
