#include "World.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <sstream>

#include "Loom/Compiler.h"
#include "Loom/Lexer.h"
#include "Loom/Parser.h"
#include "Loom/StdLib.h"

namespace game {

namespace {

constexpr std::array<const char*, kMapHeight> kMap = {
    "################",
    "#..............#",
    "#..............#",
    "#....#....#....#",
    "#..............#",
    "#..............#",
    "#..............#",
    "#..............#",
    "#....#....#....#",
    "#..............#",
    "#..............#",
    "################",
};

constexpr float kDt = 1.0f / static_cast<float>(kTickRate);
constexpr float kArrivalEpsilon = 0.05f;
constexpr int kPlayerAttackCooldownTicks = 24;
constexpr int kPlayerAttackVisualTicks = 10;
constexpr int kHurtFlashTicks = 8;
constexpr int kEnemyAttackFlashTicks = 10;

float Distance(float ax, float ay, float bx, float by) {
    float dx = bx - ax;
    float dy = by - ay;
    return std::sqrt(dx * dx + dy * dy);
}

}  // namespace

World::World() {
    RegisterHost();
    ResetEntities();
}

void World::RegisterHost() {
    loom::AddStandardLibrary(host_);

    host_.Property("X", [this](loom::HostSelf) -> double { return static_cast<double>(enemy_.x); });
    host_.Property("Y", [this](loom::HostSelf) -> double { return static_cast<double>(enemy_.y); });
    host_.Property("Hp", [this](loom::HostSelf) -> int64_t { return static_cast<int64_t>(enemy_.hp); });
    host_.Property("PlayerX", [this](loom::HostSelf) -> double { return static_cast<double>(player_.x); });
    host_.Property("PlayerY", [this](loom::HostSelf) -> double { return static_cast<double>(player_.y); });
    host_.Property("PlayerDist", [this](loom::HostSelf) -> double {
        return static_cast<double>(Distance(enemy_.x, enemy_.y, player_.x, player_.y));
    });

    host_.Bind("MoveTowardPlayer", [this](loom::HostSelf, double speed) {
        if (enemy_.dead || speed <= 0.0) {
            return;
        }
        float dx = player_.x - enemy_.x;
        float dy = player_.y - enemy_.y;
        float dist = std::sqrt(dx * dx + dy * dy);
        if (dist <= 1e-4f) {
            return;
        }
        float v = static_cast<float>(speed);
        enemy_.chaseVx = (dx / dist) * v;
        enemy_.chaseVy = (dy / dist) * v;
    });

    host_.Bind("StopMove", [this](loom::HostSelf) {
        enemy_.hasMoveTarget = false;
        enemy_.chaseVx = 0.0f;
        enemy_.chaseVy = 0.0f;
    });

    host_.Bind("SetTelegraph", [this](loom::HostSelf, bool on) {
        enemy_.telegraph = on;
    });

    host_.Bind("MeleeAttack", [this](loom::HostSelf, double range, int64_t damage) {
        if (enemy_.dead || damage <= 0) {
            return;
        }
        enemy_.attackFlashTicks = kEnemyAttackFlashTicks;
        if (Distance(enemy_.x, enemy_.y, player_.x, player_.y) <= static_cast<float>(range)) {
            player_.hp = std::max(0, player_.hp - static_cast<int>(damage));
            player_.hurtFlashTicks = kHurtFlashTicks;
        }
    });

    host_.Bind("SetDead", [this](loom::HostSelf) {
        enemy_.dead = true;
        enemy_.telegraph = false;
        enemy_.hasMoveTarget = false;
        enemy_.chaseVx = 0.0f;
        enemy_.chaseVy = 0.0f;
    });

    loom::HostFunction logFn{
        "Log",
        {loom::HostType::String, loom::HostType::Any},
        true,
        std::nullopt,
        [this](loom::HostCall& call) -> std::optional<std::string> {
            std::string out;
            if (auto err = loom::FormatValues(*call.args[0].string, call.args.subspan(1), out)) {
                return err;
            }
            logs_.push_back(std::move(out));
            if (logs_.size() > 8) {
                logs_.erase(logs_.begin());
            }
            return std::nullopt;
        },
    };
    host_.Add(std::move(logFn));

    loom::HostFunction waitMoveTo{
        "WaitMoveTo",
        {loom::HostType::Float, loom::HostType::Float, loom::HostType::Float},
        false,
        std::nullopt,
        [this](loom::HostCall& call) -> std::optional<std::string> {
            float tx = static_cast<float>(call.args[0].number);
            float ty = static_cast<float>(call.args[1].number);
            float speed = static_cast<float>(call.args[2].number);
            if (speed <= 0.0f || Distance(enemy_.x, enemy_.y, tx, ty) <= kArrivalEpsilon) {
                enemy_.hasMoveTarget = false;
                enemy_.arrived = true;
                return std::nullopt;
            }
            enemy_.hasMoveTarget = true;
            enemy_.targetX = tx;
            enemy_.targetY = ty;
            enemy_.moveSpeed = speed;
            enemy_.arrived = false;

            call.waitUntil = [this](loom::Value&) { return enemy_.arrived; };
            call.onCancel = [this]() { enemy_.hasMoveTarget = false; };
            return std::nullopt;
        },
    };
    waitMoveTo.waits = true;
    host_.Add(std::move(waitMoveTo));
}

bool World::LoadScript(const std::filesystem::path& path, std::string& error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "스크립트 파일을 열 수 없다: " + path.string();
        return false;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return LoadSource(ss.str(), error);
}

bool World::LoadScripts(const std::filesystem::path& dir, std::string& error) {
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec) || !std::filesystem::is_directory(dir, ec)) {
        error = "스크립트 디렉터리를 열 수 없다: " + dir.string();
        return false;
    }
    std::vector<std::filesystem::path> paths;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (entry.is_regular_file() && entry.path().extension() == ".loom") {
            paths.push_back(entry.path());
        }
    }
    if (ec) {
        error = "스크립트 디렉터리 순회 실패: " + dir.string();
        return false;
    }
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
        contents[i] = ss.str();
        units.push_back({paths[i].filename().string(), contents[i]});
    }

    loom::CompileResult compiled =
        loom::CompileUnits(units, strings_, host_, loom::CompileOptions{.tickRate = kTickRate});
    if (!compiled.diagnostics.empty() || !compiled.module) {
        if (compiled.diagnostics.empty()) {
            error = "컴파일 실패";
        } else {
            const auto& d = compiled.diagnostics.front();
            error = (d.file.empty() ? std::string() : d.file + ":") + std::to_string(d.line) + ":" +
                    std::to_string(d.column) + ": " + d.message;
        }
        return false;
    }

    if (compiled.module->FindScript("Enemy") < 0) {
        error = "Enemy 스크립트가 없다";
        return false;
    }

    module_ = std::move(compiled.module);
    Reset();
    return true;
}

