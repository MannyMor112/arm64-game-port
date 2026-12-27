import java.util.Properties

plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
    id("org.jetbrains.kotlin.plugin.compose")
    id("org.jetbrains.kotlin.plugin.serialization")
}

// The signing key lives outside the repository. See store/README.md.
val keystoreProps = Properties().apply {
    val f = file(System.getenv("RECOMP_STORE_KEYS") ?: "${System.getProperty("user.home")}/.config/recomp-store").resolve("keystore.properties")
    if (f.exists()) f.inputStream().use { load(it) }
}

android {
    namespace = "io.github.mannymor112.store"
    compileSdk = 36

    defaultConfig {
        applicationId = "io.github.mannymor112.store" // permanent: a new ID is a different app
        minSdk = 29
        targetSdk = 36
        versionCode = 1
        versionName = "1.0.0"
    }

    signingConfigs {
        create("release") {
            if (keystoreProps.isNotEmpty()) {
                storeFile = file(keystoreProps.getProperty("storeFile"))
                storePassword = keystoreProps.getProperty("storePassword")
                keyAlias = keystoreProps.getProperty("keyAlias")
                keyPassword = keystoreProps.getProperty("keyPassword")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"), "proguard-rules.pro")
            // Without the key the build stays unsigned instead of silently using a debug key.
            signingConfig = if (keystoreProps.isNotEmpty()) signingConfigs.getByName("release") else null
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    buildFeatures {
        compose = true
        buildConfig = true
    }
    packaging { resources.excludes += setOf("/META-INF/{AL2.0,LGPL2.1}", "DebugProbesKt.bin") }
    lint {
        abortOnError = true
        checkDependencies = false
    }
    testOptions {
        unitTests.isIncludeAndroidResources = true
        unitTests.all { t ->
            t.maxHeapSize = "1536m"
            t.testLogging { events("passed", "failed", "skipped"); exceptionFormat = org.gradle.api.tasks.testing.logging.TestExceptionFormat.FULL }
            // On linux/aarch64 use tools/run_tests.sh: Robolectric has no graphics and no SQLite for it.
            t.filter { if (System.getProperty("os.arch") == "aarch64") { excludeTestsMatching("*.AppTest"); excludeTestsMatching("*.ScreensTest") } }
            t.systemProperty("store.shots", layout.buildDirectory.dir("screens").get().asFile.path)
            providers.gradleProperty("storeCatalog").orNull?.let { t.systemProperty("store.catalog", it) }
        }
    }
}

kotlin { compilerOptions { jvmTarget.set(org.jetbrains.kotlin.gradle.dsl.JvmTarget.JVM_17) } }

dependencies {
    implementation(platform("androidx.compose:compose-bom:2025.10.01"))
    implementation("androidx.compose.ui:ui")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.compose.material:material-icons-core")
    implementation("androidx.core:core-ktx:1.17.0")
    implementation("androidx.activity:activity-compose:1.11.0")
    implementation("androidx.lifecycle:lifecycle-runtime-compose:2.9.4")
    implementation("androidx.work:work-runtime-ktx:2.10.5")
    implementation("org.jetbrains.kotlinx:kotlinx-serialization-json:1.9.0")
    implementation("org.jetbrains.kotlinx:kotlinx-coroutines-android:1.10.2")
    implementation("com.squareup.okhttp3:okhttp:4.12.0")

    debugImplementation("androidx.compose.ui:ui-test-manifest")
    testImplementation(platform("androidx.compose:compose-bom:2025.10.01"))
    testImplementation("junit:junit:4.13.2")
    testImplementation("org.jetbrains.kotlinx:kotlinx-coroutines-test:1.10.2")
    testImplementation("com.squareup.okhttp3:mockwebserver:4.12.0")
    testImplementation("org.robolectric:robolectric:4.16")
    testImplementation("androidx.compose.ui:ui-test-junit4")
    testImplementation("androidx.test:core:1.7.0")
    testImplementation("androidx.work:work-testing:2.10.5")
}

/** Compiles the tests and writes their class path, so that tools/run_tests.sh can run groups of them side by side. */
abstract class WriteClasspath : DefaultTask() {
    @get:Classpath abstract val classpath: ConfigurableFileCollection
    @get:OutputFile abstract val output: RegularFileProperty
    @TaskAction fun write() = output.get().asFile.writeText(classpath.asPath)
}
tasks.register<WriteClasspath>("testClasspath") {
    output = layout.buildDirectory.file("test-classpath.txt")
}
afterEvaluate {
    tasks.named<WriteClasspath>("testClasspath") { classpath.from(tasks.named<Test>("testDebugUnitTest").get().classpath) }
}
