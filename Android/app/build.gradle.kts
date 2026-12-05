plugins {
    id("com.android.application")
}

val generatedAssetsDir = layout.buildDirectory.dir("generated/loomAssets")

fun registerSyncAssetTask(taskName: String, sourcePath: String, targetSubdir: String, extension: String) =
    tasks.register(taskName) {
        val srcDir = file(sourcePath)
        val outDir = generatedAssetsDir.map { it.dir(targetSubdir) }
        inputs.dir(srcDir)
        outputs.dir(outDir)
        doLast {
            val targetDir = outDir.get().asFile
            targetDir.deleteRecursively()
            targetDir.mkdirs()
            val files = srcDir.listFiles { f -> f.isFile && f.extension == extension }
                ?.sortedBy { it.name }
                ?: emptyList()
            files.forEach { it.copyTo(file("$targetDir/${it.name}"), overwrite = true) }
            file("$targetDir/manifest.txt").writeText(
                files.joinToString("\n") { it.name } + if (files.isNotEmpty()) "\n" else ""
            )
        }
    }

val syncLoomScripts = registerSyncAssetTask("syncLoomScripts", "../../Game/Scripts", "Scripts", "loom")
val syncLoomRooms = registerSyncAssetTask("syncLoomRooms", "../../Game/Rooms", "Rooms", "txt")
val syncLoomAssets = registerSyncAssetTask("syncLoomAssets", "../../Game/Assets", "Assets", "png")
val syncLoomData = registerSyncAssetTask("syncLoomData", "../../Game/Data", "Data", "json")

android {
    namespace = "com.loom.game"
    compileSdk = 35
    ndkVersion = "27.2.12479018"

    defaultConfig {
        applicationId = "com.loom.game"
        minSdk = 24
        targetSdk = 35
        versionCode = 1
        versionName = "1.0"

        ndk {
            abiFilters += listOf("arm64-v8a")
        }

        externalNativeBuild {
            cmake {
                arguments += listOf(
                    "-DLOOM_BUILD_CLI=OFF",
                    "-DLOOM_BUILD_TESTS=OFF",
                    "-DLOOM_BUILD_GAME=ON"
                )
                targets += listOf("loom_game")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
        }
    }

    externalNativeBuild {
        cmake {
            path = file("../../CMakeLists.txt")
            version = "3.22.1"
        }
    }

    sourceSets["main"].assets.srcDir(generatedAssetsDir)
}

tasks.named("preBuild") {
    dependsOn(syncLoomScripts, syncLoomRooms, syncLoomAssets, syncLoomData)
}