bool World::LoadSource(std::string_view source, std::string& error) {
    std::vector<loom::Token> tokens = loom::Lex(source);
    loom::Parser parser(std::move(tokens));
    std::vector<loom::StmtPtr> program = parser.Program();
    if (!parser.Diagnostics().empty()) {
        const auto& d = parser.Diagnostics().front();
        error = std::to_string(d.line) + ":" + std::to_string(d.column) + ": " + d.message;
        return false;
    }

    loom::CompileResult compiled = loom::CompileProgram(program, strings_, host_, loom::CompileOptions{.tickRate = kTickRate});
    if (!compiled.diagnostics.empty() || !compiled.module) {
        if (compiled.diagnostics.empty()) {
            error = "컴파일 실패";
        } else {
            const auto& d = compiled.diagnostics.front();
            error = std::to_string(d.line) + ":" + std::to_string(d.column) + ": " + d.message;
        }
        return false;
    }

    if (compiled.module->FindScript("Enemy") < 0) {
        error = "Enemy 스크립트가 없다";
        return false;
    }

    module_ = std::move(compiled.module);
    Reset();
    return true;
}

void World::Reset() {
    ResetEntities();
    logs_.clear();
    runtimeErrors_.clear();
    tick_ = 0;

    if (!module_) {
        scheduler_.reset();
        return;
    }
    scheduler_ = std::make_unique<loom::Scheduler>(*module_, host_, strings_);
    enemy_.instance = scheduler_->SpawnScript("Enemy");
}

void World::ResetEntities() {
    player_ = Player{};
    enemy_ = Enemy{};
}

