import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.serialization")
    id("org.jetbrains.kotlin.plugin.compose")
}

android {
    namespace = "com.ivanna.omega"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.ivanna.omega"
        minSdk = 33
        targetSdk = 35

        val vp = Properties()
        rootProject.file("version.properties").inputStream().use { stream -> vp.load(stream) }
        versionCode = vp.getProperty("versionCode").toInt()
        versionName = vp.getProperty("versionName")

        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"

        // No incrustar API keys en BuildConfig: cualquier secreto empaquetado en un APK
        // puede extraerse. La clave de Gemini se obtiene en runtime de SecureConfigurationManager.
        // SONIC (v2.5.523): URL base del servidor de análisis. Vacía = no
        // configurado (el cliente SONIC no se usa). Se inyecta con la
        // propiedad Gradle `sonicBaseUrl` (local.properties o -PsonicBaseUrl);
        // NUNCA lleva el token: SONIC_API_TOKEN no va en el APK ni en
        // BuildConfig (se obtiene de provisioning seguro en runtime).
        buildConfigField(
            "String", "SONIC_BASE_URL",
            "\"${(project.findProperty("sonicBaseUrl") as String?) ?: ""}\""
        )
        ndk {
            abiFilters += listOf("arm64-v8a")
        }

        externalNativeBuild {
            cmake {
                arguments += listOf("-DCMAKE_CXX_STANDARD=26", "-DANDROID_STL=c++_shared")
                // Memoria Fénix (CI, 2026-12-07): el launcher ccache solo se
                // activa cuando la CI pone IVANNA_USE_CCACHE=1; en local no
                // cambia nada. Acelera la compilación JNI (NDK clang).
                if (System.getenv("IVANNA_USE_CCACHE") == "1") {
                    arguments += listOf(
                        "-DCMAKE_C_COMPILER_LAUNCHER=ccache",
                        "-DCMAKE_CXX_COMPILER_LAUNCHER=ccache"
                    )
                }
            }
        }
    }

    // ── SABORES demo / full (v2.5.529) ───────────────────────────────
    // flavorDimension "edition": dos ediciones de la misma app.
    //   demo = demostración de 24 h (reloj + bloqueo + aviso, ver
    //        com.ivanna.omega.demo.DemoGate). MISMO applicationId que
    //        full, a propósito: al instalar la versión completa encima
    //        de la demo, Android lo trata como actualización y la llave
    //        de licencia guardada sobrevive (si el demo llevara
    //        applicationIdSuffix, la full sería otra app con otros
    //        datos y la clave habría que volver a meterla). Lo que se
    //        pierde con el mismo applicationId es tener demo y full
    //        instaladas a la vez; para v1 es lo deseado (la full
    //        sustituye a la demo). El bloqueo de demo vencida NO se
    //        aplica en full aunque queden datos de demo (DemoGate lo
    //        decide por el sabor, no por los datos).
    //   full = comportamiento actual, SIN cambios de conducta.
    // BuildConfig.IS_DEMO expone el sabor al código (true en demo).
    // Las variantes pasan a ser demoDebug / demoRelease / fullDebug /
    // fullRelease; los APK salen en
    // app/build/outputs/apk/demo/release/ y .../full/release/.
    // La CI debe construir assembleDemoRelease + assembleFullRelease
    // (assembleRelease ya no existe con sabores).
    flavorDimensions("edition")
    productFlavors {
        create("demo") {
            dimension = "edition"
            buildConfigField("boolean", "IS_DEMO", "true")
        }
        create("full") {
            dimension = "edition"
            buildConfigField("boolean", "IS_DEMO", "false")
        }
    }

    // ── RIESGO DE FIRMA (auditoría 2026-11-10; NO cambiar sin decisión de Esse) ──
    // La config `release` de abajo hace `initWith(debug)`: si NO existe una
    // llave de distribución (env/property KEYSTORE_FILE), el build release se
    // firma con la llave de DEPURACIÓN: genera `~/.android/debug.keystore`
    // (contraseña "android", alias "androiddebugkey") si no existe y firma con
    // ella. Consecuencias: (1) esa llave es pública/de conocimiento común —
    // cualquiera puede firmar un APK con la misma identidad y Android lo
    // aceptaría como actualización de un APK debug-firmado; (2) el pin de
    // certificado de IntegrityGate (`generateSecurityPins`) se genera de ESA
    // misma llave, así que un build debug-firmado pasa el gate como si fuera
    // legítimo; (3) un APK release firmado así NO puede actualizar una
    // instalación firmada con llave de distribución (README §11 ya lo advierte
    // para la CI sin ANDROID_KEYSTORE_B64). MITIGACIÓN: para distribuir,
    // definir KEYSTORE_FILE + KEYSTORE_PASSWORD + KEY_ALIAS + KEY_PASSWORD con
    // una llave de distribución privada y verificar el pin; la vía debug solo
    // es aceptable para builds locales de desarrollo/prueba. Decisión de
    // cambiar el fallback (p. ej. fallar el build si no hay llave) pendiente
    // del propietario.
    signingConfigs {
        create("release") {
            initWith(getByName("debug"))
            val customKeystore = System.getenv("KEYSTORE_FILE") ?: (project.findProperty("KEYSTORE_FILE") as String?)
            if (customKeystore != null && file(customKeystore).exists()) {
                storeFile = file(customKeystore)
                storePassword = System.getenv("KEYSTORE_PASSWORD") ?: (project.findProperty("KEYSTORE_PASSWORD") as String?) ?: "android"
                keyAlias = System.getenv("KEY_ALIAS") ?: (project.findProperty("KEY_ALIAS") as String?) ?: "androiddebugkey"
                keyPassword = System.getenv("KEY_PASSWORD") ?: (project.findProperty("KEY_PASSWORD") as String?) ?: "android"
            } else {
                // Ensure a valid keystore exists so validateSigningRelease never fails in clean environments
                val localKeystore = storeFile ?: file("${System.getProperty("user.home")}/.android/debug.keystore")
                if (!localKeystore.exists()) {
                    localKeystore.parentFile?.mkdirs()
                    try {
                        val keytool = listOf(
                            "keytool", "-genkeypair", "-v",
                            "-keystore", localKeystore.absolutePath,
                            "-storepass", "android",
                            "-alias", "androiddebugkey",
                            "-keypass", "android",
                            "-keyalg", "RSA",
                            "-keysize", "2048",
                            "-validity", "10000",
                            "-dname", "CN=Android Debug,O=Android,C=US"
                        )
                        ProcessBuilder(keytool).start().waitFor()
                    } catch (_: Exception) {}
                }
                storeFile = localKeystore
                storePassword = "android"
                keyAlias = "androiddebugkey"
                keyPassword = "android"
            }
        }
    }

    buildTypes {
        release {
            signingConfig = signingConfigs.getByName("release")
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(
                getDefaultProguardFile("proguard-android-optimize.txt"),
                "proguard-rules.pro"
            )
        }
        debug {
            isDebuggable = true
            isMinifyEnabled = false
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.30.3"
        }
    }

    ndkVersion = "27.2.12479018"

    androidResources {
        noCompress += listOf("tflite")
        // v2.5.31: ANTES se ignoraba "*.sofa" y el APK no llevaba NINGÚN SOFA (HRTF AES69 + 200 HpIR ARI):
        // IvannaAssetProvider extraía una carpeta sofa/ vacía y los paneles decían "no desplegado" sin root.
        // Los SOFA son parte del producto: viajan en el APK (se extraen a filesDir en segundo plano).
    }

    buildFeatures {
        compose = true
        buildConfig = true
    }

    testOptions {
        unitTests.isReturnDefaultValues = true
        // Robolectric (v2.5.510, FGS del Organismo): sin esto AGP no
        // genera test_config.properties y Robolectric corre SIN el
        // Manifest fusionado ni recursos: el PackageManager sale vacío
        // (getServiceInfo → NameNotFoundException, sin permisos
        // declarados) y el SDK cae al FALLBACK_SDK_VERSION (API 16),
        // donde startForeground(id, Notification, int) (API 29+) no
        // existe → NoSuchMethodError. Con el flag, Robolectric lee el
        // Manifest real (servicio microphone, permiso) y el targetSdk 35.
        unitTests.isIncludeAndroidResources = true
    }

    // LINT — EXCEPCIÓN DOCUMENTADA, NO SILENCIO (v2.5.471, Repair 5):
    // abortOnError sigue en false POR UN FALSO POSITIVO DE HERRAMIENTA, no por
    // hallazgos reales sin corregir. AGP 8.5.2 trae Lint con lector de metadata
    // Kotlin 2.0.0, que rechaza las librerías con metadata 2.2/2.3/2.4
    // (coroutines 1.11.0, serialization 1.11.0, stdlib 2.4.21, firebase-auth)
    // y hace fallar lintVitalRelease — AUNQUE el compilador Kotlin 2.4.21
    // compila bien y el APK se construye (BUILD SUCCESSFUL en assembleRelease).
    // Poner abortOnError = true hoy ROMPE la CI (el falso positivo del lector
    // viejo bloquea el release). Lint sigue corriendo y reportando; solo no
    // bloquea el release. El gate real sigue siendo testReleaseUnitTest.
    // PARA PASAR A abortOnError = true (próximo paso, requiere Android SDK):
    //   1) correr lint en CI y generar lint-baseline.xml con los falsos
    //      positivos del lector de metadata, o
    //   2) subir AGP a una versión cuyo lector de Lint acepte metadata 2.4.
    // Hasta entonces, este false es una excepción documentada con evidencia,
    // no un silenciamiento. NO quitar este comentario al cambiar el flag.
    lint {
        abortOnError = false
    }

    packaging {
        jniLibs {
            useLegacyPackaging = false
            pickFirsts += listOf("lib/arm64-v8a/libc++_shared.so")
            excludes += listOf(
                "lib/arm64-v8a/libomega_effect.so",
                "lib/armeabi-v7a/libomega_effect.so",
                "lib/x86/libomega_effect.so",
                "lib/x86_64/libomega_effect.so"
            )
        }
        resources {
            excludes += listOf(
                "META-INF/DEPENDENCIES",
                "META-INF/LICENSE",
                "META-INF/LICENSE.txt",
                "META-INF/license.txt",
                "META-INF/NOTICE",
                "META-INF/NOTICE.txt",
                "META-INF/notice.txt",
                "META-INF/ASL2.0",
                "META-INF/*.kotlin_module"
            )
        }
    }
}

