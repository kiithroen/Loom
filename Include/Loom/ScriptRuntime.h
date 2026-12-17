#pragma once

#include "Loom/Api.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Loom/Compiler.h"
#include "Loom/Diagnostic.h"
#include "Loom/FolderList.h"
#include "Loom/Host.h"
#include "Loom/Proto.h"
#include "Loom/RuntimeTools.h"
#include "Loom/Scheduler.h"
#include "Loom/Value.h"

namespace loom {

// 모드 폴더 하나에 대한 스크립트 로드 결과
struct ModScriptLoadEntry {
    std::filesystem::path modDir;
    bool loaded = false;  // 최종 모듈에 포함됐는가
    // 빠진 사유: 폴더 읽기 실패, 대소문자 오류(CheckModOverlay, 줄마다 하나) 또는 이 모드를 얹은 후보의 오류. 격리하지 않아
    // 읽기 실패·대소문자 오류로 실패한 로드에서도 원인 모드에 채운다
    std::string error;
    std::vector<std::string> replacedFiles;  // 이 모드가 같은 상대 경로로 바꾼 앞선 층 파일들(OverlayByName 이 실제로 바꾼 것)
};

// ScriptRuntime::LoadDirectoryWithReport 의 결과 리포트
struct ScriptLoadReport {
    bool ok = false;  // 모듈을 바꿨는가(베이스만 살아도 true)
    // 모드를 하나 이상 빼고 모듈을 바꿨는가. ok 일 때만 참일 수 있고, 실패한 로드는 원인이 모드여도 거짓이다(원인은 error 로 본다)
    bool anyModFailed = false;
    // 실패하면 오류 전문이다(모드 읽기 실패·대소문자 오류로 실패했으면 원인 모드마다 "모드 <번호>(<폴더>): <오류>"). 성공해도 뺀 모드가 있으면
    // 비어 있지 않다: 뺀 모드마다 "모드 <번호>(<폴더>): <오류>" 덩어리를 잇고 첫 줄 머리말은 "모드를 빼고 읽었다: " 또는
    // "일부 모드를 빼고 읽었다: " 다. 뺀 모드가 없는 성공이면 비어 있다
    std::string error;
    std::vector<ModScriptLoadEntry> mods;  // 입력 mods 와 1:1 순서
};

// Loom 모듈 컴파일/역직렬화와 스케줄러·오류 수집을 묶은 헤드리스 스크립트 런타임
class LOOM_API ScriptRuntime {
public:
    // 새 모듈을 쓰기 전에 부르는 검사. 오류 메시지를 돌려주면 그 모듈을 버리고 지금 모듈·스케줄러를 그대로 둔다
    using ModuleCheck = std::function<std::optional<std::string>(const loom::Module&)>;
    void SetModuleCheck(ModuleCheck check) { moduleCheck_ = std::move(check); }

