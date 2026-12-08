import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.plugin.compose")
}

android {
    namespace = "dev.byteling.app"
    compileSdk {   // 37.2: the current Compose libraries need the 37.1 APIs or later
        version = release(37) { minorApiLevel = 2 }
    }
    ndkVersion = "29.0.14206865"

    defaultConfig {
        applicationId = "dev.byteling.app"
        minSdk = 26
        targetSdk = 36
        versionCode = 22
        versionName = "1.4.0"
        ndk { abiFilters += listOf("arm64-v8a", "armeabi-v7a", "x86_64") }
        externalNativeBuild { cmake { arguments += "-DANDROID_STL=c++_static" } }
    }

    externalNativeBuild {
        cmake {
            path = file("src/main/cpp/CMakeLists.txt")
            version = "3.31.6"
        }
    }

    // The release key never goes in git. It comes from the environment (GitHub Actions decodes it from
    // repository secrets; see .github/workflows/android.yml) or a gitignored android/keystore.properties
    // with the same four names. Without it a release build stops, rather than quietly signing with
    // whatever key the machine has: an APK signed with another key won't install over Byteling.
    val keyProps = Properties().apply {
        val f = rootProject.file("keystore.properties")
        if (f.exists()) f.inputStream().use { load(it) }
    }
    fun key(name: String): String? = System.getenv(name) ?: keyProps.getProperty(name)
    val keystore = key("BYTELING_KEYSTORE")
    if (keystore == null) {
        tasks.configureEach {
            if (name == "packageRelease") doFirst {
                throw GradleException("No release key: set BYTELING_KEYSTORE, BYTELING_KEYSTORE_PASSWORD, " +
                    "BYTELING_KEY_ALIAS and BYTELING_KEY_PASSWORD (or put them in android/keystore.properties)")
            }
        }
    }
    signingConfigs {
        if (keystore != null) create("release") {
            storeFile = file(keystore)
            storePassword = key("BYTELING_KEYSTORE_PASSWORD")
            keyAlias = key("BYTELING_KEY_ALIAS")
            keyPassword = key("BYTELING_KEY_PASSWORD")
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            signingConfig = signingConfigs.findByName("release")
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    buildFeatures { compose = true }
    // The game's sounds: the same clips the AMOLED-1.8 plays, stored uncompressed so SoundPool
    // and MediaPlayer can open them straight from the APK.
    sourceSets["main"].assets.directories.add("../../sounds/src")
    androidResources { noCompress += "wav" }
}

kotlin {
    compilerOptions {
        jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17)
    }
}

dependencies {
    val bom = platform("androidx.compose:compose-bom:2026.12.00")
    implementation(bom)
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.foundation:foundation")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-core")
    implementation("androidx.activity:activity-compose:1.13.0")
    implementation("androidx.core:core-ktx:1.19.1")
    implementation("androidx.lifecycle:lifecycle-viewmodel-compose:2.11.1")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.11.1")
    implementation("androidx.work:work-runtime-ktx:2.12.0")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.11.0")
    testImplementation("junit:junit:4.13.2")
}