dependencies {
    // ARCore: seguimiento de cámara y profundidad ambiental para capturas espaciales.
    implementation("com.google.ar:core:1.49.0")

    implementation("androidx.core:core-ktx:1.12.0")
    implementation("androidx.appcompat:appcompat:1.6.1")
    implementation("androidx.lifecycle:lifecycle-runtime-ktx:2.7.0")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.7.0")
    implementation("androidx.lifecycle:lifecycle-livedata-ktx:2.7.0")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.7.0")

    implementation("androidx.compose.ui:ui:1.6.0")
    implementation("androidx.webkit:webkit:1.12.1")
    implementation("androidx.compose.ui:ui-tooling-preview:1.6.0")
    implementation("androidx.compose.material3:material3:1.2.0")
    implementation("androidx.compose.material:material-icons-extended:1.7.8")
    implementation("androidx.compose.runtime:runtime-livedata:1.6.0")

    implementation("androidx.activity:activity-compose:1.8.2")
    implementation("androidx.navigation:navigation-compose:2.7.7")

    implementation("com.google.android.material:material:1.11.0")
    implementation("androidx.media:media:1.8.0")

    implementation("androidx.security:security-crypto-ktx:1.1.0")

    implementation("org.tensorflow:tensorflow-lite:2.14.0")
    implementation("org.tensorflow:tensorflow-lite-support:0.4.4")

    implementation("org.jetbrains.kotlinx:kotlinx-serialization-json:1.11.0")
    implementation("org.jetbrains.kotlinx:kotlinx-serialization-core:1.11.0")
    implementation("com.google.code.gson:gson:2.15.0")

    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-core:1.11.0")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.11.0")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-play-services:1.11.0")

    // T8/510 — WorkManager: flush + sondeo de perfil en fondo cuando la
    // app está cerrada (OrganismFlushWorker). Versión 2.9.0: estable
    // conocida, compatible con el stack fijado del proyecto (AGP 8.5.2,
    // compileSdk 35, Kotlin 2.4.21). El proyecto NO tiene catálogo de
    // versiones (no hay gradle/libs.versions.toml); la línea actual de
    // WorkManager es 2.12.0 (sep 2026) — subir a ella es decisión aparte,
    // no parte de T8. Solo se usa work-runtime-ktx (CoroutineWorker);
    // sin work-testing (no hay tests de worker en este frente).
    implementation("androidx.work:work-runtime-ktx:2.9.0")

    // OmniRoute (2026-11-14, v2.5.443): cliente HTTP del gateway LLM gratis
    // (endpoint OpenAI-compatible). OkHttp por su streaming SSE limpio.
    implementation("com.squareup.okhttp3:okhttp:4.12.0")

    implementation(platform("com.google.firebase:firebase-bom:35.1.0"))
    implementation("com.google.firebase:firebase-firestore")
    implementation("com.google.firebase:firebase-auth")
    implementation("com.google.firebase:firebase-appcheck-debug:20.1.0") {
        exclude(group = "org.jetbrains.kotlinx", module = "kotlinx-coroutines-core")
        exclude(group = "org.jetbrains.kotlinx", module = "kotlinx-coroutines-core-jvm")
        exclude(group = "org.jetbrains.kotlinx", module = "kotlinx-coroutines-android")
        exclude(group = "org.jetbrains.kotlinx", module = "kotlinx-serialization-json")
        exclude(group = "org.jetbrains.kotlinx", module = "kotlinx-serialization-json-jvm")
        exclude(group = "org.jetbrains.kotlinx", module = "kotlinx-serialization-core")
        exclude(group = "org.jetbrains.kotlinx", module = "kotlinx-serialization-core-jvm")
    }

    // Firebase Generative AI (Firebase AI Logic en BoM 34.x)
    implementation("com.google.firebase:firebase-ai")

    // Legacy Google AI Client (fallback si Firebase no está disponible)
    implementation("com.google.ai.client.generativeai:generativeai:0.9.0")

    implementation("io.coil-kt:coil-compose:2.7.0")
    implementation("io.coil-kt:coil-video:2.7.0")

    testImplementation("junit:junit:4.13.2")
    // Required by IvannaMemoryArchitectureTest (Robolectric + ApplicationProvider).
    testImplementation("androidx.test:core:1.6.1")
    testImplementation("org.robolectric:robolectric:4.14.1")
}

