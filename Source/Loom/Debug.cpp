#include "Loom/Debug.h"

#include <format>
#include <vector>

#include "Loom/Compiler.h"
#include "Loom/CompilerInternal.h"
#include "Loom/Disassembler.h"
#include "Loom/Lexer.h"
#include "Loom/Parser.h"
#include "Loom/Scheduler.h"
#include "Loom/Serializer.h"
#include "Loom/StdLib.h"
#include "Loom/Vm.h"

namespace loom {
namespace {

// 테스트·CLI 가 프로그램 하나를 돌리는 틱 수의 끝. 끝나지 않는 고리(while (true) wait 1;)가 테스트를 세우지 못하게 한다
constexpr int64_t kMaxTicks = 1'000'000;

// 호출 스택이 이보다 깊으면 맨 위 몇 단과 맨 아래 몇 단만 찍고 가운데는 줄인다(끝나지 않는 재귀)
constexpr size_t kStackHead = 5;
constexpr size_t kStackTail = 5;

// "오류 줄:열 메시지" (파일 이름이 있으면 "오류 파일:줄:열 메시지"). 런타임 오류면 아래에 호출 스택과 난 곳을 들여 찍는다
void AppendDiagnostic(std::string& out, const Diagnostic& d) {
    if (d.file.empty()) {
        out += std::format("오류 {}:{} {}\n", d.line, d.column, d.message);
    } else {
        out += std::format("오류 {}:{}:{} {}\n", d.file, d.line, d.column, d.message);
    }
    auto frame = [&](const StackFrame& f) {
        if (f.file.empty()) {
            out += std::format("  {} {}:{}\n", f.function, f.line, f.column);
        } else {
            out += std::format("  {} {}:{}:{}\n", f.function, f.file, f.line, f.column);
        }
    };
    if (d.stack.size() <= kStackHead + kStackTail + 1) {
        for (const StackFrame& f : d.stack) {
            frame(f);
        }
    } else {
        for (size_t k = 0; k < kStackHead; k++) {
            frame(d.stack[k]);
        }
        out += std::format("  … {}단 생략\n", d.stack.size() - kStackHead - kStackTail);
        for (size_t k = d.stack.size() - kStackTail; k < d.stack.size(); k++) {
            frame(d.stack[k]);
        }
    }
    if (!d.where.empty()) {
        out += "  " + d.where + "\n";
    }
}

// 프로그램을 끝까지 읽는다. 파싱 오류는 out 에 찍고 ok 를 false 로 둔다
std::vector<StmtPtr> ParseAll(std::string_view source, std::string& out, bool& ok) {
    Parser parser(Lex(source));
    std::vector<StmtPtr> program = parser.Program();
    for (const Diagnostic& d : parser.Diagnostics()) {
        AppendDiagnostic(out, d);
    }
    ok = parser.Diagnostics().empty();
    return program;
}

// 표준 함수와 테스트용 함수를 건 호스트
Host MakeHost(std::string* out, const int64_t* clock = nullptr, FakeWorld* world = nullptr) {
    Host host;
    AddStandardLibrary(host);
    AddTestFunctions(host, out, clock, world);
    return host;
}

// 줄 앞에 붙일 틱. clock 이 없으면 붙이지 않는다
std::string TickPrefix(const int64_t* clock) { return clock ? std::format("[{}] ", *clock) : std::string(); }

// 프로그램(main)을 트랙 하나로 만들어 끝날 때까지 틱마다 돌린다. clock 에 지금 돌고 있는 틱을 적어 둔다(테스트 호스트가 줄 앞에 찍는다).
// clock 이 있으면 끝난 틱도 "[n] 끝" 으로 찍는다. 오류가 났으면 false
bool RunProgram(const Module& module, const Host& host, StringPool& strings, FakeWorld& world, std::string& out,
                int64_t& clock, bool showTicks) {
    const int64_t* shown = showTicks ? &clock : nullptr;
    Scheduler scheduler(module, host, strings);
    world.scheduler = &scheduler;
    world.scriptCount = static_cast<int>(module.scripts.size());
    // 스크립트마다 인스턴스를 하나씩 만든다(선언한 순서). 그다음이 맨 바깥 문장들(main)이다.
    // 스크립트는 끝나지 않으므로 main 이 끝나면 멈춘다. 테스트는 main 의 wait 로 돌릴 시간을 정한다
    for (int i = 0; i < static_cast<int>(module.scripts.size()); i++) {
        scheduler.SpawnScript(i);
    }
    int main = scheduler.Spawn(0);
    bool failed = false;
    auto running = [&] {
        TrackState state = scheduler.At(main).State();
        return state != TrackState::Finished && state != TrackState::Failed;
    };
    while (running()) {
        if (scheduler.Now() >= kMaxTicks) {
            // 틱은 찍지 않는다. 제한 값이 바뀌어도 테스트 기대 파일이 그대로이게
            out += "오류 틱 제한을 넘어 멈췄다\n";
            return false;
        }
        // 한 틱: 스크립트를 돌린 뒤 월드가 움직인다
        clock = scheduler.Now();
        scheduler.Tick();
        world.Step();
        // 이 틱에 난 런타임 오류(트랙, 트랙 블록, update·exit)를 난 순서대로 찍는다
        for (const Diagnostic& error : scheduler.TakeErrors()) {
            failed = true;
            out += TickPrefix(shown);
            AppendDiagnostic(out, error);
        }
    }
    const Track& track = scheduler.At(main);
    if (track.State() == TrackState::Failed) {
        return false;
    }
    if (track.Result().type != ValueType::Nil) {
        out += TickPrefix(shown) + std::format("반환 {} {}\n", TypeName(track.Result().type), Repr(track.Result(), strings));
    }
    if (showTicks) {
        out += TickPrefix(shown) + "끝\n";
    }
    return !failed;
}

// 파싱하고 컴파일한다. 오류면 out 에 찍고 nullptr
std::unique_ptr<Module> Build(std::string_view source, StringPool& strings, const Host& host, std::string& out,
                             const CompileOptions& options) {
    bool ok = false;
    std::vector<StmtPtr> program = ParseAll(source, out, ok);
    if (!ok) {
        return nullptr;
    }
    CompileResult compiled = CompileProgram(program, strings, host, options);
    for (const Diagnostic& d : compiled.diagnostics) {
        AppendDiagnostic(out, d);
    }
    return std::move(compiled.module);
}

std::unique_ptr<Module> BuildUnits(std::span<const SourceUnit> units, StringPool& strings, const Host& host,
                                   std::string& out, const CompileOptions& options) {
    CompileResult compiled = CompileUnits(units, strings, host, options);
    for (const Diagnostic& d : compiled.diagnostics) {
        AppendDiagnostic(out, d);
    }
    return std::move(compiled.module);
}

// 바이트코드로 직렬화했다가 다시 읽는다(읽을 때 번호 검증을 거친다). 실패하면 out 에 찍고 nullptr
std::unique_ptr<Module> RoundTrip(std::unique_ptr<Module> module, StringPool& strings, std::string& out) {
    if (!module) {
        return nullptr;
    }
    std::vector<uint8_t> bytes = SerializeModule(*module, strings);
    DeserializeResult loaded = DeserializeModule(bytes, strings);
    if (!loaded.Ok()) {
        out += "바이트코드 오류: " + loaded.error + "\n";
        return nullptr;
    }
    return std::move(loaded.module);
}

std::string Disassembly(std::string_view source, bool* hadError, const CompileOptions& options, bool viaBytecode) {
    StringPool strings;
    std::string out;
    Host host = MakeHost(nullptr);
    std::unique_ptr<Module> module = Build(source, strings, host, out, options);
    if (viaBytecode) {
        module = RoundTrip(std::move(module), strings, out);
    }
    if (module) {
        out += Disassemble(*module, strings);
    }
    if (hadError) {
        *hadError = !module;
    }
    return out;
}

std::string Run(std::string_view source, bool* hadError, const CompileOptions& options, bool ticks, bool viaBytecode) {
    StringPool strings;
    std::string out;
    int64_t clock = 0;
    FakeWorld world;
    Host host = MakeHost(&out, ticks ? &clock : nullptr, &world);
    std::unique_ptr<Module> module = Build(source, strings, host, out, options);
    if (viaBytecode) {
        module = RoundTrip(std::move(module), strings, out);
    }
    bool failed = !module || !RunProgram(*module, host, strings, world, out, clock, ticks);
    if (hadError) {
        *hadError = failed;
    }
    return out;
}

}  // namespace

void AddTestFunctions(Host& host, std::string* out, const int64_t* clock, FakeWorld* world) {
    host.Add({"print(value)", {HostType::Any}, false, std::nullopt,
              [out, clock](HostCall& call) -> std::optional<std::string> {
                  if (out) {
                      *out += TickPrefix(clock) +
                              std::format("{} {}\n", TypeName(call.args[0].type), Repr(call.args[0], call.strings));
                  }
                  return std::nullopt;
              }});
    HostFunction logFn{"Log(format, args)", {HostType::String, HostType::Any}, true, std::nullopt,
                       [out, clock](HostCall& call) -> std::optional<std::string> {
                           std::string line;
                           if (std::optional<std::string> error = FormatValues(call.strings.Get(call.args[0].stringId), call.args.subspan(1), call.strings, line)) {
                               return error;
                           }
                           if (out) {
                               *out += TickPrefix(clock) + line + "\n";
                           }
                           return std::nullopt;
                       }};
    logFn.formatParam = 0;
    host.Add(std::move(logFn));
    host.Add({"Assert(condition, message)", {HostType::Bool, HostType::String}, false, std::nullopt,
              [](HostCall& call) -> std::optional<std::string> {
                  if (call.args[0].boolean) {
                      return std::nullopt;
                  }
                  return "단언 실패: " + call.strings.GetString(call.args[1].stringId);
              }});
    host.Property("Position", [world]() { return world->position; });
    host.Property("InstructionBudget", [world]() { return world->scheduler->InstructionBudget(); });
    // 부른 트랙의 스크립트 인스턴스 번호. 스크립트 밖이면 -1
    host.Property("ObjectId", [](HostSelf self) -> int64_t { return self.id; });
    host.Bind("HandleOf(id)", [world](int64_t id) -> ObjectHandle {
        return world->scheduler->HandleOf(static_cast<int>(id));
    });
    host.Bind("IsAlive(target)", [world](ObjectHandle target) -> bool {
        return world->scheduler->IsAlive(target);
    });
    host.Bind("DespawnObject(target)", [world](ObjectHandle target) -> bool {
        return world->scheduler->Despawn(target);
    });
    host.Add({"SendTo(target, event, args)", {HostType::Object, HostType::String, HostType::Any}, true, HostType::Bool,
              [world](HostCall& call) -> std::optional<std::string> {
                  ObjectHandle target = call.args[0].handle;
                  if (!world->scheduler->IsAlive(target)) {
                      call.result = Value::Bool(false);
                      return std::nullopt;
                  }
                  loom::SendResult result =
                      world->scheduler->SendEvent(target, call.strings.Get(call.args[1].stringId), call.args.subspan(2));
                  if (result.status == loom::SendStatus::Error) {
                      return result.error;
                  }
                  call.result = Value::Bool(result.status == loom::SendStatus::Queued);
                  return std::nullopt;
              }});
    host.Add({"Send(target, event, args)", {HostType::Int, HostType::String, HostType::Any}, true, std::nullopt,
              [world](HostCall& call) -> std::optional<std::string> {
                  int target = static_cast<int>(call.args[0].integer);
                  loom::SendResult result =
                      world->scheduler->SendEvent(target, call.strings.Get(call.args[1].stringId), call.args.subspan(2));
                  if (result.status == loom::SendStatus::Error) {
                      return result.error;
                  }
                  if (result.status == loom::SendStatus::Ignored) {
                      return std::format("{} 스크립트는 받지 않는 이벤트다: {}",
                                         world->scheduler->ScriptNameOf(target), call.strings.Get(call.args[1].stringId));
                  }
                  return std::nullopt;
              }});
    auto waitToken = [world]() -> std::shared_ptr<void> {
        world->pendingWaits++;
        return std::shared_ptr<void>(nullptr, [world](void*) { world->pendingWaits--; });
    };
    // 멈추는 호스트 함수. 목표를 정해 일을 시작하고, 끝났는지 묻는 함수를 맡긴다. 묻는 함수는 월드를 바꾸지 않는다
    HostFunction moveTo{"WaitMoveTo(target)", {HostType::Int}, false, HostType::Int,
                        [world, waitToken](HostCall& call) -> std::optional<std::string> {
                            int64_t target = call.args[0].integer;
                            world->target = target;
                            if (world->position == target) {
                                call.result = Value::Int(0);
                                return std::nullopt;
                            }
                            int64_t start = world->steps;
                            auto token = waitToken();
                            call.waitUntil = [world, target, start, token](Value& result) {
                                if (world->position != target) {
                                    return false;
                                }
                                result = Value::Int(world->steps - start);
                                return true;
                            };
                            call.onCancel = [world]() {
                                world->target = world->position;
                                world->cancelledWaits++;
                            };
                            return std::nullopt;
                        }};
    moveTo.waits = true;
    host.Add(std::move(moveTo));

    // 대화. 가짜 플레이어는 대사를 다음 틱에 넘기고, 선택지는 다음 틱에 준비된 번호를 고른다
    auto nextTick = [world, waitToken](HostCall& call) {
        int64_t start = world->steps;
        auto token = waitToken();
        call.waitUntil = [world, start, token](Value&) { return world->steps > start; };
        call.onCancel = [world]() { world->cancelledWaits++; };
    };
    HostFunction say{"WaitSay(speaker, format, args)", {HostType::String, HostType::String, HostType::Any}, true, std::nullopt,
                     [out, clock, nextTick](HostCall& call) -> std::optional<std::string> {
                         std::string line;
                         if (std::optional<std::string> error = FormatValues(call.strings.Get(call.args[1].stringId), call.args.subspan(2), call.strings, line)) {
                             return error;
                         }
                         if (out) {
                             *out += TickPrefix(clock) + std::format("{}: {}\n", call.strings.Get(call.args[0].stringId), line);
                         }
                         nextTick(call);
                         return std::nullopt;
                     }};
    say.waits = true;
    say.formatParam = 1;
    host.Add(std::move(say));
    HostFunction choose{"WaitChoose(options)", {HostType::String}, true, HostType::Int,
                        [out, clock, world, waitToken](HostCall& call) -> std::optional<std::string> {
                            // 빈 문자열은 숨긴 선택지다(toldRumor ? "" : "소문"). 번호는 화면의 순서가 아니라 인자 자리라서 숨겨도 바뀌지 않는다
                            std::vector<std::string> options;
                            std::string shown;
                            for (const Value& option : call.args) {
                                options.push_back(call.strings.GetString(option.stringId));
                                if (!options.back().empty()) {
                                    shown += (shown.empty() ? "" : " / ") + options.back();
                                }
                            }
                            if (shown.empty()) {
                                return "보여 줄 선택지가 없다(모두 숨겼다)";
                            }
                            if (world->answers.empty()) {
                                return "가짜 플레이어가 고를 번호가 준비되지 않았다(PlayerChooses)";
                            }
                            int64_t pick = world->answers.front();
                            if (pick < 0 || pick >= static_cast<int64_t>(options.size()) || options[static_cast<size_t>(pick)].empty()) {
                                return std::format("고를 수 없는 선택지다: {}", pick);
                            }
                            // 답은 부를 때 이 호출 몫으로 꺼내 둔다. 같은 틱에 다른 WaitChoose 가 있어도 서로의 답을 가져가지 않는다.
                            // 고르기 전에 끊기면(go, watch) 고르지 않은 것이므로 답을 맨 앞으로 되돌린다
                            world->answers.pop_front();
                            // 선택지는 부를 때 찍고, 고른 것은 고른 틱에 찍는다. 그 사이에 끊기면 → 줄이 없다
                            if (out) {
                                *out += TickPrefix(clock) + std::format("선택지: {}\n", shown);
                            }
                            int64_t start = world->steps;
                            auto token = waitToken();
                            call.waitUntil = [out, clock, world, start, label = options[static_cast<size_t>(pick)], pick,
                                              token](Value& result) {
                                if (world->steps <= start) {
                                    return false;
                                }
                                if (out) {
                                    *out += TickPrefix(clock) + std::format("→ {}\n", label);
                                }
                                result = Value::Int(pick);
                                return true;
                            };
                            call.onCancel = [world, pick]() {
                                world->answers.push_front(pick);
                                world->cancelledWaits++;
                            };
                            return std::nullopt;
                        }};
    choose.waits = true;
    host.Add(std::move(choose));
    host.Add({"PlayerChooses(picks)", {HostType::Int}, true, std::nullopt,
              [world](HostCall& call) -> std::optional<std::string> {
                  for (const Value& pick : call.args) {
                      world->answers.push_back(pick.integer);
                  }
                  return std::nullopt;
              }});
    host.Add({"SpawnScript(script)", {HostType::Int}, false, HostType::Int,
              [world](HostCall& call) -> std::optional<std::string> {
                  int64_t script = call.args[0].integer;
                  if (script < 0 || script >= world->scriptCount) {
                      return std::format("없는 스크립트다: {}", script);
                  }
                  call.result = Value::Int(world->scheduler->SpawnScript(static_cast<int>(script)));
                  return std::nullopt;
              }});
    host.Add({"Despawn(id)", {HostType::Int}, false, HostType::Bool,
              [world](HostCall& call) -> std::optional<std::string> {
                  call.result = Value::Bool(world->scheduler->Despawn(static_cast<int>(call.args[0].integer)));
                  return std::nullopt;
              }});
    host.Property("TrackCount", [world]() -> int64_t { return world->scheduler->Size(); });
    host.Property("PendingWaits", [world]() -> int64_t { return world->pendingWaits; });
    host.Property("CancelledWaits", [world]() -> int64_t { return world->cancelledWaits; });

    host.ObjectProperty("IsAlive", [world](ObjectHandle target) -> bool { return world->scheduler->IsAlive(target); });
    host.ObjectProperty("Id", [world](ObjectHandle target) -> int64_t {
        return static_cast<int64_t>(world->scheduler->ResolveHandle(target));
    });
    host.ObjectBind("SameAs(other)", [](ObjectHandle a, ObjectHandle b) -> bool { return a == b; });
    HostFunction sendMember{
        "Send(event, args)",
        {HostType::Object, HostType::String, HostType::Any},
        true,
        HostType::Bool,
        [world](HostCall& call) -> std::optional<std::string> {
            ObjectHandle target = call.args[0].handle;
            if (!world->scheduler->IsAlive(target)) {
                call.result = Value::Bool(false);
                return std::nullopt;
            }
            SendResult result = world->scheduler->SendEvent(target, call.strings.Get(call.args[1].stringId), call.args.subspan(2));
            if (result.status == SendStatus::Error) {
                return result.error;
            }
            call.result = Value::Bool(result.status == SendStatus::Queued);
            return std::nullopt;
        },
    };
    sendMember.objectMember = true;
    host.Add(std::move(sendMember));

    HostFunction waitPing{
        "WaitPing(ticks)",
        {HostType::Object, HostType::Int},
        false,
        HostType::Int,
        [world, waitToken](HostCall& call) -> std::optional<std::string> {
            ObjectHandle target = call.args[0].handle;
            int64_t ticks = call.args[1].integer;
            if (!world->scheduler->IsAlive(target) || ticks <= 0) {
                call.result = Value::Int(0);
                return std::nullopt;
            }
            int64_t doneAt = world->steps + ticks;
            auto token = waitToken();
            call.waitUntil = [world, doneAt, ticks, token](Value& result) {
                if (world->steps < doneAt) {
                    return false;
                }
                result = Value::Int(ticks);
                return true;
            };
            call.onCancel = [world]() { world->cancelledWaits++; };
            return std::nullopt;
        },
    };
    waitPing.objectMember = true;
    waitPing.waits = true;
    host.Add(std::move(waitPing));
}

std::string DumpAst(std::string_view source, bool* hadError) {
    // 문장 하나를 읽을 때마다 찍어서 오류가 난 자리 사이사이에 보이게 한다
    Parser parser(Lex(source));
    std::string out;
    size_t reported = 0;
    while (!parser.AtEnd()) {
        if (StmtPtr stmt = parser.TopLevelStatement()) {
            out += ToSExpr(*stmt) + "\n";
        }
        const std::vector<Diagnostic>& diagnostics = parser.Diagnostics();
        for (; reported < diagnostics.size(); reported++) {
            AppendDiagnostic(out, diagnostics[reported]);
        }
    }
    if (hadError) {
        *hadError = !parser.Diagnostics().empty();
    }
    return out;
}

std::string DumpDisassembly(std::string_view source, bool* hadError, const CompileOptions& options) {
    return Disassembly(source, hadError, options, false);
}

std::string DumpRun(std::string_view source, bool* hadError, const CompileOptions& options) {
    return Run(source, hadError, options, false, false);
}

std::string DumpTicks(std::string_view source, bool* hadError, const CompileOptions& options) {
    return Run(source, hadError, options, true, false);
}

std::string DumpDisassemblyBytecode(std::string_view source, bool* hadError, const CompileOptions& options) {
    return Disassembly(source, hadError, options, true);
}

std::string DumpRunBytecode(std::string_view source, bool* hadError, const CompileOptions& options) {
    return Run(source, hadError, options, false, true);
}

std::string DumpTicksBytecode(std::string_view source, bool* hadError, const CompileOptions& options) {
    return Run(source, hadError, options, true, true);
}

std::string DumpDisassemblyUnits(std::span<const SourceUnit> units, bool* hadError, const CompileOptions& options) {
    StringPool strings;
    std::string out;
    Host host = MakeHost(nullptr);
    std::unique_ptr<Module> module = BuildUnits(units, strings, host, out, options);
    if (module) {
        out += Disassemble(*module, strings);
    }
    if (hadError) {
        *hadError = !module;
    }
    return out;
}

std::string DumpRunUnits(std::span<const SourceUnit> units, bool* hadError, const CompileOptions& options) {
    StringPool strings;
    std::string out;
    int64_t clock = 0;
    FakeWorld world;
    Host host = MakeHost(&out, nullptr, &world);
    std::unique_ptr<Module> module = BuildUnits(units, strings, host, out, options);
    bool failed = !module || !RunProgram(*module, host, strings, world, out, clock, false);
    if (hadError) {
        *hadError = failed;
    }
    return out;
}

std::string DumpTicksUnits(std::span<const SourceUnit> units, bool* hadError, const CompileOptions& options) {
    StringPool strings;
    std::string out;
    int64_t clock = 0;
    FakeWorld world;
    Host host = MakeHost(&out, &clock, &world);
    std::unique_ptr<Module> module = BuildUnits(units, strings, host, out, options);
    bool failed = !module || !RunProgram(*module, host, strings, world, out, clock, true);
    if (hadError) {
        *hadError = failed;
    }
    return out;
}

}  // namespace loom

namespace loom {

std::string ForEachCase(std::string_view source, const std::function<std::string(const std::string&)>& dump) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start < source.size()) {
        size_t end = source.find('\n', start);
        if (end == std::string_view::npos) {
            end = source.size();
        }
        std::string line(source.substr(start, end - start));
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        lines.push_back(line);
        start = end + 1;
    }
    std::vector<size_t> separators;
    for (size_t i = 0; i < lines.size(); i++) {
        if (lines[i] == "---") {
            separators.push_back(i);
        }
    }
    if (separators.empty()) {
        return dump(std::string(source));
    }
    separators.push_back(lines.size());
    std::string out;
    size_t begin = 0;
    for (size_t end : separators) {
        std::string text;
        for (size_t i = 0; i < lines.size(); i++) {
            text += (i >= begin && i < end ? lines[i] : std::string()) + "\n";
        }
        if (begin > 0) {
            out += "---\n";
        }
        out += dump(text);
        begin = end + 1;
    }
    return out;
}

}  // namespace loom
