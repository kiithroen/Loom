// 서바이버 호스트 바인딩. 등록 순서가 호스트 시그니처 순서라서 바꾸면 컴파일된 바이트코드와 호스트가 어긋난다.
// 순서를 바꾸지 않고 새 함수는 끝에 더한다

#include <algorithm>

#include "Loom/StdLib.h"
#include "Tuning.h"
#include "World.h"

namespace survivor {

void World::RegisterHost() {
    auto& host = runtime_.Host();
    scriptRandom_ = loom::AddStandardLibrary(host);

    loom::HostEnum kinds{"EnemyKind", {}};
    for (size_t i = 0; i < kEnemyKinds.size(); ++i) {
        kinds.members.emplace_back(kEnemyKinds[i].name, static_cast<int64_t>(i));
    }
    host.AddEnum(std::move(kinds));
    host.Enum("HitboxLook", {
        {"Bolt", HitboxLook::Bolt},
        {"Blade", HitboxLook::Blade},
        {"Aura", HitboxLook::Aura},
        {"Flame", HitboxLook::Flame},
        {"Slash", HitboxLook::Slash},
        {"Bottle", HitboxLook::Bottle},
        {"Burst", HitboxLook::Burst},
        {"Shot", HitboxLook::Shot},
        {"Bone", HitboxLook::Bone},
    });
    host.Enum("Stat", {
        {"Might", Stat::Might},
        {"Haste", Stat::Haste},
        {"Area", Stat::Area},
        {"Speed", Stat::Speed},
        {"Magnet", Stat::Magnet},
        {"MaxHp", Stat::MaxHp},
    });

    // 런 상태 조회. 위치는 월드 픽셀, PlayerAim 은 마지막으로 움직인 쪽의 단위 벡터다. 속도 인자·속성은 모두 초당이다(px/s, rad/s)
    host.Property("PlayerPos", [this]() { return loom::Vec2{player_.x, player_.y}; });
    host.Property("PlayerAim", [this]() { return loom::Vec2{player_.aimX, player_.aimY}; });
    host.Property("RunTicks", [this]() -> int64_t { return runTicks_; });
    host.Property("EnemyCount", [this]() -> int64_t { return EnemyCount(); });
    host.Bind("HasEnemyWithin", [this](double range) { return NearestEnemy(static_cast<float>(range)) != nullptr; });
    // 범위 안에 적이 없으면 플레이어 위치를 돌려준다
    host.Bind("NearestEnemyPos", [this](double range) {
        const Enemy* e = NearestEnemy(static_cast<float>(range));
        return e ? loom::Vec2{e->x, e->y} : loom::Vec2{player_.x, player_.y};
    });

    // 웨이브. 플레이어 둘레 스폰 고리에 고르게 띄우고 띄운 수를 돌려준다(maxEnemies 를 넘지 않는다)
    host.Bind("SpawnRing", [this](int64_t kind, int64_t count) -> int64_t {
        return SpawnRing(static_cast<int>(kind), static_cast<int>(std::clamp<int64_t>(count, 0, kTuning.maxEnemies)));
    });

    // 스킬. GrantSkill 은 없던 스킬이면 띄우고, 있던 스킬이면 레벨을 올리고 Upgraded 를 보낸다. 그 이름의 스크립트가 없으면 거짓
    host.Bind("GrantSkill", [this](std::string_view name) { return GrantSkill(name); });
    host.Bind("SkillLevel", [this](std::string_view name) -> int64_t { return SkillLevel(name); });
    // 부른 스킬 인스턴스의 레벨. 스킬이 아니면 0
    host.Property("Level", [this](loom::HostSelf self) -> int64_t {
        for (const Skill& skill : skills_) {
            if (skill.script.Instance() == self.id) {
                return skill.level;
            }
        }
        return 0;
    });
    host.Bind("HealPlayer", [this](int64_t amount) {
        if (player_.dead) {
            return;
        }
        player_.hp = std::min(MaxHp(), player_.hp + static_cast<int>(std::max<int64_t>(amount, 0)));
    });
    // 부른 인스턴스의 보정치 기여를 value 로 바꾼다. 합은 기여의 합이고 인스턴스가 없어지면 그 기여도 빠진다
    host.Bind("SetStat", [this](loom::HostSelf self, int64_t stat, int64_t value) {
        if (stat < 0 || stat >= kStatCount || !self.handle.IsValid()) {
            return;
        }
        const Stat s = static_cast<Stat>(stat);
        for (StatContribution& c : stats_) {
            if (c.owner == self.handle && c.stat == s) {
                c.value = static_cast<int>(value);
                return;
            }
        }
        stats_.push_back({self.handle, s, static_cast<int>(value)});
    });
    host.Bind("StatBonus", [this](int64_t stat) -> int64_t {
        return stat >= 0 && stat < kStatCount ? StatTotal(static_cast<Stat>(stat)) : 0;
    });

    // 레벨업. 선택 화면이 떠 있는 동안 월드와 스크립트가 멈추고, 고르면 다음 틱에 고른 인자 자리(0 부터)를 돌려준다.
    // 빈 문자열은 숨긴 선택지다. 화면이 다른 까닭으로 닫히면(리셋·핫 리로드) -1
    host.Property("PendingLevelUps", [this]() -> int64_t { return pendingLevelUps_; });
    host.Bind("ConsumeLevelUp", [this]() {
        if (pendingLevelUps_ > 0) {
            pendingLevelUps_--;
        }
    });
    loom::HostFunction choose{
        "WaitChooseSkill",
        {loom::HostType::String},
        true,
        loom::HostType::Int,
        [this](loom::HostCall& call) -> std::optional<std::string> {
            std::vector<std::string> options;
            bool anyVisible = false;
            for (const loom::Value& option : call.args) {
                options.push_back(std::string(call.strings.GetString(option.stringId)));
                anyVisible = anyVisible || !options.back().empty();
            }
            if (!anyVisible) {
                return "보여 줄 선택지가 없다(모두 숨겼다)";
            }
            const uint64_t serial = OpenChoice(std::move(options));
            call.waitUntil = [this, serial](loom::Value& result) {
                if (choice_.serial == serial && choice_.answered) {
                    result = loom::Value::Int(choice_.cursor);
                    return true;
                }
                if (choice_.serial != serial || !choice_.open) {
                    result = loom::Value::Int(-1);
                    return true;
                }
                return false;
            };
            call.onCancel = [this, serial]() {
                if (choice_.serial == serial) {
                    CloseChoice();
                }
            };
            return std::nullopt;
        },
    };
    choose.waits = true;
    host.Add(std::move(choose));

    // 히트박스. 부른 인스턴스의 것이 되고, 그 인스턴스가 없어지면 함께 지운다. ticks 가 0 이하면 지울 때까지 산다.
    // 기본은 멈춰 있고, 관통 무한, 적마다 한 번 때리고, 넉백이 없다. 없는(이미 사라진) 번호에 대한 설정·지우기는 아무것도 하지 않는다
    host.Bind("SpawnHitbox", [this](loom::HostSelf self, int64_t look, loom::Vec2 pos, double radius, int64_t damage,
                                    int64_t ticks) -> int64_t {
        Hitbox h;
        h.id = nextHitboxId_++;
        h.owner = self.id;
        h.ownerHandle = self.handle;
        h.look = static_cast<HitboxLook>(std::clamp<int64_t>(look, 0, static_cast<int64_t>(HitboxLook::Count) - 1));
        h.x = pos.x;
        h.y = pos.y;
        h.radius = static_cast<float>(radius);
        h.damage = static_cast<int>(damage);
        h.ticks = ticks > 0 ? static_cast<int>(ticks) : -1;
        hitboxes_.push_back(std::move(h));
        return hitboxes_.back().id;
    });
    // 속도(초당 픽셀)
    host.Bind("SetHitboxVelocity", [this](int64_t id, loom::Vec2 v) {
        if (Hitbox* h = FindHitbox(id)) {
            h->vx = v.x;
            h->vy = v.y;
        }
    });
    // 남은 맞힐 수. 0 이하면 끝이 없다
    host.Bind("SetHitboxPierce", [this](int64_t id, int64_t count) {
        if (Hitbox* h = FindHitbox(id)) {
            h->pierce = count > 0 ? static_cast<int>(count) : -1;
        }
    });
    host.Bind("SetHitboxRehit", [this](int64_t id, int64_t ticks) {
        if (Hitbox* h = FindHitbox(id)) {
            h->rehit = static_cast<int>(std::max<int64_t>(ticks, 0));
        }
    });
    // 맞은 적을 미는 넉백 속도(초당 픽셀)
    host.Bind("SetHitboxKnockback", [this](int64_t id, double speed) {
        if (Hitbox* h = FindHitbox(id)) {
            h->knockback = static_cast<float>(speed);
        }
    });
    // 켜면 지금 위치를 플레이어 기준 오프셋으로 바꿔 플레이어를 따라간다. 속도는 오프셋을 옮긴다
    host.Bind("SetHitboxFollow", [this](int64_t id, bool on) {
        if (Hitbox* h = FindHitbox(id)) {
            if (on && !h->follow) {
                h->offsetX = h->x - player_.x;
                h->offsetY = h->y - player_.y;
            }
            h->follow = on;
        }
    });
    // 플레이어 둘레를 radius 반지름으로 angle(라디안)에서 시작해 speed(초당 라디안)로 돈다
    host.Bind("SetHitboxOrbit", [this](int64_t id, double radius, double angle, double speed) {
        if (Hitbox* h = FindHitbox(id)) {
            h->orbit = true;
            h->orbitRadius = static_cast<float>(radius);
            h->orbitAngle = static_cast<float>(angle);
            h->orbitSpeed = static_cast<float>(speed);
            PlaceAttachedHitbox(*h);
        }
    });
    // 따라가기면 플레이어 기준 오프셋, 아니면 월드 위치를 정한다
    host.Bind("SetHitboxPos", [this](int64_t id, loom::Vec2 pos) {
        if (Hitbox* h = FindHitbox(id)) {
            if (h->follow) {
                h->offsetX = pos.x;
                h->offsetY = pos.y;
            } else {
                h->x = pos.x;
                h->y = pos.y;
            }
            PlaceAttachedHitbox(*h);
        }
    });
    host.Bind("RemoveHitbox", [this](int64_t id) {
        if (Hitbox* h = FindHitbox(id)) {
            h->dead = true;
        }
    });
    // 부른 인스턴스가 띄운 히트박스를 모두 지운다
    host.Bind("ClearHitboxes", [this](loom::HostSelf self) {
        for (Hitbox& h : hitboxes_) {
            if (h.owner == self.id && h.ownerHandle == self.handle) {
                h.dead = true;
            }
        }
    });
    host.Bind("HitboxAlive", [this](int64_t id) { return FindHitbox(id) != nullptr; });

    // 무리 층. SpawnSquad 는 플레이어 둘레 스폰 고리에 구성원을 고르게 띄우고 무리 스크립트를 붙인다. 띄운 구성원 수를 돌려준다.
    // 무리 동사는 부른 무리 인스턴스의 목표를 바꾸고, 구성원 이동은 C++ 이 매 틱 그 목표로 한다
    host.Bind("SpawnSquad", [this](std::string_view script, int64_t kind, int64_t count) -> int64_t {
        return SpawnSquad(script, static_cast<int>(kind), static_cast<int>(std::clamp<int64_t>(count, 0, kTuning.maxEnemies)));
    });
    // 가운데를 한 자리에 둔다(따라가기를 끈다)
    framework::BindSelf(host, "SetSquadCenter", squads_, [](Squad& squad, loom::Vec2 center) {
        squad.centerX = center.x;
        squad.centerY = center.y;
        squad.follow = false;
    });
    framework::BindSelf(host, "SetSquadFollow", squads_, [](Squad& squad, bool on) { squad.follow = on; });
    framework::BindSelf(host, "SetSquadRadius", squads_,
                        [](Squad& squad, double radius) { squad.radius = static_cast<float>(std::max(radius, 0.0)); });
    // 구성원이 자리로 가는 속도(초당 픽셀)
    framework::BindSelf(host, "SetSquadSpeed", squads_,
                        [](Squad& squad, double speed) { squad.speed = static_cast<float>(std::max(speed, 0.0)); });
    // 부른 무리의 살아 있는 구성원 수. 무리가 아니면 0
    host.Property("SquadSize", [this](loom::HostSelf self) -> int64_t {
        const Squad* squad = squads_.Find(self.id);
        return squad ? squad->members : 0;
    });

    // 개체 층. 적마다 그 이름의 스크립트를 붙여 띄운다. 스크립트가 없으면 거짓.
    // 엘리트·보스처럼 일부러 띄우는 적이라 적 상한을 보지 않는다(잡몹이 상한을 채워도 나온다)
    host.Bind("SpawnScriptedEnemy", [this](std::string_view script, int64_t kind, loom::Vec2 pos) {
        return SpawnScriptedEnemy(script, static_cast<int>(kind), pos.x, pos.y) >= 0;
    });
    framework::BindObjectProperty(runtime_, "Pos", enemies_, [](const Enemy& e) { return loom::Vec2{e.x, e.y}; });
    framework::BindObjectProperty(runtime_, "Speed", enemies_, [](const Enemy& e) -> double { return e.speed; });
    framework::BindObjectProperty(runtime_, "Hp", enemies_, [](const Enemy& e) -> int64_t { return e.hp; });
    // 부른 개체 적이 다음에 다시 정할 때까지 갈 속도(초당 픽셀). 넉백·밀어내기는 C++ 이 더한다
    framework::BindSelf(host, "SetMove", enemies_, [](Enemy& e, loom::Vec2 velocity) {
        e.scripted.moveX = velocity.x;
        e.scripted.moveY = velocity.y;
    });

    // 범위 안 적 하나를 표준 라이브러리 난수로 고른 위치. 없으면 플레이어 위치
    host.Bind("RandomEnemyPos", [this](double range) {
        const Enemy* e = RandomEnemy(static_cast<float>(range));
        return e ? loom::Vec2{e->x, e->y} : loom::Vec2{player_.x, player_.y};
    });
    // 히트박스가 없어질 때(수명·관통을 다 쓰거나 지워질 때)까지 기다렸다가 마지막 자리를 돌려준다.
    // 지운 히트박스의 자리는 틱 끝 정리가 남기고 다음 틱에 읽는다. 없는 번호면 바로 플레이어 위치를 돌려준다
    loom::HostFunction waitEnd{
        "WaitHitboxEnd",
        {loom::HostType::Int},
        false,
        loom::HostType::Vec2,
        [this](loom::HostCall& call) -> std::optional<std::string> {
            const int64_t id = call.args[0].integer;
            loom::Vec2 last{player_.x, player_.y};
            if (const Hitbox* h = FindHitbox(id)) {
                last = {h->x, h->y};
            }
            // 같은 틱에 지운 히트박스는 dead 표시만 된 채 남아 있고, 정리된 뒤에는 그 틱의 endedHitboxes_ 에 자리가 남는다
            call.waitUntil = [this, id, last](loom::Value& result) mutable {
                auto live = std::find_if(hitboxes_.begin(), hitboxes_.end(), [id](const Hitbox& h) { return h.id == id; });
                if (live != hitboxes_.end()) {
                    last = {live->x, live->y};
                    if (!live->dead) {
                        return false;
                    }
                } else {
                    for (const EndedHitbox& ended : endedHitboxes_) {
                        if (ended.id == id) {
                            last = {ended.x, ended.y};
                            break;
                        }
                    }
                }
                result = loom::Value::Vec2(last.x, last.y);
                return true;
            };
            return std::nullopt;
        },
    };
    waitEnd.waits = true;
    host.Add(std::move(waitEnd));
    // 진화. 가진 스킬 from 을 스크립트 to 로 갈아 끼운다(레벨은 그대로)
    host.Bind("EvolveSkill", [this](std::string_view from, std::string_view to) { return EvolveSkill(from, to); });

    // 엘리트·보스. 최대 체력은 종류 표의 체력이다
    framework::BindObjectProperty(runtime_, "MaxHp", enemies_,
                                  [](const Enemy& e) -> int64_t { return kEnemyKinds[static_cast<size_t>(e.kind)].hp; });
    // 부른 개체 적에 ticks 동안 예고 표시를 건다(그리기만 한다)
    framework::BindSelf(host, "Telegraph", enemies_,
                        [](Enemy& e, int64_t ticks) { e.scripted.warnTicks = static_cast<int>(std::max<int64_t>(ticks, 0)); });
    // 부른 인스턴스 소유 적 탄(속도는 초당 픽셀). 플레이어만 맞히고 맞히면 사라진다. ticks 가 0 이하면 무한
    host.Bind("SpawnShot", [this](loom::HostSelf self, loom::Vec2 pos, loom::Vec2 velocity, double radius, int64_t damage,
                                  int64_t ticks) -> int64_t {
        return SpawnShot(pos.x, pos.y, velocity.x, velocity.y, static_cast<float>(radius), static_cast<int>(damage),
                         static_cast<int>(ticks), self.id, self.handle);
    });
    // 플레이어 둘레 스폰 고리의 무작위 자리(월드 난수)
    host.Bind("RandomRingPos", [this]() {
        float x = 0.0f;
        float y = 0.0f;
        RingPosition(rng_.NextFloat() * 6.2831853f, x, y);
        return loom::Vec2{x, y};
    });
    // 보물 상자. 주운 상자 수를 늘리고, 레벨업 스크립트가 하나씩 열고 ConsumeChest 한다
    host.Property("PendingChests", [this]() -> int64_t { return pendingChests_; });
    host.Bind("ConsumeChest", [this]() {
        if (pendingChests_ > 0) {
            pendingChests_--;
        }
    });
    // 화면 가운데 알림. 새로 부르면 앞의 것을 바꾼다
    host.Bind("Announce", [this](std::string_view text, int64_t ticks) {
        banner_.text = std::string(text);
        banner_.ticks = static_cast<int>(std::max<int64_t>(ticks, 0));
    });
    // 런을 클리어로 끝낸다
    host.Bind("ClearRun", [this]() { ClearRun(); });
}

}  // namespace survivor