tasks.register("validateUnifiedVersion") {
    doLast {
        val vp = Properties()
        rootProject.file("version.properties").inputStream().use { stream -> vp.load(stream) }
        val moduleProp = rootProject.file("magisk_module/module.prop").readLines()
        val moduleVersion = moduleProp.firstOrNull { it.startsWith("version=") }?.substringAfter("=")?.removePrefix("v")
        val moduleCode = moduleProp.firstOrNull { it.startsWith("versionCode=") }?.substringAfter("=")
        check(moduleVersion == vp.getProperty("versionName") && moduleCode == vp.getProperty("versionCode")) {
            "❌ DESALINEACIÓN DE VERSIÓN: version.properties=${vp.getProperty("versionName")}(${vp.getProperty("versionCode")}) " +
                "pero module.prop=${moduleVersion}(${moduleCode}). Edita version.properties y sincroniza module.prop."
        }
        // E2-3: las otras 2 piezas visibles también deben llevar la versión actual.
        val versionName = vp.getProperty("versionName")
        val versionCode = vp.getProperty("versionCode")
        val changelogFirst = rootProject.file("CHANGELOG.md").readLines()
            .firstOrNull { it.startsWith("# v") } ?: ""
        check(changelogFirst.contains("v$versionName") && changelogFirst.contains("($versionCode)")) {
            "❌ CHANGELOG desalineado: la primera entrada debe ser `# v$versionName ($versionCode) ...`, " +
                "pero es `$changelogFirst`. Actualiza CHANGELOG.md con la versión actual."
        }
        val readme = rootProject.file("README.md").readText()
        check(readme.contains("version-$versionName") && readme.contains("releases/tag/v$versionName")) {
            "❌ README desalineado: el badge y el enlace al release deben llevar v$versionName. " +
                "Actualiza README.md con la versión actual."
        }
        logger.lifecycle("✅ Unified Version: ${vp.getProperty("versionName")} (${vp.getProperty("versionCode")}) — APK == módulo == CHANGELOG == README")
    }
}
tasks.named("preBuild") { dependsOn("validateUnifiedVersion") }