    // Load* 는 실패하면 지금 모듈·스케줄러를 그대로 둔다. 성공하면 옛 스케줄러의 트랙을 끊고(KillAll) 바꾼다.
    // 모듈마다 문자열 풀을 새로 만든다. 바꾸면 옛 모듈의 문자열(옛 StringId)은 풀과 함께 버려진다. 실패한 모듈의 문자열도 남지 않는다
    bool LoadSource(std::string_view source, std::string& error, int tickRate = kDefaultTickRate);
    bool LoadUnits(std::span<const loom::SourceUnit> units, std::string& error, int tickRate = kDefaultTickRate);
    // dir 와 하위 폴더의 *.loom 을 read 로 읽어 상대 경로 순서대로 합친다(ReadFolderFiles 계약).
    // mods 는 dir 위에 차례로 얹는 모드 스크립트 폴더(Mods/<모드>/Scripts)다. 폴더마다 read 로 읽고 같은 상대 경로 파일은 뒤 폴더 것으로
    // 바꾼다(OverlayByName). 앞선 층과 대소문자만 다른 경로는 그 모드의 오류다(CheckModOverlay).
    // 모드 파일의 유닛 이름은 모드 폴더 경로를 붙인 경로라 오류 위치에 어느 모드 파일인지 보인다.
    // 대소문자 오류는 컴파일 오류와 같이 다룬다: 아직 모듈이 없으면(첫 로드) 문제 모드만 빼고 읽고, 돌던 모듈이 있으면 실패한다.
    // error 는 ScriptLoadReport::error 그대로라 성공해도 뺀 모드가 있으면 비어 있지 않다
    bool LoadDirectory(const std::filesystem::path& dir, std::string& error, int tickRate = kDefaultTickRate,
                       FolderReader read = ReadFolderFiles, std::span<const std::filesystem::path> mods = {});
    // 개별 모드 격리 로드와 모드별 상세 리포트를 돌려준다. 격리는 첫 로드이거나 isolateOnReload 가 참일 때 한다: 읽기 실패·대소문자
    // 오류가 난 모드를 먼저 빼고, 나머지를 얹은 읽기가 실패하면 모드를 순서대로 하나씩 얹어(얹을 때마다 받아들인 층만으로 대소문자 검사를
    // 다시 본다) 정상 모드만 살린 새 모듈로 교체한다. 격리하지 않으면 읽기 실패·대소문자 오류가 곧 실패다. 돌던 모듈을 그대로 두는 실패는
    // report 로만 알리고 LastLoadReport 를 바꾸지 않는다
    bool LoadDirectoryWithReport(const std::filesystem::path& dir, std::span<const std::filesystem::path> mods,
                                 ScriptLoadReport& report, int tickRate = kDefaultTickRate,
                                 FolderReader read = ReadFolderFiles, bool isolateOnReload = false);
    // 지금 돌고 있는 모듈을 만든 로드의 리포트. 디렉터리가 아닌 Load* 로 바꿨으면 모드 없는 성공 리포트이고,
    // 모듈이 없으면 마지막으로 실패한 LoadDirectory* 의 리포트다
    const ScriptLoadReport& LastLoadReport() const { return lastLoadReport_; }
    bool LoadBytecode(std::span<const uint8_t> bytes, std::string& error);

    // 같은 모듈로 스케줄러를 새로 만든다. 옛 스케줄러의 트랙은 끊는다(KillAll)
    bool ResetScheduler(std::string* error = nullptr);
    void Tick();

    loom::Host& Host() { return host_; }
    const loom::Host& Host() const { return host_; }
    // 지금 모듈의 문자열 풀. 다음 Load* 가 성공하면 다른 풀로 바뀐다
    loom::StringPool& Strings() { return *strings_; }
    const loom::StringPool& Strings() const { return *strings_; }
    const loom::Module* Module() const { return module_.get(); }
    loom::Scheduler* Scheduler() { return scheduler_.get(); }
    const loom::Scheduler* Scheduler() const { return scheduler_.get(); }

    // 최근 런타임 오류(오래된 것이 앞, 개수 제한이 있어 넘치면 앞에서 버린다)
    const std::vector<loom::Diagnostic>& RuntimeErrors() const { return runtimeErrors_; }
    void ClearRuntimeErrors() { runtimeErrors_.clear(); }
    // 런타임 오류가 생길 때마다 Tick 안에서 한 번씩 부른다(로그용). 개수 제한과 Clear 에 상관없이 모든 오류를 받는다
    void SetRuntimeErrorSink(std::function<void(const loom::Diagnostic&)> sink) { errorSink_ = std::move(sink); }
    void SetTraceHooks(loom::TraceHooks hooks);

private:
    static std::string FormatDiagnostics(const std::vector<loom::Diagnostic>& diagnostics);
    bool ActivateModule(std::unique_ptr<loom::Module> nextModule, std::unique_ptr<loom::StringPool> nextStrings,
                        std::string& error);
    // 검증이 끝난 새 모듈·문자열 풀·스케줄러로 기존 스케줄러를 끊고 교체한다
    void CommitModule(std::unique_ptr<loom::Module> nextModule, std::unique_ptr<loom::StringPool> nextStrings,
                      std::unique_ptr<loom::Scheduler> nextScheduler);

    ModuleCheck moduleCheck_;
    loom::Host host_;
    std::unique_ptr<loom::StringPool> strings_ = std::make_unique<loom::StringPool>();  // scheduler_ 보다 먼저 선언해 나중에 사라진다
    std::unique_ptr<loom::Module> module_;
    std::unique_ptr<loom::Scheduler> scheduler_;
    std::vector<loom::Diagnostic> runtimeErrors_;
    loom::TraceHooks traceHooks_;
    std::function<void(const loom::Diagnostic&)> errorSink_;
    ScriptLoadReport lastLoadReport_;
};

}  // namespace loom
