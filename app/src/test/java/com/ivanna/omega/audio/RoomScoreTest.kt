package com.ivanna.omega.audio

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/** 2.5.542 — nota de sala y chequeo de cables (código propio). */
class RoomScoreTest {

    @Test
    fun scoreScale() {
        assertEquals(100, RoomScore.scoreFromErrorDb(0f))
        assertTrue(RoomScore.scoreFromErrorDb(1f) in 80..90)
        assertTrue(RoomScore.scoreFromErrorDb(2.5f) in 45..55)
        assertTrue(RoomScore.scoreFromErrorDb(6f) < 20)
        assertEquals(0, RoomScore.scoreFromErrorDb(Float.NaN))
        // Monótona: menos error, mejor nota.
        assertTrue(RoomScore.scoreFromErrorDb(0.5f) > RoomScore.scoreFromErrorDb(3f))
    }

    @Test
    fun sideCheckOk() {
        val takes = listOf(
            SpeakerSideCheck.Take(-0.8f, leftDb = -20f, rightDb = -26f),
            SpeakerSideCheck.Take(0.8f, leftDb = -26f, rightDb = -20f)
        )
        assertEquals(SpeakerSideCheck.Verdict.OK, SpeakerSideCheck.verdict(takes))
    }

    @Test
    fun sideCheckSwapped() {
        val takes = listOf(
            SpeakerSideCheck.Take(-0.8f, leftDb = -26f, rightDb = -20f),
            SpeakerSideCheck.Take(0.8f, leftDb = -20f, rightDb = -26f)
        )
        assertEquals(SpeakerSideCheck.Verdict.SWAPPED, SpeakerSideCheck.verdict(takes))
    }

    @Test
    fun sideCheckUnknownWithoutLateralPoints() {
        val takes = listOf(SpeakerSideCheck.Take(0f, -20f, -20f))
        assertEquals(SpeakerSideCheck.Verdict.UNKNOWN, SpeakerSideCheck.verdict(takes))
    }

    @Test
    fun multipointCounts() {
        assertEquals(3, RoomSweepSession.defaultPoints(3).size)
        assertEquals(5, RoomSweepSession.defaultPoints(5).size)
        assertEquals(9, RoomSweepSession.defaultPoints(9).size)
    }
}
