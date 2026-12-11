#include "Loom/ScriptRuntime.h"

#include <algorithm>
#include <format>

#include "Loom/RuntimeTools.h"
#include "Loom/Serializer.h"

namespace loom {

// 진단을 모두 한 줄씩 적는다
std::string ScriptRuntime::FormatDiagnostics(const std::vector<loom::Diagnostic>& diagnostics) {
    std::string out;
    for (const loom::Diagnostic& d : diagnostics) {
        if (!out.empty()) {
            out += '\n';
        }
        out += FormatDiagnostic(d);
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

bool ScriptRuntime::LoadDirectory(const std::filesystem::path& dir, std::string& error, int tickRate,
                                  FolderReader read, std::span<const std::filesystem::path> mods) {
    if (!read) {
        read = ReadFolderFiles;
    }
    if (!mods.empty()) {
        const bool firstLoad = module_ == nullptr;
        std::string modError;
        if (LoadLayeredDirectory(dir, mods, modError, tickRate, read)) {
            return true;
        }
        if (!firstLoad || !LoadLayeredDirectory(dir, {}, error, tickRate, read)) {
            if (!firstLoad) {
                error = std::move(modError);
            }
            return false;
        }
        error = "모드를 빼고 읽었다: " + modError;
        return true;
    }
    return LoadLayeredDirectory(dir, {}, error, tickRate, read);
}

bool ScriptRuntime::LoadLayeredDirectory(const std::filesystem::path& dir, std::span<const std::filesystem::path> mods,
                                         std::string& error, int tickRate, FolderReader read) {
    // name 은 겹쳐 읽기 열쇠(층 폴더 기준 상대 경로)이고 unitName 은 오류 위치에 보일 유닛 이름이다
    struct LayerFile {
        std::string name;
        std::string unitName;
        std::string text;
    };
    std::vector<std::vector<LayerFile>> layers;
    layers.reserve(mods.size() + 1);
    for (size_t layer = 0; layer <= mods.size(); layer++) {
        std::vector<FolderFile> files;
        if (!read(layer == 0 ? dir : mods[layer - 1], ".loom", "스크립트", files, error)) {
            return false;
        }
        std::string prefix;
        if (layer > 0) {
            const std::u8string u8 = mods[layer - 1].generic_u8string();
            prefix.assign(u8.begin(), u8.end());
            prefix += '/';
        }
        std::vector<LayerFile>& out = layers.emplace_back();
        out.reserve(files.size());
        for (FolderFile& file : files) {
            out.push_back({file.name, prefix + file.name, std::move(file.text)});
        }
    }
    const std::vector<LayerFile> files = OverlayByName(std::move(layers));
    // 유닛은 files 의 원문을 빌려 쓴다. LoadUnits 가 끝날 때까지 files 가 살아 있다
    std::vector<loom::SourceUnit> units;
    units.reserve(files.size());
    for (const LayerFile& file : files) {
        units.push_back({file.unitName, file.text});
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
        if (errorSink_) {
            errorSink_(d);
        }
        runtimeErrors_.push_back(std::move(d));
        if (runtimeErrors_.size() > 32) {
            runtimeErrors_.erase(runtimeErrors_.begin());
        }
    }
}

}  // namespace loom
