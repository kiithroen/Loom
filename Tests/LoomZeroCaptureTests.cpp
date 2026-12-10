// LoomZero 캡처 장면 테스트: 장면 스크립트(CaptureScenes/*.loom)가 캡처 호스트 매니페스트로 컴파일되는지(장면 이름·조상 제외·고정 방),
// 조상 스크립트를 원문에서 찾는 규칙, 모든 장면을 화면 없이 끝까지 돌려 장면이 남긴 검사(Check)가 모두 예인지 본다

#include "Game/LoomZero/CaptureScript.h"
#include "LoomZeroTestSupport.h"

using namespace loomzero_test;

namespace {

const fs::path kSceneDir = fs::path(LOOM_LOOMZERO_DIR) / capture::kSceneScriptDir;

// 장면 스크립트가 캡처 호스트 매니페스트(CaptureScenes/host_manifest.json, build.bat 이 캡처 도구의 --dump-host 로 갱신한다)로
// 컴파일되는지 본다. 조상(뼈대) 스크립트는 장면 목록에 들지 않고, 장면 이름(스크립트 이름의 ASCII 소문자)이 겹치지 않고 기본 장면 스크립트가
// 있어야 하며, 고정 방(CaptureScenes/Rooms/*.txt)마다 같은 이름의 장면 스크립트가 있고 방 텍스트로 읽혀야 한다(CaptureScript.h 의 규약)
bool RunCaptureSceneScriptsTest(std::string& reason) {
    std::ifstream manifestFile(kSceneDir / "host_manifest.json", std::ios::binary);
    if (!manifestFile) {
        reason = "CaptureScenes/host_manifest.json 을 열 수 없다";
        return false;
    }
    std::ostringstream manifest;
    manifest << manifestFile.rdbuf();
    loom::ScriptRuntime runtime;
    std::string error;
    if (!runtime.Host().ImportManifestJson(manifest.str(), &error)) {
        reason = "캡처 호스트 매니페스트를 읽지 못했다: " + error;
        return false;
    }
    std::vector<std::string> scenes;
    if (!capture::LoadSceneScripts(runtime, kSceneDir, scenes, error)) {
        reason = "장면 스크립트 컴파일 실패: " + error;
        return false;
    }
    if (scenes.size() >= runtime.Module()->scripts.size()) {
        reason = "장면이 상속하는 조상 스크립트가 장면 목록에서 빠지지 않았다";
        return false;
    }
    std::vector<std::string> names;
    for (const std::string& script : scenes) {
        std::string scene = capture::SceneNameOf(script);
        if (std::find(names.begin(), names.end(), scene) != names.end()) {
            reason = "장면 이름이 겹친다: " + scene;
            return false;
        }
        names.push_back(std::move(scene));
    }
    if (capture::FindSceneScript(scenes, "").empty()) {
        reason = "기본 장면 스크립트 " + std::string(capture::kDefaultSceneScript) + " 가 없다";
        return false;
    }
    if (!fs::exists(kSceneDir / capture::kFixedRoomDir)) {
        return true;
    }
    std::vector<loom::FolderFile> rooms;
    if (!loom::ReadFolderFiles(kSceneDir / capture::kFixedRoomDir, ".txt", "고정 방", rooms, error)) {
        reason = error;
        return false;
    }
    for (const loom::FolderFile& file : rooms) {
        const fs::path path(file.name);
        const std::string name = path.stem().string();
        if (path.has_parent_path() || std::find(scenes.begin(), scenes.end(), name) == scenes.end()) {
            reason = "고정 방 " + file.name + " 에 맞는 장면 스크립트가 없다";
            return false;
        }
        loomzero::Room room;
        if (!loomzero::ParseRoom(name, file.text, room, error)) {
            reason = "고정 방을 읽지 못했다: " + error;
            return false;
        }
    }
    return true;
}

// 조상 찾기는 `script 이름 : 조상` 의 조상만 모으고 주석·문자열 안의 같은 꼴은 보지 않는다. 결과는 이름 오름차순이고 겹치지 않는다
bool RunCaptureSceneAncestorsTest(std::string& reason) {
    const std::vector<loom::FolderFile> files = {
        {"B.loom", "// script X : Commented\nscript B : Skeleton\n{\n    void F() { Log(\"script Y : Quoted \\\" script Z : Escaped\"); }\n}\n"},
        {"A.loom", "/* script W : Blocked */ script A : Skeleton { }\nscript C : Base { }\nscript D { }\n"},
    };
    const std::vector<std::string> ancestors = capture::FindAncestorScripts(files);
    const std::vector<std::string> expected = {"Base", "Skeleton"};
    if (ancestors != expected) {
        std::string got;
        for (const std::string& name : ancestors) {
            got += (got.empty() ? "" : ",") + name;
        }
        reason = "조상이 Base,Skeleton 이 아니라 [" + got + "] 이다";
        return false;
    }
    return true;
}

// 모든 장면을 캡처 도구와 같은 순서(장면 스크립트 읽기 → 월드 읽기 → 턴·Step 되풀이)로 끝까지 돌린다. 화면은 그리지 않고 찍은 장 수만 센다.
// 장면마다 새 월드·런타임을 세우고, 장면이 바꾼 튜닝(SetTuningBool)은 다음 장면 전에 읽은 값으로 되돌린다.
// 장면 스크립트 오류, 안전 한도 초과, 아니오인 검사, 게임 월드 런타임 오류, 한 장도 찍지 않은 장면을 모두 모아 실패로 적는다
bool RunCaptureSceneChecksTest(std::string& reason) {
    std::vector<std::string> scenes;
    std::string error;
    {
        loomzero::World world;
        loom::ScriptRuntime runtime;
        capture::SceneHost host(world, runtime.Host());
        if (!capture::LoadSceneScripts(runtime, kSceneDir, scenes, error)) {
            reason = "장면 스크립트 로드 실패: " + error;
            return false;
        }
    }
    std::string failures;
    for (const std::string& script : scenes) {
        TuningGuard tuning;
        loomzero::World world;
        loom::ScriptRuntime runtime;
        capture::SceneHost host(world, runtime.Host());
        std::vector<std::string> loaded;
        if (!capture::LoadSceneScripts(runtime, kSceneDir, loaded, error) ||
            !capture::LoadSceneWorld(world, fs::path(LOOM_LOOMZERO_DIR), script, error)) {
            failures += capture::SceneNameOf(script) + " 장면: 읽기 실패: " + error + "\n";
            continue;
        }
        int frames = 0;
        host.SetCapture([&frames](const std::string&) { ++frames; });
        std::string report;
        if (!capture::RunScene(runtime, host, world, script, report)) {
            failures += report;
        } else if (frames == 0) {
            failures += capture::SceneNameOf(script) + " 장면: 찍은 화면이 없다\n";
        }
    }
    if (!failures.empty()) {
        failures.pop_back();
        reason = failures;
        return false;
    }
    return true;
}

}  // namespace

void RunLoomZeroCaptureTests(int& passed, int& failed) {
    RunTest("LoomZero/capture_scene_scripts", RunCaptureSceneScriptsTest, passed, failed);
    RunTest("LoomZero/capture_scene_ancestors", RunCaptureSceneAncestorsTest, passed, failed);
    RunTest("LoomZero/capture_scene_checks", RunCaptureSceneChecksTest, passed, failed);
}
