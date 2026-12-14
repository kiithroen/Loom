import java.util.Properties

plugins {
    id("com.android.application")
}

// 게임마다 제품 플레이버 하나. 플레이버는 네이티브 라이브러리(CMake 대상), 앱 ID, 에셋 폴더를 정한다
data class LoomGame(
    val flavor: String,
    val applicationId: String,
    val libName: String,
    val gameDir: String,
    val assetDirs: List<Pair<String, List<String>>>  // 폴더 이름, 복사할 확장자들
)

val loomGames = listOf(
    LoomGame("topview", "com.loom.game", "loom_topview", "TopView",
        listOf("Scripts" to listOf("loom"), "Rooms" to listOf("txt"), "Assets" to listOf("png"), "Data" to listOf("json"))),
    LoomGame("sideview", "com.loom.sideview", "loom_sideview", "SideView",
        listOf("Scripts" to listOf("loom"), "Rooms" to listOf("ldtk"), "Assets" to listOf("png", "json"))),
    LoomGame("survivor", "com.loom.survivor", "loom_survivor", "Survivor",
        listOf("Scripts" to listOf("loom"), "Assets" to listOf("png")))
)

fun generatedAssetsDir(game: LoomGame) = layout.buildDirectory.dir("generated/loomAssets/${game.flavor}")

fun registerSyncAssetTask(game: LoomGame, targetSubdir: String, extensions: List<String>) =
    tasks.register("syncLoom${game.flavor.replaceFirstChar { it.uppercase() }}$targetSubdir") {
        val srcDir = file("../../Game/${game.gameDir}/$targetSubdir")
        val outDir = generatedAssetsDir(game).map { it.dir(targetSubdir) }
        inputs.dir(srcDir)
        inputs.property("extensions", extensions)
        outputs.dir(outDir)
        doLast {
            val targetDir = outDir.get().asFile
            targetDir.deleteRecursively()
            targetDir.mkdirs()
            // 하위 폴더까지 상대 경로('/' 구분) 순서로 모은다. 데스크톱 loom::ReadFolderFiles 와 같은 순서이고 점으로 시작하는 폴더는 건너뛴다
            val names = srcDir.walkTopDown()
                .onEnter { it == srcDir || !it.name.startsWith(".") }
                .filter { it.isFile && it.extension in extensions }
                .map { it.relativeTo(srcDir).invariantSeparatorsPath }
                .sorted()
                .toList()
            names.forEach { file("$srcDir/$it").copyTo(file("$targetDir/$it"), overwrite = true) }
            file("$targetDir/manifest.txt").writeText(
                names.joinToString("\n") + if (names.isNotEmpty()) "\n" else ""
            )
        }
    }

val syncAssetTasks = loomGames.flatMap { game ->
    game.assetDirs.map { (dir, extensions) -> registerSyncAssetTask(game, dir, extensions) }
}

// 프레임워크 공용 에셋(Framework/Assets, 디버그 글꼴)을 모든 플레이버 APK 의 assets/Framework/ 에 넣는다(Framework/AssetDir.h)
val frameworkAssetsDir = layout.buildDirectory.dir("generated/loomAssets/framework")
val syncFrameworkAssets = tasks.register<Sync>("syncLoomFrameworkAssets") {
    from("../../Framework/Assets")
    into(frameworkAssetsDir.map { it.dir("Framework") })
}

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
val releaseStorePassword = signingValue("storePassword", "LOOM_KEYSTORE_PASSWORD")
val releaseKeyAlias = signingValue("keyAlias", "LOOM_KEY_ALIAS")
val releaseKeyPassword = signingValue("keyPassword", "LOOM_KEY_PASSWORD")

android {
    namespace = "com.loom.game"
    compileSdk = 35
    ndkVersion = "27.2.12479018"

    defaultConfig {
        minSdk = 24
        targetSdk = 35
        versionCode = 2
        versionName = "1.1"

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
            }
        }
    }

    flavorDimensions += "game"
    productFlavors {
        loomGames.forEach { game ->
            create(game.flavor) {
                dimension = "game"
                applicationId = game.applicationId
                // AndroidManifest.xml 의 android.app.lib_name 이 이 값을 읽는다
                manifestPlaceholders["loomLibName"] = game.libName
                externalNativeBuild {
                    cmake {
                        // 인자가 같은 플레이버는 .cxx 구성 폴더를 같이 써서 서로의 출력을 덮으므로 게임 이름을 넘겨 나눈다
                        arguments += listOf("-DLOOM_ANDROID_GAME=${game.flavor}")
                        targets += listOf(game.libName)
                    }
                }
            }
        }
    }

    signingConfigs {
        if (releaseStoreFile != null) {
            create("release") {
                // 상대 경로는 Android/ 기준이다
                storeFile = rootProject.file(releaseStoreFile)
                storePassword = releaseStorePassword
                keyAlias = releaseKeyAlias
                keyPassword = releaseKeyPassword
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
            // 네이티브는 AGP 기본값 RelWithDebInfo 로 빌드하되 개발 기능(LOOM_DEV)은 끈다(Docs/build.md 구성)
            externalNativeBuild {
                cmake {
                    arguments += listOf("-DLOOM_DEV_FEATURES=OFF")
                }
            }
        }
        // 최적화한 개발 빌드. 디버그 불가 빌드라 네이티브는 릴리스처럼 RelWithDebInfo 이고 LOOM_DEV 는 켜 둔다.
        // 업로드 키 없이 설치하도록 디버그 키로 서명한다
        create("profile") {
            isDebuggable = false
            isJniDebuggable = false
            isMinifyEnabled = false
            signingConfig = signingConfigs.getByName("debug")
            matchingFallbacks += listOf("release")
        }
    }

    externalNativeBuild {
        cmake {
            path = file("../../CMakeLists.txt")
            version = "3.22.1"
        }
    }

    loomGames.forEach { game ->
        sourceSets[game.flavor].assets.srcDir(generatedAssetsDir(game))
    }
    // 서드파티 라이선스 고지(THIRD_PARTY_LICENSES.txt)를 모든 플레이버 APK 의 assets/ 맨 위에 넣는다
    sourceSets["main"].assets.srcDir("../../Licenses")
    sourceSets["main"].assets.srcDir(frameworkAssetsDir)
}

tasks.named("preBuild") {
    dependsOn(syncAssetTasks)
    dependsOn(syncFrameworkAssets)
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
tasks.matching { it.name.startsWith("pre") && it.name.endsWith("ReleaseBuild") }.configureEach {
    dependsOn(checkReleaseSigning)
}
