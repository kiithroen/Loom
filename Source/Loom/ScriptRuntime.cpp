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
    // 디렉터리가 아닌 로드로 모듈을 바꿨으므로 LastLoadReport 는 모드 없는 성공 리포트다
    lastLoadReport_ = {};
    lastLoadReport_.ok = true;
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
        if (!layer.readOk && layer.readError.empty()) {
            // 사유를 비운 채 실패한 리더도 실패로 보이게 한다(빈 사유는 리포트에서 정상 층처럼 읽힌다)
            const std::u8string u8 = layer.dir.generic_u8string();
            layer.readError = std::format("스크립트 폴더를 읽지 못했다: {}", std::string(u8.begin(), u8.end()));
        }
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

// 리포트 요약에 쓰는 모드 표시 "모드 <1-based 번호>(<폴더>)"
std::string ModReportLabel(size_t modIndex, const std::filesystem::path& modDir) {
    const std::u8string u8 = modDir.generic_u8string();
    return std::format("모드 {}({})", modIndex + 1, std::string(u8.begin(), u8.end()));
}

// 성공한 로드의 report.error 를 만든다. 뺀 모드가 있으면 첫 줄에 머리말과 첫 모드를 두고 모드마다 "<표시>: <오류>" 덩어리를
// 잇는다. 없으면 빈 문자열이다
std::string SummarizeModLoad(const ScriptLoadReport& report, bool anyModLoaded) {
    std::string out;
    for (size_t i = 0; i < report.mods.size(); i++) {
        const ModScriptLoadEntry& mod = report.mods[i];
        if (mod.loaded) {
            continue;
        }
        out += out.empty() ? (anyModLoaded ? "일부 모드를 빼고 읽었다: " : "모드를 빼고 읽었다: ") : "\n";
        out += ModReportLabel(i, mod.modDir);
        out += ": ";
        out += mod.error.empty() ? std::string("오류 내용이 없다") : mod.error;
    }
    return out;
}

