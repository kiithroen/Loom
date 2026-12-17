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

void ScriptRuntime::CommitModule(std::unique_ptr<loom::Module> nextModule,
                                 std::unique_ptr<loom::StringPool> nextStrings,
                                 std::unique_ptr<loom::Scheduler> nextScheduler) {
    // 옛 스케줄러를 먼저 끊고 버린다. 그것이 가리키는 옛 모듈은 그 뒤에 버린다
    if (scheduler_) {
        scheduler_->KillAll();
    }
    scheduler_ = std::move(nextScheduler);
    scheduler_->SetTraceHooks(traceHooks_);
    module_ = std::move(nextModule);
    strings_ = std::move(nextStrings);
    runtimeErrors_.clear();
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
    CommitModule(std::move(nextModule), std::move(nextStrings), std::move(nextScheduler));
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

namespace {

// 레이어 폴더 하나를 한 번만 읽어 캐시한다(격리 루프에서 중복 디스크 I/O 를 막는다)
struct CachedScriptLayer {
    std::filesystem::path dir;
    bool isMod = false;
    bool readTried = false;
    bool readOk = false;
    std::string readError;
    std::string prefix;
    std::vector<FolderFile> files;
};

bool EnsureLayerRead(CachedScriptLayer& layer, FolderReader read, std::string& error) {
    if (!layer.readTried) {
        layer.readTried = true;
        layer.readOk = read(layer.dir, ".loom", "스크립트", layer.files, layer.readError);
        if (layer.readOk && layer.isMod) {
            const std::u8string u8 = layer.dir.generic_u8string();
            layer.prefix.assign(u8.begin(), u8.end());
            layer.prefix += '/';
        }
    }
    if (!layer.readOk) {
        error = layer.readError;
        return false;
    }
    return true;
}

}  // namespace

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

    // 인덱스 0 은 베이스, 1..mods.size() 는 각 모드 레이어 캐시다
    std::vector<CachedScriptLayer> cache(mods.size() + 1);
    cache[0].dir = dir;
    cache[0].isMod = false;
    for (size_t i = 0; i < mods.size(); i++) {
        cache[i + 1].dir = mods[i];
        cache[i + 1].isMod = true;
    }

    // 캐시된 베이스와 선택된 모드(modIndices: 원래 mods 기준 0-based)를 컴파일·moduleCheck·Scheduler::Create 까지 검증한다
    auto buildCandidate = [&](std::span<const size_t> modIndices, std::unique_ptr<loom::Module>& outModule,
                              std::unique_ptr<loom::StringPool>& outStrings,
                              std::unique_ptr<loom::Scheduler>& outScheduler,
                              std::vector<std::vector<std::string>>* outOverriddenPerMod,
                              std::vector<CaseCollisionWarning>* outCaseWarnings, std::string& error) -> bool {
        struct RuntimeLayerFile {
            std::string name;
            std::string unitName;
            std::string_view text;
            int layer = 0;
        };
        std::vector<std::vector<RuntimeLayerFile>> layers;
        layers.reserve(modIndices.size() + 1);
        std::unordered_map<std::string, std::string> seenLower;
        if (outOverriddenPerMod) {
            outOverriddenPerMod->assign(modIndices.size(), {});
        }
        for (size_t step = 0; step <= modIndices.size(); step++) {
            CachedScriptLayer& cached = step == 0 ? cache[0] : cache[modIndices[step - 1] + 1];
            if (!EnsureLayerRead(cached, read, error)) {
                return false;
            }
            std::vector<RuntimeLayerFile>& out = layers.emplace_back();
            out.reserve(cached.files.size());
            std::vector<std::pair<std::string, std::string>> layerSeen;
            layerSeen.reserve(cached.files.size());
            for (const FolderFile& file : cached.files) {
                const std::string low = AsciiLowerPath(file.name);
                if (step > 0 && outOverriddenPerMod) {
                    auto it = seenLower.find(low);
                    if (it != seenLower.end()) {
                        (*outOverriddenPerMod)[step - 1].push_back(it->second);
                    }
                }
                layerSeen.emplace_back(low, file.name);
                out.push_back({file.name, cached.prefix + file.name, file.text, static_cast<int>(step)});
            }
            // 같은 레이어 안의 대소문자 중복이 자기 덮어쓰기로 오집계되지 않게 레이어가 끝난 뒤 등록한다
            for (auto& [low, origName] : layerSeen) {
                seenLower.try_emplace(std::move(low), std::move(origName));
            }
        }
        std::vector<CaseCollisionWarning> warnings;
        const std::vector<RuntimeLayerFile> files = OverlayByName(std::move(layers), &warnings);
        if (outCaseWarnings) {
            for (CaseCollisionWarning& w : warnings) {
                if (w.incomingLayer > 0 && w.incomingLayer <= modIndices.size()) {
                    // 축소된 후보 인덱스가 아니라 원래 mods 기준 1-based 인덱스로 되돌린다
                    w.incomingLayer = modIndices[w.incomingLayer - 1] + 1;
                }
            }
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
        std::string schedErr;
        auto nextScheduler = loom::Scheduler::Create(*compiled.module, host_, *nextStrings, &schedErr);
        if (!nextScheduler) {
            error = std::move(schedErr);
            return false;
        }
        outModule = std::move(compiled.module);
        outStrings = std::move(nextStrings);
        outScheduler = std::move(nextScheduler);
        return true;
    };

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
            if (w.incomingLayer > 0 && w.incomingLayer <= report.mods.size()) {
                report.mods[w.incomingLayer - 1].caseWarnings.push_back(w);
            }
        }
    };

    std::vector<size_t> allIdx(mods.size());
    for (size_t i = 0; i < mods.size(); i++) {
        allIdx[i] = i;
    }

    // 1) 빠른 경로: 전체 mods 를 한 번에 컴파일·검증·활성화한다
    std::unique_ptr<loom::Module> modAll;
    std::unique_ptr<loom::StringPool> strAll;
    std::unique_ptr<loom::Scheduler> schedAll;
    std::vector<std::vector<std::string>> overriddenAll;
    std::vector<CaseCollisionWarning> warningsAll;
    std::string allErr;
    if (buildCandidate(allIdx, modAll, strAll, schedAll, &overriddenAll, &warningsAll, allErr)) {
        CommitModule(std::move(modAll), std::move(strAll), std::move(schedAll));
        fillMeta(allIdx, overriddenAll, warningsAll);
        report.ok = true;
        lastLoadReport_ = report;
        return true;
    }

    // 모드가 없거나, 기존 모듈이 살아 있는 핫 리로드(isolateOnReload == false)에서는 기존 모듈을 유지한다
    const bool firstLoad = module_ == nullptr;
    if (mods.empty() || (!firstLoad && !isolateOnReload)) {
        bool baseOk = false;
        if (!mods.empty()) {
            std::unique_ptr<loom::Module> tmpMod;
            std::unique_ptr<loom::StringPool> tmpStr;
            std::unique_ptr<loom::Scheduler> tmpSched;
            std::string tmpErr;
            baseOk = buildCandidate({}, tmpMod, tmpStr, tmpSched, nullptr, nullptr, tmpErr);
        }
        report.ok = false;
        report.anyModFailed = !mods.empty() && baseOk;
        report.error = std::move(allErr);
        lastLoadReport_ = report;
        return false;
    }

    // 2) 개별 모드 격리 경로: 베이스부터 확인한 뒤 모드를 하나씩 얹어 정상 모드만 유지한다
    std::unique_ptr<loom::Module> baseMod;
    std::unique_ptr<loom::StringPool> baseStr;
    std::unique_ptr<loom::Scheduler> baseSched;
    std::string baseErr;
    if (!buildCandidate({}, baseMod, baseStr, baseSched, nullptr, nullptr, baseErr)) {
        report.ok = false;
        report.error = std::move(baseErr);
        lastLoadReport_ = report;
        return false;
    }

    std::vector<size_t> acceptedIndices;
    std::unique_ptr<loom::Module> bestMod = std::move(baseMod);
    std::unique_ptr<loom::StringPool> bestStr = std::move(baseStr);
    std::unique_ptr<loom::Scheduler> bestSched = std::move(baseSched);
    std::vector<std::vector<std::string>> bestOverridden;
    std::vector<CaseCollisionWarning> bestWarnings;
    std::string firstFailErr;

    for (size_t i = 0; i < mods.size(); i++) {
        acceptedIndices.push_back(i);
        std::unique_ptr<loom::Module> candMod;
        std::unique_ptr<loom::StringPool> candStr;
        std::unique_ptr<loom::Scheduler> candSched;
        std::vector<std::vector<std::string>> candOverridden;
        std::vector<CaseCollisionWarning> candWarnings;
        std::string stepErr;
        if (buildCandidate(acceptedIndices, candMod, candStr, candSched, &candOverridden, &candWarnings, stepErr)) {
            bestMod = std::move(candMod);
            bestStr = std::move(candStr);
            bestSched = std::move(candSched);
            bestOverridden = std::move(candOverridden);
            bestWarnings = std::move(candWarnings);
        } else {
            acceptedIndices.pop_back();
            report.anyModFailed = true;
            report.mods[i].loaded = false;
            report.mods[i].error = stepErr;
            if (firstFailErr.empty()) {
                firstFailErr = std::move(stepErr);
            }
        }
    }

    CommitModule(std::move(bestMod), std::move(bestStr), std::move(bestSched));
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
