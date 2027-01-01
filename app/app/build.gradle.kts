plugins {
  id("com.android.application")
}

android {
  namespace = "com.smart2k.player"
  compileSdk = 36

  defaultConfig {
    applicationId = "com.smart2k.player"
    minSdk = 26
    targetSdk = 36
    versionCode = 1
    versionName = "1.0.0-sd695"

    ndk {
      abiFilters += "arm64-v8a"
    }
  }

  buildTypes {
    debug {
      isMinifyEnabled = false
      applicationIdSuffix = ".debug"
    }
    release {
      isMinifyEnabled = false
    }
  }

  compileOptions {
    sourceCompatibility = JavaVersion.VERSION_17
    targetCompatibility = JavaVersion.VERSION_17
  }

  buildFeatures {
    viewBinding = true
    compose = false
    buildConfig = true
  }

  packaging {
    jniLibs {
      useLegacyPackaging = true
    }
    resources {
      excludes += "/META-INF/{AL2.0,LGPL2.1}"
    }
  }
}

dependencies {
  // ZERO Jetpack Compose dependencies — 100% pure Kotlin + Android XML Views + ViewBinding.
  implementation("androidx.core:core-ktx:1.15.0")
  implementation("androidx.appcompat:appcompat:1.7.1")
  implementation("com.google.android.material:material:1.13.0")
  implementation("androidx.constraintlayout:constraintlayout:2.2.0")
  implementation("androidx.recyclerview:recyclerview:1.4.0")
  implementation("androidx.activity:activity-ktx:1.10.1")
  implementation("androidx.lifecycle:lifecycle-runtime-ktx:2.8.7")
  implementation("io.github.marlboro-advance:mpv-android:1.0.0")
}
