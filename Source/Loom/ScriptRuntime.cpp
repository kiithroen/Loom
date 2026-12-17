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
    ScriptLoadReport report;
    const bool ok = LoadDirectoryWithReport(dir, mods, report, tickRate, read, false);
    error = report.error;
    return ok;
}

bool ScriptRuntime::CompileLayeredCandidate(const std::filesystem::path& dir,
                                            std::span<const std::filesystem::path> mods,
                                            std::unique_ptr<loom::Module>& outModule,
                                            std::unique_ptr<loom::StringPool>& outStrings,
                                            std::vector<std::vector<std::string>>* outOverriddenPerMod,
                                            std::vector<CaseCollisionWarning>* outCaseWarnings, std::string& error,
                                            int tickRate, FolderReader read) const {
    struct RuntimeLayerFile {
        std::string name;
        std::string unitName;
        std::string text;
        int layer = 0;
    };
    std::vector<std::vector<RuntimeLayerFile>> layers;
    layers.reserve(mods.size() + 1);
    std::unordered_map<std::string, std::string> seenLower;
    if (outOverriddenPerMod) {
        outOverriddenPerMod->assign(mods.size(), {});
    }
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
        std::vector<RuntimeLayerFile>& out = layers.emplace_back();
        out.reserve(files.size());
        for (FolderFile& file : files) {
            const std::string low = AsciiLowerPath(file.name);
            if (layer > 0 && outOverriddenPerMod) {
                auto it = seenLower.find(low);
                if (it != seenLower.end()) {
                    (*outOverriddenPerMod)[layer - 1].push_back(it->second);
                }
            }
            seenLower.try_emplace(low, file.name);
            out.push_back({file.name, prefix + file.name, std::move(file.text), static_cast<int>(layer)});
        }
    }
    std::vector<CaseCollisionWarning> warnings;
    const std::vector<RuntimeLayerFile> files = OverlayByName(std::move(layers), &warnings);
    if (outCaseWarnings) {
        *outCaseWarnings = std::move(warnings);
    }
    std::vector<loom::SourceUnit> units;
    units.reserve(files.size());
    for (const RuntimeLayerFile& file : files) {
        units.push_back({file.unitName, file.text, file.layer});
    }
    loom::CompileOptions options;
    options.tickRate = tickRate;
    auto nextStrings = std::make_unique<loom::StringPool>();
    loom::CompileResult compiled = loom::CompileUnits(units, *nextStrings, host_, options);
    if (!compiled.module) {
        error = FormatDiagnostics(compiled.diagnostics);
        return false;
    }
    if (moduleCheck_) {
        if (std::optional<std::string> rejected = moduleCheck_(*compiled.module)) {
            error = std::move(*rejected);
            return false;
        }
    }
    outModule = std::move(compiled.module);
    outStrings = std::move(nextStrings);
    return true;
}