// ── Seguridad anti-piratería (v2.5.369): genera el pin de certificado ──────
// Lee el SHA-256 del certificado del keystore que firma ESE build y lo
// escribe en app/src/main/cpp/security/ivanna_build_pins.h (generado,
// gitignored). IntegrityGate.kt compara en runtime el cert del APK contra
// ese pin (detecta re-firma). La tarea FALLA si no puede generar el pin:
// un build release sin pin quedaría bloqueado fail-closed. Usa la misma
// lógica de keystore que signingConfig (KEYSTORE_FILE o
// ~/.android/debug.keystore; storepass/alias "android"/"androiddebugkey").
tasks.register<Exec>("generateSecurityPins") {
    val keystoreFile = providers.environmentVariable("KEYSTORE_FILE")
        .orElse(file("${System.getProperty("user.home")}/.android/debug.keystore").absolutePath)
    val storePass = providers.environmentVariable("KEYSTORE_PASSWORD")
        .orElse("android")
    val keyAlias = providers.environmentVariable("KEY_ALIAS")
        .orElse("androiddebugkey")
    commandLine(
        "python3",
        "${projectDir}/../tools/security/generate_build_pins.py",
        "--keystore", keystoreFile.get(),
        "--storepass", storePass.get(),
        "--alias", keyAlias.get(),
        "--out", "${projectDir}/src/main/cpp/security/ivanna_build_pins.h"
    )
}

