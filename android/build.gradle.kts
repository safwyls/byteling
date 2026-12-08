plugins {
    // AGP 9 compiles Kotlin itself (built-in Kotlin), so there's no kotlin.android plugin; the Compose
    // compiler plugin's version sets the Kotlin version.
    id("com.android.application") version "9.5.3" apply false
    id("org.jetbrains.kotlin.plugin.compose") version "2.5.0" apply false
}
