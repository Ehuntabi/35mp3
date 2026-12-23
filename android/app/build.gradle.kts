plugins {
    id("com.android.application")
}

android {
    namespace = "com.joint.mp3sender"
    compileSdk = 36

    defaultConfig {
        applicationId = "com.joint.mp3sender"
        minSdk = 29
        targetSdk = 35
        versionCode = ((project.findProperty("appVersionCode") as String?) ?: "1").toInt()
        versionName = (project.findProperty("appVersionName") as String?) ?: "1.0.0"
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            signingConfig = signingConfigs.getByName("debug")
        }
    }
}