bool ScriptRuntime::LoadDirectoryWithReport(const std::filesystem::path& dir,
                                            std::span<const std::filesystem::path> mods, ScriptLoadReport& report,
                                            int tickRate, FolderReader read, bool isolateOnReload) {
    if (!read) {
        read = ReadFolderFiles;
    }
    report = {};
    report.mods.resize(mods.size());
    for (size_t i = 0; i < mods.size(); i++) {
        report.mods[i].modDir = mods[i];
    }

    auto fillMeta = [&](const std::vector<size_t>& acceptedIndices,
                        const std::vector<std::vector<std::string>>& overriddenPerAccepted,
                        const std::vector<CaseCollisionWarning>& warnings) {
        for (size_t k = 0; k < acceptedIndices.size(); k++) {
            const size_t origIdx = acceptedIndices[k];
            report.mods[origIdx].loaded = true;
            if (k < overriddenPerAccepted.size()) {
                report.mods[origIdx].overriddenFiles = overriddenPerAccepted[k];
            }
        }
        for (const CaseCollisionWarning& w : warnings) {
            if (w.incomingLayer > 0 && w.incomingLayer <= acceptedIndices.size()) {
                report.mods[acceptedIndices[w.incomingLayer - 1]].caseWarnings.push_back(w);
            }
        }
    };

    // 1) 빠른 경로: 전체 mods 를 한 번에 컴파일·활성화한다
    std::unique_ptr<loom::Module> modAll;
    std::unique_ptr<loom::StringPool> strAll;
    std::vector<std::vector<std::string>> overriddenAll;
    std::vector<CaseCollisionWarning> warningsAll;
    std::string allErr;
    if (CompileLayeredCandidate(dir, mods, modAll, strAll, &overriddenAll, &warningsAll, allErr, tickRate, read)) {
        std::string actErr;
        if (ActivateModule(std::move(modAll), std::move(strAll), actErr)) {
            std::vector<size_t> allIdx(mods.size());
            for (size_t i = 0; i < mods.size(); i++) {
                allIdx[i] = i;
            }
            fillMeta(allIdx, overriddenAll, warningsAll);
            report.ok = true;
            lastLoadReport_ = report;
            return true;
        }
        allErr = std::move(actErr);
    }

    // 모드가 없거나, 기존 모듈이 살아 있는 핫 리로드(isolateOnReload == false)에서는 기존 모듈을 유지한다
    const bool firstLoad = module_ == nullptr;
    if (mods.empty() || (!firstLoad && !isolateOnReload)) {
        report.ok = false;
        report.anyModFailed = !mods.empty();
        report.error = std::move(allErr);
        lastLoadReport_ = report;
        return false;
    }

    // 2) 개별 모드 격리 경로: 베이스부터 확인한 뒤 모드를 하나씩 얹어 정상 모드만 유지한다
    std::unique_ptr<loom::Module> baseMod;
    std::unique_ptr<loom::StringPool> baseStr;
    std::string baseErr;
    if (!CompileLayeredCandidate(dir, {}, baseMod, baseStr, nullptr, nullptr, baseErr, tickRate, read)) {
        report.ok = false;
        report.error = std::move(baseErr);
        lastLoadReport_ = report;
        return false;
    }

    std::vector<std::filesystem::path> acceptedDirs;
    std::vector<size_t> acceptedIndices;
    std::unique_ptr<loom::Module> bestMod = std::move(baseMod);
    std::unique_ptr<loom::StringPool> bestStr = std::move(baseStr);
    std::vector<std::vector<std::string>> bestOverridden;
    std::vector<CaseCollisionWarning> bestWarnings;
    std::string firstFailErr;

    for (size_t i = 0; i < mods.size(); i++) {
        acceptedDirs.push_back(mods[i]);
        std::unique_ptr<loom::Module> candMod;
        std::unique_ptr<loom::StringPool> candStr;
        std::vector<std::vector<std::string>> candOverridden;
        std::vector<CaseCollisionWarning> candWarnings;
        std::string stepErr;
        if (CompileLayeredCandidate(dir, acceptedDirs, candMod, candStr, &candOverridden, &candWarnings, stepErr,
                                    tickRate, read)) {
            acceptedIndices.push_back(i);
            bestMod = std::move(candMod);
            bestStr = std::move(candStr);
            bestOverridden = std::move(candOverridden);
            bestWarnings = std::move(candWarnings);
        } else {
            acceptedDirs.pop_back();
            report.anyModFailed = true;
            report.mods[i].loaded = false;
            report.mods[i].error = stepErr;
            if (firstFailErr.empty()) {
                firstFailErr = std::move(stepErr);
            }
        }
    }

    std::string actErr;
    if (!ActivateModule(std::move(bestMod), std::move(bestStr), actErr)) {
        report.ok = false;
        report.error = std::move(actErr);
        lastLoadReport_ = report;
        return false;
    }

    fillMeta(acceptedIndices, bestOverridden, bestWarnings);
    report.ok = true;
    if (report.anyModFailed) {
        const std::string& detail = firstFailErr.empty() ? allErr : firstFailErr;
        report.error = acceptedIndices.empty() ? ("모드를 빼고 읽었다: " + detail)
                                               : ("일부 모드를 빼고 읽었다: " + detail);
    }
    lastLoadReport_ = report;
    return true;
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
