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

    host_.Property("X", [this](loom::HostSelf self) -> double {
        const Enemy* enemy = FindEnemyByInstance(self.id);
        return enemy ? static_cast<double>(enemy->x) : 0.0;
    });
    host_.Property("Y", [this](loom::HostSelf self) -> double {
        const Enemy* enemy = FindEnemyByInstance(self.id);
        return enemy ? static_cast<double>(enemy->y) : 0.0;
    });
    host_.Property("Hp", [this](loom::HostSelf self) -> int64_t {
        const Enemy* enemy = FindEnemyByInstance(self.id);
        return enemy ? static_cast<int64_t>(enemy->hp) : 0;
    });
    host_.Property("PlayerX", [this](loom::HostSelf) -> double { return static_cast<double>(player_.x); });
    host_.Property("PlayerY", [this](loom::HostSelf) -> double { return static_cast<double>(player_.y); });
    host_.Property("PlayerDist", [this](loom::HostSelf self) -> double {
        const Enemy* enemy = FindEnemyByInstance(self.id);
        return enemy ? static_cast<double>(Distance(enemy->x, enemy->y, player_.x, player_.y)) : 0.0;
    });

    host_.Bind("MoveTowardPlayer", [this](loom::HostSelf self, double speed) {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy || enemy->dead || speed <= 0.0) {
            return;
        }
        float dx = player_.x - enemy->x;
        float dy = player_.y - enemy->y;
        float dist = std::sqrt(dx * dx + dy * dy);
        if (dist <= 1e-4f) {
            return;
        }
        float v = static_cast<float>(speed);
        enemy->chaseVx = (dx / dist) * v;
        enemy->chaseVy = (dy / dist) * v;
    });

    host_.Bind("StopMove", [this](loom::HostSelf self) {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy) {
            return;
        }
        enemy->hasMoveTarget = false;
        enemy->chaseVx = 0.0f;
        enemy->chaseVy = 0.0f;
    });

    host_.Bind("SetTelegraph", [this](loom::HostSelf self, bool on) {
        if (Enemy* enemy = FindEnemyByInstance(self.id)) {
            enemy->telegraph = on;
        }
    });

    host_.Bind("MeleeAttack", [this](loom::HostSelf self, double range, int64_t damage) {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy || enemy->dead || damage <= 0) {
            return;
        }
        enemy->attackFlashTicks = kEnemyAttackFlashTicks;
        if (Distance(enemy->x, enemy->y, player_.x, player_.y) <= static_cast<float>(range)) {
            player_.hp = std::max(0, player_.hp - static_cast<int>(damage));
            player_.hurtFlashTicks = kHurtFlashTicks;
        }
    });

    host_.Bind("SetDead", [this](loom::HostSelf self) {
        Enemy* enemy = FindEnemyByInstance(self.id);
        if (!enemy) {
            return;
        }
        enemy->dead = true;
        enemy->telegraph = false;
        enemy->hasMoveTarget = false;
        enemy->chaseVx = 0.0f;
        enemy->chaseVy = 0.0f;
    });

    host_.Bind("IsAlive", [this](loom::ObjectHandle target) -> bool {
        return scheduler_ && scheduler_->IsAlive(target);
    });
    host_.Add({
        "SendTo",
        {loom::HostType::Object, loom::HostType::String, loom::HostType::Any},
        true,
        loom::HostType::Bool,
        [this](loom::HostCall& call) -> std::optional<std::string> {
            loom::ObjectHandle target = call.args[0].handle;
            if (!scheduler_ || !scheduler_->IsAlive(target)) {
                call.result = loom::Value::Bool(false);
                return std::nullopt;
            }
            loom::SendResult result =
                scheduler_->SendEvent(target, *call.args[1].string, call.args.subspan(2));
            if (result.status == loom::SendStatus::Error) {
                return result.error;
            }
            call.result = loom::Value::Bool(result.status == loom::SendStatus::Queued);
            return std::nullopt;
        },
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
            int self = call.self;
            Enemy* enemy = FindEnemyByInstance(self);
            if (!enemy) {
                return std::nullopt;
            }
            float tx = static_cast<float>(call.args[0].number);
            float ty = static_cast<float>(call.args[1].number);
            float speed = static_cast<float>(call.args[2].number);
            if (speed <= 0.0f || Distance(enemy->x, enemy->y, tx, ty) <= kArrivalEpsilon) {
                enemy->hasMoveTarget = false;
                enemy->arrived = true;
                return std::nullopt;
            }
            enemy->hasMoveTarget = true;
            enemy->targetX = tx;
            enemy->targetY = ty;
            enemy->moveSpeed = speed;
            enemy->arrived = false;

            call.waitUntil = [this, self](loom::Value&) {
                const Enemy* target = FindEnemyByInstance(self);
                return !target || target->arrived;
            };
            call.onCancel = [this, self]() {
                if (Enemy* target = FindEnemyByInstance(self)) {
                    target->hasMoveTarget = false;
                }
            };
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

    const std::array<loom::FieldInit, 3> enemy0Fields = {{
        {"patrolX", loom::Value::Float(11.5)},
        {"patrolY1", loom::Value::Float(3.5)},
        {"patrolY2", loom::Value::Float(8.5)},
    }};
    auto spawn0 = scheduler_->SpawnScript("Enemy", enemy0Fields);
    enemies_[0].instance = spawn0.instance;
    if (!spawn0.Ok()) {
        runtimeErrors_.push_back({1, 1, spawn0.error});
    }

    const std::array<loom::FieldInit, 6> enemy1Fields = {{
        {"patrolX", loom::Value::Float(13.5)},
        {"patrolY1", loom::Value::Float(1.5)},
        {"patrolY2", loom::Value::Float(4.5)},
        {"patrolSpeed", loom::Value::Float(3.0)},
        {"aggroRange", loom::Value::Float(3.5)},
        {"ally", loom::Value::Handle(scheduler_->HandleOf(enemies_[0].instance))},
    }};
    auto spawn1 = scheduler_->SpawnScript("Enemy", enemy1Fields);
    enemies_[1].instance = spawn1.instance;
    if (!spawn1.Ok()) {
        runtimeErrors_.push_back({1, 1, spawn1.error});
    }
}

void World::ResetEntities() {
    player_ = Player{};
    enemies_.clear();
    Enemy e0;
    e0.x = 11.5f;
    e0.y = 6.5f;
    Enemy e1;
    e1.x = 13.5f;
    e1.y = 2.5f;
    enemies_.push_back(e0);
    enemies_.push_back(e1);
}

Enemy* World::FindEnemyByInstance(int instance) {
    for (Enemy& enemy : enemies_) {
        if (enemy.instance == instance) {
            return &enemy;
        }
    }
    return nullptr;
}

const Enemy* World::FindEnemyByInstance(int instance) const {
    for (const Enemy& enemy : enemies_) {
        if (enemy.instance == instance) {
            return &enemy;
        }
    }
    return nullptr;
}

void World::Step(const Input& input) {
    if (player_.attackCooldownTicks > 0) player_.attackCooldownTicks--;
    if (player_.attackVisualTicks > 0) player_.attackVisualTicks--;
    if (player_.hurtFlashTicks > 0) player_.hurtFlashTicks--;
    for (Enemy& enemy : enemies_) {
        if (enemy.hurtFlashTicks > 0) enemy.hurtFlashTicks--;
        if (enemy.attackFlashTicks > 0) enemy.attackFlashTicks--;
    }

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
        for (Enemy& enemy : enemies_) {
            if (!enemy.dead && Distance(player_.x, player_.y, enemy.x, enemy.y) <= player_.attackRange) {
                enemy.hp = std::max(0, enemy.hp - 1);
                enemy.hurtFlashTicks = kHurtFlashTicks;
                if (scheduler_ && enemy.instance >= 0) {
                    std::array<loom::Value, 1> args = {loom::Value::Int(1)};
                    scheduler_->SendEvent(enemy.instance, "Hit", args);
                }
            }
        }
    }

    // 3. 스크립트 틱 실행
    for (Enemy& enemy : enemies_) {
        enemy.chaseVx = 0.0f;
        enemy.chaseVy = 0.0f;
    }
    if (scheduler_) {
        scheduler_->Tick();
        auto errs = scheduler_->TakeErrors();
        runtimeErrors_.insert(runtimeErrors_.end(), std::make_move_iterator(errs.begin()), std::make_move_iterator(errs.end()));
    }

    // 4. 적 이동 적용
    for (Enemy& enemy : enemies_) {
        if (enemy.dead) {
            continue;
        }
        if (enemy.hasMoveTarget) {
            float dx = enemy.targetX - enemy.x;
            float dy = enemy.targetY - enemy.y;
            float dist = std::sqrt(dx * dx + dy * dy);
            float step = enemy.moveSpeed * kDt;
            if (dist <= std::max(kArrivalEpsilon, step)) {
                TryMove(enemy.x, enemy.y, enemy.radius, dx, dy);
                enemy.hasMoveTarget = false;
                enemy.arrived = true;
            } else {
                float prevX = enemy.x;
                float prevY = enemy.y;
                TryMove(enemy.x, enemy.y, enemy.radius, (dx / dist) * step, (dy / dist) * step);
                if (Distance(prevX, prevY, enemy.x, enemy.y) < 1e-4f) {
                    enemy.hasMoveTarget = false;
                    enemy.arrived = true;
                }
            }
        } else if (std::abs(enemy.chaseVx) > 1e-4f || std::abs(enemy.chaseVy) > 1e-4f) {
            TryMove(enemy.x, enemy.y, enemy.radius, enemy.chaseVx * kDt, enemy.chaseVy * kDt);
        }
    }

    tick_++;
}

std::string_view World::EnemyStateName(size_t index) const {
    if (!scheduler_ || index >= enemies_.size() || enemies_[index].instance < 0) {
        return "-";
    }
    return scheduler_->StateNameOf(enemies_[index].instance);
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
