#include "Loom/ScriptRuntime.h"

#include <algorithm>
#include <format>
#include <fstream>
#include <sstream>

#include "Loom/Serializer.h"

namespace loom {

// 진단을 모두 한 줄씩 적는다
std::string ScriptRuntime::FormatDiagnostics(const std::vector<loom::Diagnostic>& diagnostics) {
    std::string out;
    for (const loom::Diagnostic& d : diagnostics) {
        if (!out.empty()) {
            out += '\n';
        }
        out += d.file.empty() ? std::format("{}:{}: {}", d.line, d.column, d.message)
                              : std::format("{}:{}:{}: {}", d.file, d.line, d.column, d.message);
    }
    return out;
}

// 모듈 검사(moduleCheck_)와 스케줄러 생성이 모두 성공한 뒤에만 기존 스케줄러를 끊고 교체한다.
// 옛 스케줄러 → 옛 모듈 → 옛 문자열 풀 순서로 버린다(앞의 것이 뒤의 것을 가리킨다)
bool ScriptRuntime::ActivateModule(std::unique_ptr<loom::Module> nextModule,
                                   std::unique_ptr<loom::StringPool> nextStrings, std::string& error) {
    if (moduleCheck_) {
        if (std::optional<std::string> rejected = moduleCheck_(*nextModule)) {
            error = std::move(*rejected);
            return false;
        }
    }
    std::string schedError;
    auto nextScheduler = loom::Scheduler::Create(*nextModule, host_, *nextStrings, &schedError);
    if (!nextScheduler) {
        error = std::move(schedError);
        return false;
    }
    // 옛 스케줄러를 먼저 끊고 버린다. 그것이 가리키는 옛 모듈은 그 뒤에 버린다
    if (scheduler_) {
        scheduler_->KillAll();
    }
    scheduler_ = std::move(nextScheduler);
    scheduler_->SetTraceHooks(traceHooks_);
    module_ = std::move(nextModule);
    strings_ = std::move(nextStrings);
    runtimeErrors_.clear();
    return true;
}

bool ScriptRuntime::LoadSource(std::string_view source, std::string& error, int tickRate) {
    loom::CompileOptions options;
    options.tickRate = tickRate;
    auto nextStrings = std::make_unique<loom::StringPool>();
    loom::CompileResult compiled = loom::CompileSource(source, *nextStrings, host_, options);
    if (!compiled.module) {
        error = FormatDiagnostics(compiled.diagnostics);
        return false;
    }
    return ActivateModule(std::move(compiled.module), std::move(nextStrings), error);
}

bool ScriptRuntime::LoadUnits(std::span<const loom::SourceUnit> units, std::string& error, int tickRate) {
    loom::CompileOptions options;
    options.tickRate = tickRate;
    auto nextStrings = std::make_unique<loom::StringPool>();
    loom::CompileResult compiled = loom::CompileUnits(units, *nextStrings, host_, options);
    if (!compiled.module) {
        error = FormatDiagnostics(compiled.diagnostics);
        return false;
    }
    return ActivateModule(std::move(compiled.module), std::move(nextStrings), error);
}

bool ScriptRuntime::LoadDirectory(const std::filesystem::path& dir, std::string& error, int tickRate) {
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
        error = "스크립트 디렉터리를 열 수 없다: " + dir.string();
        return false;
    }
    // 순회 중 오류(권한, 끊긴 링크)를 예외 대신 ec 로 받는다
    std::vector<std::filesystem::path> paths;
    std::filesystem::directory_iterator it(dir, ec);
    for (; !ec && it != std::filesystem::directory_iterator(); it.increment(ec)) {
        std::error_code fileEc;
        if (it->is_regular_file(fileEc) && it->path().extension() == ".loom") {
            paths.push_back(it->path());
        }
    }
    if (ec) {
        error = "스크립트 디렉터리 순회 실패: " + dir.string();
        return false;
    }
    // 결정적 컴파일 순서를 위해 파일명 오름차순으로 정렬한다
    std::sort(paths.begin(), paths.end(), [](const std::filesystem::path& a, const std::filesystem::path& b) {
        return a.filename().string() < b.filename().string();
    });
    if (paths.empty()) {
        error = "스크립트 파일이 없다: " + dir.string();
        return false;
    }

    std::vector<std::string> contents(paths.size());
    std::vector<loom::SourceUnit> units;
    units.reserve(paths.size());
    for (size_t i = 0; i < paths.size(); i++) {
        std::ifstream in(paths[i], std::ios::binary);
        if (!in) {
            error = "스크립트 파일을 열 수 없다: " + paths[i].string();
            return false;
        }
        std::ostringstream ss;
        ss << in.rdbuf();
        if (in.bad()) {
            error = "스크립트 파일을 읽을 수 없다: " + paths[i].string();
            return false;
        }
        contents[i] = ss.str();
        units.push_back({paths[i].filename().string(), contents[i]});
    }
    return LoadUnits(units, error, tickRate);
}

bool ScriptRuntime::LoadBytecode(std::span<const uint8_t> bytes, std::string& error) {
    auto nextStrings = std::make_unique<loom::StringPool>();
    loom::DeserializeResult loaded = loom::DeserializeModule(bytes, *nextStrings);
    if (!loaded.Ok()) {
        error = std::move(loaded.error);
        return false;
    }
    return ActivateModule(std::move(loaded.module), std::move(nextStrings), error);
}

bool ScriptRuntime::ResetScheduler(std::string* error) {
    runtimeErrors_.clear();
    if (!module_) {
        if (scheduler_) {
            scheduler_->KillAll();
            scheduler_.reset();
        }
        return true;
    }
    std::string err;
    auto nextScheduler = loom::Scheduler::Create(*module_, host_, *strings_, &err);
    if (!nextScheduler) {
        if (error) {
            *error = std::move(err);
        }
        return false;
    }
    if (scheduler_) {
        scheduler_->KillAll();
    }
    scheduler_ = std::move(nextScheduler);
    scheduler_->SetTraceHooks(traceHooks_);
    return true;
}

void ScriptRuntime::SetTraceHooks(loom::TraceHooks hooks) {
    traceHooks_ = std::move(hooks);
    if (scheduler_) {
        scheduler_->SetTraceHooks(traceHooks_);
    }
}

void ScriptRuntime::Tick() {
    if (!scheduler_) {
        return;
    }
    scheduler_->Tick();
    for (loom::Diagnostic& d : scheduler_->TakeErrors()) {
        runtimeErrors_.push_back(std::move(d));
        if (runtimeErrors_.size() > 32) {
            runtimeErrors_.erase(runtimeErrors_.begin());
        }
    }
}

}  // namespace loom