// 읽은 층 파일들의 상대 경로(겹쳐 읽기 검사 입력)
std::vector<std::string> ScriptLayerNames(const CachedScriptLayer& layer) {
    std::vector<std::string> names;
    names.reserve(layer.files.size());
    for (const FolderFile& file : layer.files) {
        names.push_back(file.name);
    }
    return names;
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

    // 캐시된 베이스와 선택된 모드(modIndices: 원래 mods 기준 0-based, 겹쳐 읽기 검사를 통과한 것)를 컴파일·moduleCheck·
    // Scheduler::Create 까지 검증한다. 층은 이미 읽혀 있다
    auto buildCandidate = [&](std::span<const size_t> modIndices, std::unique_ptr<loom::Module>& outModule,
                              std::unique_ptr<loom::StringPool>& outStrings,
                              std::unique_ptr<loom::Scheduler>& outScheduler,
                              std::vector<std::vector<std::string>>* outReplacedPerMod, std::string& error) -> bool {
        struct RuntimeLayerFile {
            std::string name;
            std::string unitName;
            std::string_view text;
            int layer = 0;
        };
        std::vector<std::vector<RuntimeLayerFile>> layers;
        layers.reserve(modIndices.size() + 1);
        for (size_t step = 0; step <= modIndices.size(); step++) {
            const CachedScriptLayer& cached = step == 0 ? cache[0] : cache[modIndices[step - 1] + 1];
            std::vector<RuntimeLayerFile>& out = layers.emplace_back();
            out.reserve(cached.files.size());
            for (const FolderFile& file : cached.files) {
                out.push_back({file.name, cached.prefix + file.name, file.text, static_cast<int>(step)});
            }
        }
        std::vector<OverlayOverwrite> overwrites;
        const std::vector<RuntimeLayerFile> files =
            OverlayByName(std::move(layers), outReplacedPerMod ? &overwrites : nullptr);
        if (outReplacedPerMod) {
            outReplacedPerMod->assign(modIndices.size(), {});
            for (OverlayOverwrite& o : overwrites) {
                if (o.layer > 0 && o.layer <= modIndices.size()) {
                    (*outReplacedPerMod)[o.layer - 1].push_back(std::move(o.name));
                }
            }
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
                        const std::vector<std::vector<std::string>>& replacedPerAccepted) {
        for (size_t k = 0; k < acceptedIndices.size(); k++) {
            const size_t origIdx = acceptedIndices[k];
            report.mods[origIdx].loaded = true;
            if (k < replacedPerAccepted.size()) {
                report.mods[origIdx].replacedFiles = replacedPerAccepted[k];
            }
        }
    };

    // 실패는 out 인자 report 로만 돌려준다. LastLoadReport 는 지금 돌고 있는 모듈을 만든 로드의 리포트이므로
    // 돌던 모듈을 그대로 두는 실패에서는 바꾸지 않고, 모듈이 없을 때(첫 로드 실패)만 그 실패로 바꾼다
    auto fail = [&](std::string error) {
        report.ok = false;
        report.anyModFailed = false;
        report.error = std::move(error);
        if (!module_) {
            lastLoadReport_ = report;
        }
        return false;
    };

    // 실패한 로드는 원인이 모드인지 가리지 않는다(anyModFailed 는 모드를 빼고 성공한 로드에서만 참이다). 원인은 error 로 본다
    const bool firstLoad = module_ == nullptr;
    const bool canIsolate = firstLoad || isolateOnReload;
    std::string baseErr;
    if (!EnsureLayerRead(cache[0], read, baseErr)) {
        return fail(std::move(baseErr));
    }

    // 0) 모드 층을 읽고 대소문자 검사(CheckModOverlay)를 한다. 폴더를 못 읽은 모드는 그 사유로 빠지고 검사에서는 빈 층이다
    std::vector<std::vector<std::string>> layerNames(mods.size() + 1);
    std::vector<std::string> readErrors(mods.size());
    layerNames[0] = ScriptLayerNames(cache[0]);
    for (size_t i = 0; i < mods.size(); i++) {
        if (EnsureLayerRead(cache[i + 1], read, readErrors[i])) {
            layerNames[i + 1] = ScriptLayerNames(cache[i + 1]);
        }
    }
    const std::vector<std::vector<ModOverlayIssue>> issues = CheckModOverlay(layerNames);
    std::vector<size_t> cleanIdx;
    std::string modErr;
    for (size_t i = 0; i < mods.size(); i++) {
        std::string why = !readErrors[i].empty() ? readErrors[i] : JoinModOverlayIssues(issues[i + 1]);
        if (why.empty()) {
            cleanIdx.push_back(i);
            continue;
        }
        report.mods[i].error = std::move(why);
        modErr += modErr.empty() ? "" : "\n";
        modErr += ModReportLabel(i, mods[i]) + ": " + report.mods[i].error;
    }
    // 격리하지 않으면(돌던 모듈이 있는 일반 핫 리로드) 모드 읽기 실패와 대소문자 오류가 곧 실패다
    if (!modErr.empty() && !canIsolate) {
        return fail(std::move(modErr));
    }

    // 1) 빠른 경로: 검사를 통과한 모드를 한 번에 컴파일·검증·활성화한다. 컴파일로 빠지는 모드가 없으므로 위 검사 결과가 그대로 맞다
    std::unique_ptr<loom::Module> modAll;
    std::unique_ptr<loom::StringPool> strAll;
    std::unique_ptr<loom::Scheduler> schedAll;
    std::vector<std::vector<std::string>> replacedAll;
    std::string allErr;
    if (buildCandidate(cleanIdx, modAll, strAll, schedAll, &replacedAll, allErr)) {
        CommitModule(std::move(modAll), std::move(strAll), std::move(schedAll));
        fillMeta(cleanIdx, replacedAll);
        report.ok = true;
        report.anyModFailed = cleanIdx.size() != mods.size();
        report.error = SummarizeModLoad(report, !cleanIdx.empty());
        lastLoadReport_ = report;
        return true;
    }
    if (!canIsolate || cleanIdx.empty()) {
        return fail(std::move(allErr));
    }

    // 2) 개별 모드 격리 경로: 베이스부터 확인한 뒤 모드를 하나씩 얹어 정상 모드만 유지한다. 얹을 때마다 받아들인 층만으로 대소문자
    // 검사를 다시 본다(컴파일로 빠진 모드와 대소문자만 달라 빠졌던 모드는 살아난다)
    std::unique_ptr<loom::Module> baseMod;
    std::unique_ptr<loom::StringPool> baseStr;
    std::unique_ptr<loom::Scheduler> baseSched;
    if (!buildCandidate({}, baseMod, baseStr, baseSched, nullptr, baseErr)) {
        return fail(std::move(baseErr));
    }

    std::vector<size_t> acceptedIndices;
    std::vector<std::vector<std::string>> acceptedLayers{layerNames[0]};
    std::unique_ptr<loom::Module> bestMod = std::move(baseMod);
    std::unique_ptr<loom::StringPool> bestStr = std::move(baseStr);
    std::unique_ptr<loom::Scheduler> bestSched = std::move(baseSched);
    std::vector<std::vector<std::string>> bestReplaced;

    for (size_t i = 0; i < mods.size(); i++) {
        report.mods[i].error.clear();
        if (!readErrors[i].empty()) {
            report.anyModFailed = true;
            report.mods[i].error = readErrors[i];
            continue;
        }
        acceptedLayers.push_back(layerNames[i + 1]);
        const std::vector<ModOverlayIssue> stepIssues = CheckModOverlay(acceptedLayers).back();
        if (!stepIssues.empty()) {
            acceptedLayers.pop_back();
            report.anyModFailed = true;
            report.mods[i].error = JoinModOverlayIssues(stepIssues);
            continue;
        }
        acceptedIndices.push_back(i);
        std::unique_ptr<loom::Module> candMod;
        std::unique_ptr<loom::StringPool> candStr;
        std::unique_ptr<loom::Scheduler> candSched;
        std::vector<std::vector<std::string>> candReplaced;
        std::string stepErr;
        if (buildCandidate(acceptedIndices, candMod, candStr, candSched, &candReplaced, stepErr)) {
            bestMod = std::move(candMod);
            bestStr = std::move(candStr);
            bestSched = std::move(candSched);
            bestReplaced = std::move(candReplaced);
        } else {
            acceptedIndices.pop_back();
            acceptedLayers.pop_back();
            report.anyModFailed = true;
            report.mods[i].error = std::move(stepErr);
        }
    }

    CommitModule(std::move(bestMod), std::move(bestStr), std::move(bestSched));
    fillMeta(acceptedIndices, bestReplaced);
    report.ok = true;
    report.error = SummarizeModLoad(report, !acceptedIndices.empty());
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
