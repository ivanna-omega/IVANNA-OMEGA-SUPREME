// ============================================================================
// IVANNA OMEGA SUPREME - Root Build Configuration
// Source of truth for plugin versions.
// Kotlin 2.4 requires R8 9.1.29+ for Kotlin metadata parsing.
// Use a published stable R8 artifact.
// ============================================================================

buildscript {
    repositories {
        google()
        mavenCentral()
    }
    dependencies {
        classpath("com.android.tools:r8:9.1.56")
    }
    configurations.classpath {
        resolutionStrategy {
            force("com.android.tools:r8:9.1.56")
            // FIX CI 518 (2026-12-03, GORE): compileReleaseUnitTestKotlin
            // fallaba con "binary version of its metadata is 2.4.0, expected
            // version is 2.0.0" porque la tarea de tests resolvía el
            // kotlin-compiler-embeddable 2.0.0 de AGP 8.5.2 en vez del 2.4.21
            // del proyecto. Esto NO es el fix de Lint revertido en 2026-11-10
            // (ese era el lector de Lint, otro componente, y el flag
            // -Xmetadata-version sigue prohibido); aquí el que falla ES el
            // compilador de los tests, y el 2.4.21 lee metadata 2.4.0/2.3.0/2.2.0.
            force("org.jetbrains.kotlin:kotlin-compiler-embeddable:2.4.21")
        }
    }
}

plugins {
    id("com.android.application") version "8.5.2" apply false
    id("org.jetbrains.kotlin.android") version "2.4.21" apply false
    id("org.jetbrains.kotlin.plugin.serialization") version "2.4.21" apply false
    id("org.jetbrains.kotlin.plugin.compose") version "2.4.21" apply false
}
