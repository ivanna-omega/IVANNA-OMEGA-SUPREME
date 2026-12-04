package com.ivanna.omega.sonic

import org.json.JSONObject

data class SonicAnalysisResult(
    val jobId: String,
    val status: String,
    val sha256: String?,
    val sampleRateHz: Int?,
    val subtype: String?,
    val channels: Int?,
    val durationSeconds: Double?,
    val samplePeakDbfs: Double?,
    val rmsDbfs: Double?,
    val crestFactorDb: Double?,
    val integratedLufs: Double?,
    val proposalStatus: String?,
    val autoApply: Boolean,
    /** Confianza de la propuesta (0.0-1.0; null si el servidor no la
     *  declara). La puerta del applier exige ≥ 0.85 (orden de Esse
     *  2026-12-04, vía real SONIC). */
    val confidence: Double?,
) {
    companion object {
        fun fromJob(job: JSONObject): SonicAnalysisResult {
            val result = job.optJSONObject("result") ?: JSONObject()
            val source = result.optJSONObject("source") ?: JSONObject()
            val metrics = result.optJSONObject("metrics") ?: JSONObject()
            val loudness = metrics.optJSONObject("integrated_loudness") ?: JSONObject()
            val proposal = result.optJSONObject("profile_proposal") ?: JSONObject()
            return SonicAnalysisResult(
                jobId = job.optString("id"),
                status = job.optString("status"),
                sha256 = result.optString("sha256").takeIf { it.isNotBlank() && it != "null" },
                sampleRateHz = source.takeIf { it.has("sample_rate_hz") }?.optInt("sample_rate_hz"),
                subtype = source.optString("subtype").takeIf { it.isNotBlank() },
                channels = source.takeIf { it.has("channels") }?.optInt("channels"),
                durationSeconds = source.takeIf { it.has("duration_seconds") }?.optDouble("duration_seconds"),
                samplePeakDbfs = metrics.takeIf { it.has("sample_peak_dbfs") }?.optDouble("sample_peak_dbfs"),
                rmsDbfs = metrics.takeIf { it.has("rms_dbfs") }?.optDouble("rms_dbfs"),
                crestFactorDb = metrics.takeIf { it.has("crest_factor_db") }?.optDouble("crest_factor_db"),
                integratedLufs = loudness.takeIf { it.has("integrated_lufs") && !it.isNull("integrated_lufs") }
                    ?.optDouble("integrated_lufs"),
                proposalStatus = proposal.optString("status").takeIf { it.isNotBlank() },
                autoApply = proposal.optBoolean("auto_apply", false),
                confidence = proposal.takeIf { it.has("confidence") && !it.isNull("confidence") }
                    ?.optDouble("confidence"),
            )
        }
    }
}