// El pin de certificado se genera antes de compilar el código nativo
// (ivanna_integrity.cpp lo incluye en build-time).
tasks.named("preBuild") { dependsOn("generateSecurityPins") }

// ── Seguridad anti-piratería fase 2: hash de la .so en runtime ────────────
// Tras externalNativeBuild, hashea libivanna_omega.so y escribe el asset
// ivanna_so_hashes.txt ("libivanna_omega.so <sha256>") en el source set DE
// LA VARIANTE (app/src/<variante>/assets/): cada variante lleva SU hash y
// AGP lo empaqueta solo en su APK como assets/ivanna_so_hashes.txt.
// IntegrityGate.kt (paso 4) compara en runtime el hash de la .so instalada
// contra este asset (detecta sustitución de la .so por una copia modificada).
// La tarea FALLA si la .so no existe (el script sale con error): un APK
// release sin asset quedaría bloqueado fail-closed por IntegrityGate, así
// que es mejor fallar el build que empaquetar sin asset. La CI verifica que
// el APK contenga el asset (ver .github/workflows/build.yml).
androidComponents {
    onVariants { variant ->
        val variantName = variant.name // "demoRelease" / "fullRelease" / "demoDebug" / "fullDebug" (con sabores)
        val capName = variantName.replaceFirstChar { it.uppercase() }
        val genTask = tasks.register<Exec>("generateSoHashes$capName") {
            dependsOn("externalNativeBuild$capName")
            // FIX (2026-11-09, falso positivo que bloqueaba TODA instalación
            // release): AGP strippea la .so al empaquetar (quita .symtab), así
            // que la .so del APK tiene OTRO hash que el intermedio de CMake
            // (sin strippear) que se hasheaba antes. IntegrityGate paso 4
            // comparaba el asset contra la .so instalada -> mismatch siempre
            // -> isLocked=true -> DSP/ADE/control loop muertos (RMS 0,
            // clasificador SILENCIO, "ADE no pudo iniciarse" cada 45 s).
            // Verificado en el APK v2.5.369: asset 40c16e7c… vs .so del APK
            // dc5dc3d8… (strippeada, 2.481.456 B). Se hashea la .so
            // STRIPPEADA que realmente se empaqueta (salida de
            // strip<Variant>DebugSymbols); si no existe (debug no strippea),
            // se usa el intermedio de CMake.
            dependsOn(tasks.matching { it.name == "strip${capName}DebugSymbols" })
            // (v2.5.529, sabores): la carpeta de CMake se llama por
            // variante tal cual ("demoRelease"), NO en minúsculas
            // ("demorelease" no existe). Antes valía el lowercase
            // porque solo había "release"/"debug".
            val cmakeSoPath = layout.buildDirectory.file(
                "intermediates/cmake/${variantName}/obj/arm64-v8a/libivanna_omega.so"
            )
            // FIX (v2.5.529, CI run 47680306539): UN asset por VARIANTE.
            // Antes todas las variantes escribían el MISMO archivo
            // src/main/assets/ivanna_so_hashes.txt: con un solo sabor
            // (<=528) no se notaba, pero al construir demoRelease +
            // fullRelease juntos Gradle tumba el build
            // (WorkValidationException: mergeFullReleaseAssets usa la
            // salida de generateSoHashesDemoRelease sin depender de
            // ella) y, peor, la última variante en correr imponía SU
            // hash a los DOS APKs (si las .so strippeadas difieren,
            // IntegrityGate bloquearía una variante en el teléfono).
            // Cada variante escribe su asset en SU source set
            // (src/<variante>/assets), que AGP empaqueta solo en esa
            // variante y con el mismo nombre dentro del APK
            // (assets/ivanna_so_hashes.txt) que lee IntegrityGate.
            // El archivo es generado: va en .gitignore, nunca se
            // commitea (como antes el de src/main/assets).
            val outFile = file("${projectDir}/src/${variantName}/assets/ivanna_so_hashes.txt")
            // FIX (2026-11-09, CI run 42583087688): NO declarar la .so
            // strippeada como inputs.file(): Gradle valida que los inputs
            // existan y la .so strippeada no existe hasta que
            // strip<Variant>DebugSymbols corre, así que la validación
            // (WorkValidationException) mataba el build antes de ejecutar.
            // La .so strippeada se resuelve en doFirst (tras el strip, por
            // el dependsOn) y en release el build falla con mensaje claro
            // si no está. El input cmakeSoPath basta para el up-to-date
            // check (la strippeada deriva de ella, determinista).
            inputs.file(cmakeSoPath)
            outputs.file(outFile)
            // La elección se resuelve en ejecución: la .so strippeada existe
            // solo si AGP strippeó (release); en debug se usa el intermedio.
            // En release, si no hay .so strippeada, el build FALLA con
            // mensaje claro en vez de empaquetar un hash que no coincide.
            // FIX (2026-11-09, CI run 42585350769): búsqueda DINÁMICA de la
            // .so strippeada. La ruta fija
            // intermediates/stripped_native_libs/<variant>/out/lib/arm64-v8a/
            // NO existe tras stripReleaseDebugSymbols en AGP 8.5.2 (el
            // doFirst anterior fallaba con 'no se encontró la .so
            // strippeada'). Se busca cualquier libivanna_omega.so bajo un
            // directorio stripped_native_libs en el buildDir; si no hay,
            // el error lista TODOS los candidatos para diagnosticar la
            // ruta real en vez de adivinarla.
            doFirst {
                val cmake = cmakeSoPath.get().asFile
                val buildDir = layout.buildDirectory.get().asFile
                val candidates = buildDir.walkTopDown()
                    .filter { it.isFile && it.name == "libivanna_omega.so" }
                    .toList()
                // FIX (v2.5.529, CI run 47680306539): buscar SOLO la .so
                // strippeada DE ESTA variante. Sin el filtro, con
                // demo+full en el mismo build firstOrNull podía
                // devolver la .so de la OTRA variante y el asset
                // llevaría el hash equivocado (IntegrityGate bloquearía
                // esa variante en el teléfono, ver 2026-11-09).
                val stripped = candidates.firstOrNull { "stripped_native_libs/$variantName/" in it.path }
                val so = when {
                    stripped != null -> stripped
                    // (v2.5.529, sabores): "release" ahora es
                    // "demoRelease"/"fullRelease".
                    variantName.endsWith("Release") -> throw GradleException(
                        "generateSoHashes: no se encontró libivanna_omega.so bajo stripped_native_libs. " +
                        "Candidatos en ${buildDir.absolutePath}: " +
                        (candidates.joinToString(", ") { it.absolutePath }.ifEmpty { "(ninguno)" }) +
                        ". Sin la .so strippeada el asset llevaría el hash del intermedio de CMake y el " +
                        "IntegrityGate bloquearía la instalación release."
                    )
                    else -> cmake
                }
                logger.lifecycle("generateSoHashes: hasheando ${so.absolutePath}")
                commandLine(
                    "python3",
                    "${projectDir}/../tools/security/generate_so_hashes.py",
                    "--so", so.absolutePath,
                    "--out", outFile.absolutePath
                )
            }
        }
        // El asset debe existir antes de empaquetar los assets del APK.
        // matching+configureEach (perezoso): merge<Variant>Assets aún no existe
        // cuando corre onVariants; tasks.named lo resolvería con error y
        // rompería la configuración completa de Gradle (CI 42539043243).
        // La regla se aplica cuando AGP crea la tarea.
        tasks.matching { it.name == "merge${capName}Assets" }.configureEach {
            dependsOn(genTask)
        }
        // Las tareas de Lint leen el directorio de assets (incluido
        // ivanna_so_hashes.txt) sin declarar dependencia: Gradle 8.9 lo
        // rechaza con WorkValidationException (CI 42567801291). Mismo patrón
        // perezoso: las tareas Lint pueden no existir aún en onVariants.
        tasks.matching { it.name == "lintVitalAnalyze${capName}" }.configureEach {
            dependsOn(genTask)
        }
        tasks.matching { it.name == "generate${capName}LintVitalReportModel" }.configureEach {
            dependsOn(genTask)
        }
    }
}

