import java.util.Properties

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

val syncLoomScripts = registerSyncAssetTask("syncLoomScripts", "../../Game/TopView/Scripts", "Scripts", "loom")
val syncLoomRooms = registerSyncAssetTask("syncLoomRooms", "../../Game/TopView/Rooms", "Rooms", "txt")
val syncLoomAssets = registerSyncAssetTask("syncLoomAssets", "../../Game/TopView/Assets", "Assets", "png")
val syncLoomData = registerSyncAssetTask("syncLoomData", "../../Game/TopView/Data", "Data", "json")

// 릴리스 서명 정보. Android/keystore.properties(git 에 올리지 않는다)를 먼저 보고, 거기 없는 키는 환경변수에서 읽는다
val keystoreProps = Properties().apply {
    val file = rootProject.file("keystore.properties")
    if (file.isFile) {
        file.inputStream().use { load(it) }
    }
}
fun signingValue(key: String, env: String): String? =
    (keystoreProps.getProperty(key) ?: System.getenv(env))?.takeIf { it.isNotBlank() }
val releaseStoreFile = signingValue("storeFile", "LOOM_KEYSTORE_FILE")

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
                targets += listOf("loom_topview")
            }
        }
    }

    signingConfigs {
        if (releaseStoreFile != null) {
            create("release") {
                // 상대 경로는 Android/ 기준이다
                storeFile = rootProject.file(releaseStoreFile)
                storePassword = signingValue("storePassword", "LOOM_KEYSTORE_PASSWORD")
                keyAlias = signingValue("keyAlias", "LOOM_KEY_ALIAS")
                keyPassword = signingValue("keyPassword", "LOOM_KEY_PASSWORD")
            }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            signingConfig = signingConfigs.findByName("release")
            // 스토어 콘솔이 네이티브 크래시 스택을 함수 이름으로 풀도록 심볼 표를 AAB 에 넣는다
            ndk {
                debugSymbolLevel = "SYMBOL_TABLE"
            }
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

// 서명하지 않은 릴리스 묶음은 스토어에 올릴 수 없으므로, 네이티브 빌드에 들어가기 전에 멈춘다
val checkReleaseSigning = tasks.register("checkReleaseSigning") {
    val storeOk = releaseStoreFile != null && rootProject.file(releaseStoreFile).isFile
    val propsOk = !releaseStorePassword.isNullOrBlank() &&
        !releaseKeyAlias.isNullOrBlank() &&
        !releaseKeyPassword.isNullOrBlank()
    doLast {
        if (!storeOk || !propsOk) {
            throw GradleException(
                "릴리스 서명 정보가 없거나 keystore 파일이 없다. Android/keystore.properties 나 LOOM_KEYSTORE_* 환경변수를 확인한다(Docs/build.md)"
            )
        }
    }
}
tasks.matching { it.name == "preReleaseBuild" }.configureEach {
    dependsOn(checkReleaseSigning)
}