void World::Step(const Input& input) {
    if (player_.attackCooldownTicks > 0) player_.attackCooldownTicks--;
    if (player_.attackVisualTicks > 0) player_.attackVisualTicks--;
    if (player_.hurtFlashTicks > 0) player_.hurtFlashTicks--;
    if (enemy_.hurtFlashTicks > 0) enemy_.hurtFlashTicks--;
    if (enemy_.attackFlashTicks > 0) enemy_.attackFlashTicks--;

    // 1. 플레이어 이동
    float mx = input.moveX;
    float my = input.moveY;
    float len = std::sqrt(mx * mx + my * my);
    if (len > 1e-4f) {
        if (len > 1.0f) {
            mx /= len;
            my /= len;
        }
        TryMove(player_.x, player_.y, player_.radius, mx * player_.speed * kDt, my * player_.speed * kDt);
    }

    // 2. 플레이어 공격
    if (input.attack && player_.attackCooldownTicks == 0) {
        player_.attackCooldownTicks = kPlayerAttackCooldownTicks;
        player_.attackVisualTicks = kPlayerAttackVisualTicks;
        if (!enemy_.dead && Distance(player_.x, player_.y, enemy_.x, enemy_.y) <= player_.attackRange) {
            enemy_.hp = std::max(0, enemy_.hp - 1);
            enemy_.hurtFlashTicks = kHurtFlashTicks;
            if (scheduler_ && enemy_.instance >= 0) {
                std::array<loom::Value, 1> args = {loom::Value::Int(1)};
                scheduler_->SendEvent(enemy_.instance, "Hit", args);
            }
        }
    }

    // 3. 스크립트 틱 실행
    enemy_.chaseVx = 0.0f;
    enemy_.chaseVy = 0.0f;
    if (scheduler_) {
        scheduler_->Tick();
        auto errs = scheduler_->TakeErrors();
        runtimeErrors_.insert(runtimeErrors_.end(), std::make_move_iterator(errs.begin()), std::make_move_iterator(errs.end()));
    }

    // 4. 적 이동 적용
    if (!enemy_.dead) {
        if (enemy_.hasMoveTarget) {
            float dx = enemy_.targetX - enemy_.x;
            float dy = enemy_.targetY - enemy_.y;
            float dist = std::sqrt(dx * dx + dy * dy);
            float step = enemy_.moveSpeed * kDt;
            if (dist <= std::max(kArrivalEpsilon, step)) {
                float prevX = enemy_.x;
                float prevY = enemy_.y;
                TryMove(enemy_.x, enemy_.y, enemy_.radius, dx, dy);
                (void)prevX;
                (void)prevY;
                enemy_.hasMoveTarget = false;
                enemy_.arrived = true;
            } else {
                float prevX = enemy_.x;
                float prevY = enemy_.y;
                TryMove(enemy_.x, enemy_.y, enemy_.radius, (dx / dist) * step, (dy / dist) * step);
                if (Distance(prevX, prevY, enemy_.x, enemy_.y) < 1e-4f) {
                    enemy_.hasMoveTarget = false;
                    enemy_.arrived = true;
                }
            }
        } else if (std::abs(enemy_.chaseVx) > 1e-4f || std::abs(enemy_.chaseVy) > 1e-4f) {
            TryMove(enemy_.x, enemy_.y, enemy_.radius, enemy_.chaseVx * kDt, enemy_.chaseVy * kDt);
        }
    }

    tick_++;
}

std::string_view World::EnemyStateName() const {
    if (!scheduler_ || enemy_.instance < 0) {
        return "-";
    }
    return scheduler_->StateNameOf(enemy_.instance);
}

bool World::IsWall(int tx, int ty) const {
    if (tx < 0 || ty < 0 || tx >= kMapWidth || ty >= kMapHeight) {
        return true;
    }
    return kMap[static_cast<size_t>(ty)][static_cast<size_t>(tx)] == '#';
}

void World::TryMove(float& x, float& y, float radius, float dx, float dy) const {
    if (dx != 0.0f && !CollidesCircleWithMap(x + dx, y, radius)) {
        x += dx;
    }
    if (dy != 0.0f && !CollidesCircleWithMap(x, y + dy, radius)) {
        y += dy;
    }
}

bool World::CollidesCircleWithMap(float cx, float cy, float radius) const {
    int minTx = static_cast<int>(std::floor(cx - radius));
    int maxTx = static_cast<int>(std::floor(cx + radius));
    int minTy = static_cast<int>(std::floor(cy - radius));
    int maxTy = static_cast<int>(std::floor(cy + radius));

    for (int ty = minTy; ty <= maxTy; ++ty) {
        for (int tx = minTx; tx <= maxTx; ++tx) {
            if (!IsWall(tx, ty)) {
                continue;
            }
            float closestX = std::clamp(cx, static_cast<float>(tx), static_cast<float>(tx + 1));
            float closestY = std::clamp(cy, static_cast<float>(ty), static_cast<float>(ty + 1));
            float dx = cx - closestX;
            float dy = cy - closestY;
            if (dx * dx + dy * dy < radius * radius) {
                return true;
            }
        }
    }
    return false;
}

}  // namespace game
