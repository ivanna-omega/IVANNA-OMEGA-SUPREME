#include <gtest/gtest.h>
#include <cmath>
#include <limits>

#include "usb_asrc_clock_servo.hpp"

using ivanna::audio::UsbAsrcClockServo;

TEST(UsbAsrcClockServo, EmptyAndFullRingDriveBoundedCorrection) {
    UsbAsrcClockServo servo;
    for (int i = 0; i < 10000; ++i) {
        const double correction = servo.update(0, 1024);
        EXPECT_LE(correction, 0.0);
        EXPECT_GE(correction, -UsbAsrcClockServo::kMaxCorrection);
    }
    EXPECT_NEAR(servo.correction(), -UsbAsrcClockServo::kMaxCorrection, 1e-9);

    // Reversing from the negative rail must slew smoothly through zero;
    // intermediate values are allowed to remain negative until the controller
    // crosses the set point. Assert safety throughout, then convergence.
    bool crossedZero = false;
    for (int i = 0; i < 10000; ++i) {
        const double correction = servo.update(1024, 1024);
        EXPECT_LE(correction, UsbAsrcClockServo::kMaxCorrection);
        EXPECT_GE(correction, -UsbAsrcClockServo::kMaxCorrection);
        if (correction >= 0.0) crossedZero = true;
    }
    EXPECT_TRUE(crossedZero);
    EXPECT_NEAR(servo.correction(), UsbAsrcClockServo::kMaxCorrection, 1e-9);
}

TEST(UsbAsrcClockServo, NominalHalfFullOccupancyRecoversToUnity) {
    UsbAsrcClockServo servo;
    for (int i = 0; i < 10000; ++i) servo.update(1024, 1024);
    ASSERT_GT(servo.correction(), 0.0);
    for (int i = 0; i < 10000; ++i) servo.update(512, 1024);
    EXPECT_NEAR(servo.correction(), 0.0, 1e-9);
}

TEST(UsbAsrcClockServo, InvalidCapacityFailsClosedAndResetsCorrection) {
    UsbAsrcClockServo servo;
    for (int i = 0; i < 1000; ++i) servo.update(1024, 1024);
    ASSERT_GT(servo.correction(), 0.0);
    EXPECT_DOUBLE_EQ(servo.update(0, 0), 0.0);
    EXPECT_DOUBLE_EQ(servo.update(100, -1), 0.0);
}

TEST(UsbAsrcClockServo, OutOfRangeFillIsClampedAndResultRemainsFinite) {
    UsbAsrcClockServo servo;
    for (int i = 0; i < 10000; ++i) {
        const double low = servo.update(std::numeric_limits<int>::min(), 1024);
        ASSERT_TRUE(std::isfinite(low));
        ASSERT_GE(low, -UsbAsrcClockServo::kMaxCorrection);
        ASSERT_LE(low, UsbAsrcClockServo::kMaxCorrection);
    }
    EXPECT_NEAR(servo.correction(), -UsbAsrcClockServo::kMaxCorrection, 1e-9);
    for (int i = 0; i < 10000; ++i) servo.update(std::numeric_limits<int>::max(), 1024);
    EXPECT_NEAR(servo.correction(), UsbAsrcClockServo::kMaxCorrection, 1e-9);
}

// ── 531: el servo sigue una deriva sostenida DENTRO del riel ───────────
// Deriva medida +221..+308 ppm: el anillo se llena un poco por encima de
// la mitad (error +0.221..+0.308) y el servo converge a una corrección
// pequeña (+221..+308 ppm), SIN saturar en el riel ±1000 ppm. Lo mismo
// en negativo (−308 ppm). El servo es el que alimenta al ASRC; si
// saturara, la corrección aplicada sería la del riel y no la medida.
TEST(UsbAsrcClockServo, SustainedInRailDriftConvergesWithoutSaturating) {
    // +265 ppm (mitad del rango medido 531): fill = mitad * 1.265 ≈ 648.
    UsbAsrcClockServo servo;
    for (int i = 0; i < 10000; ++i) servo.update(648, 1024);
    const double correction = servo.correction();
    EXPECT_GT(correction, 200e-6);
    EXPECT_LT(correction, 350e-6);
    EXPECT_LT(correction, UsbAsrcClockServo::kMaxCorrection);
    // −308 ppm: fill = mitad * (1 − 0.308) ≈ 354.
    UsbAsrcClockServo servoNeg;
    for (int i = 0; i < 10000; ++i) servoNeg.update(354, 1024);
    const double correctionNeg = servoNeg.correction();
    EXPECT_LT(correctionNeg, -200e-6);
    EXPECT_GT(correctionNeg, -350e-6);
    EXPECT_GT(correctionNeg, -UsbAsrcClockServo::kMaxCorrection);
}