configurations.all {
    resolutionStrategy {
        force(
            "org.jetbrains.kotlin:kotlin-stdlib:2.4.21",
            "org.jetbrains.kotlin:kotlin-stdlib-common:2.4.21",
            "org.jetbrains.kotlinx:kotlinx-coroutines-core:1.11.0",
            "org.jetbrains.kotlinx:kotlinx-coroutines-android:1.11.0",
            "org.jetbrains.kotlinx:kotlinx-coroutines-play-services:1.11.0",
            "org.jetbrains.kotlinx:kotlinx-serialization-core:1.11.0",
            "org.jetbrains.kotlinx:kotlinx-serialization-json:1.11.0"
        )
    }
}

kotlin {
    compilerOptions {
        jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
        // NOTA 2026-11-09 (fix CI 375): se ELIMINÓ "-Xmetadata-version=2.1.0".
        // Ese flag obligaba al compilador a esperar metadata 2.0.0 y rechazaba
        // las librerías (kotlin-stdlib 2.4.0, coroutines 2.2.0, serialization
        // 2.3.0) en :app:compileReleaseUnitTestKotlin -> BUILD FAILED.
        // El workaround ya no hace falta: el root build.gradle.kts fuerza
        // R8 9.1.56, que sí lee metadata Kotlin 2.4. El compilador 2.4.21
        // emite metadata 2.4.0 nativa, compatible con todas las dependencias.
        // NOTA 2026-11-10 (fix CI 386, corrección): el error "expected version
        // is 2.0.0" NO era del compilador (2.4.21 compila bien) sino de LINT
        // (AGP 8.5.2, lector Kotlin 2.0.0) en lintVitalRelease. Ver el bloque
        // lint { abortOnError = false } abajo. NO volver a poner el flag aquí.
    }
}
