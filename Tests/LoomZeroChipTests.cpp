// LoomZero 속성 칩 테스트: 실제 VoltHunter 스크립트의 보상 칩, 보스 처치로 해금·장착, 차지샷에 실리는 속성(일반 샷은 늘 None, 기억한 차지샷은
// 나가는 틱의 칩), 차지샷 명중 불꽃 종류, 다시 시작·문 전환·Reset 에서의 수명, 디버그로 띄운 보스의 보상 없음, EquipChip·SetChipUnlocked 규칙

#include "LoomZeroTestSupport.h"

using namespace loomzero_test;

namespace {

using loomzero::Element;

constexpr std::string_view kBossRoom = "S1Boss";
constexpr std::string_view kBossScript = "VoltHunter";

std::string ElementText(Element e) { return std::string(loomzero::kElementNames[static_cast<size_t>(e)]); }

// 실제 스크립트·시트·프로젝트 방으로 보스 방 S1Boss 에 선 월드. 플레이어는 피해를 받지 않는다
bool MakeBossWorld(loomzero::World& world, std::string& reason) {
    std::string err;
    if (!world.LoadScripts(fs::path(LOOM_LOOMZERO_DIR) / "Scripts", err) || !world.LoadRoomDirectory(fs::path(LOOM_LOOMZERO_DIR) / "Rooms", err) ||
        !world.LoadSprites(LoomZeroAssets(), err)) {
        reason = err;
        return false;
    }
    const int room = world.FindRoomIndex(kBossRoom);
    if (room < 0) {
        reason = "S1Boss 방이 없다";
        return false;
    }
    world.MutablePractice().godMode = true;
    world.WarpToRoom(room);
    if (!StepUntilGrounded(world, Hold(0)) || world.FindBoss() == nullptr || world.MobScript(*world.FindBoss()) != kBossScript) {
        reason = "검사 배치가 틀렸다: S1Boss 에 VoltHunter 보스가 나오지 않았다";
        return false;
    }
    return true;
}

// 날아가는 샷이 모두 사라질 때까지(화면 밖으로 나가거나 맞을 때까지) 돌린다
void StepUntilNoShots(loomzero::World& world) {
    for (int t = 0; t < kTickLimit && !world.Shots().empty(); ++t) {
        world.Step(Hold(0));
    }
}

// 이번 틱에 낸 샷(머즐 틱이 지금 틱)의 속성을 element 에 담는다. 머즐 속성(Player::muzzleElement)은 FireNow 가 샷과 같은 값으로 적고,
// 낸 틱 뒤에도 날아가는 새 샷(쏜 순서 마지막, 낸 자리에서 한 틱만큼 갔다)이 있으면 그 Shot::element 가 머즐 속성과 같은지도 본다
bool ReadFiredElement(const loomzero::World& world, bool charged, Element& element, std::string& reason) {
    const loomzero::Player& p = world.PlayerState();
    if (p.muzzleTick != world.TickCount() || p.muzzleCharged != charged) {
        reason = charged ? "다 모은 차지샷이 나가지 않았다" : "일반 샷이 나가지 않았다";
        return false;
    }
    element = p.muzzleElement;
    if (!world.Shots().empty()) {
        const loomzero::Shot& last = world.Shots().back();
        if (last.charged == charged && std::fabs(last.x - last.startX - framework::PerTick(last.vx)) <= kEps && last.element != element) {
            reason = "샷의 속성(" + ElementText(last.element) + ")과 머즐 속성(" + ElementText(element) + ")이 다르다";
            return false;
        }
    }
    return true;
}

// 날아가는 샷이 다 사라진 뒤 일반 샷 한 발을 내고 그 속성을 담는다
bool FireNormal(loomzero::World& world, Element& element, std::string& reason) {
    StepUntilNoShots(world);
    WaitFireInterval(world, Hold(0));
    world.Step(PressShot());
    if (!ReadFiredElement(world, false, element, reason)) {
        return false;
    }
    world.Step(Hold(0));
    return true;
}

// 날아가는 샷이 다 사라진 뒤 샷 키를 눌러 다 모으고 떼어 차지샷 한 발을 내고 그 속성을 담는다. 발사 간격 안에 떼어 기억되었으면 나가는 틱까지 돌린다
bool FireCharged(loomzero::World& world, Element& element, std::string& reason) {
    StepUntilNoShots(world);
    WaitFireInterval(world, Hold(0));
    const loomzero::Player& p = world.PlayerState();
    world.Step(PressShot());
    for (int t = 0; t < kTickLimit && p.charge != loomzero::ChargeLevel::Full; ++t) {
        world.Step(HoldShot());
    }
    if (p.charge != loomzero::ChargeLevel::Full) {
        reason = "샷 키를 누르고 있어도 충전이 다 차지 않았다";
        return false;
    }
    world.Step(Hold(0));
    for (int t = 0; t < kTickLimit && p.queuedShot == loomzero::QueuedShot::Charged; ++t) {
        world.Step(Hold(0));
    }
    return ReadFiredElement(world, true, element, reason);
}

// 보스 처치 뒤 히트스톱이 끝날 때까지 돌린다(그동안은 입력을 받지 않는다)
void StepPastHitstop(loomzero::World& world) {
    for (int t = 0; t < kTickLimit && world.HitstopTicks() > 0; ++t) {
        world.Step(Hold(0));
    }
    world.Step(Hold(0));
}

// 실제 VoltHunter 스크립트가 보상 칩을 Volt 로 정한다. 쓰러뜨리기 전에는 칩이 없고 차지샷·일반 샷 모두 None 이며, 쓰러뜨리면 Volt 를 해금하고
// 바로 끼워 그 뒤 차지샷은 Volt, 일반 샷은 그대로 None 이다
bool RunChipBossRewardTest(std::string& reason) {
    loomzero::World world;
    if (!MakeBossWorld(world, reason)) {
        return false;
    }
    if (world.FindBoss()->rewardChip != Element::Volt) {
        reason = "VoltHunter 의 보상 칩이 Volt 가 아니다(" + ElementText(world.FindBoss()->rewardChip) + ")";
        return false;
    }
    if (world.ChipUnlocked(Element::Volt) || world.EquippedChip() != Element::None) {
        reason = "보스를 쓰러뜨리기 전에 Volt 칩이 해금되었거나 칩이 끼워져 있다";
        return false;
    }
    Element normal = Element::Count;
    Element charged = Element::Count;
    if (!FireNormal(world, normal, reason) || !FireCharged(world, charged, reason)) {
        reason = "쓰러뜨리기 전: " + reason;
        return false;
    }
    if (normal != Element::None || charged != Element::None) {
        reason = "쓰러뜨리기 전 샷의 속성이 None 이 아니다(일반 " + ElementText(normal) + ", 차지 " + ElementText(charged) + ")";
        return false;
    }
    world.DamageMob(static_cast<size_t>(BossIndex(world)), world.FindBoss()->hp);
    if (world.FindBoss() != nullptr || !world.ChipUnlocked(Element::Volt) || world.EquippedChip() != Element::Volt) {
        reason = "보스를 쓰러뜨렸는데 Volt 칩이 해금되어 끼워지지 않았다";
        return false;
    }
    StepPastHitstop(world);
    if (!FireNormal(world, normal, reason) || !FireCharged(world, charged, reason)) {
        reason = "쓰러뜨린 뒤: " + reason;
        return false;
    }
    if (normal != Element::None || charged != Element::Volt) {
        reason = "쓰러뜨린 뒤 일반 샷이 None 이 아니거나 차지샷이 Volt 가 아니다(일반 " + ElementText(normal) + ", 차지 " + ElementText(charged) + ")";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 차지샷은 나가는 틱에 끼운 칩을 싣고 일반 샷은 늘 None 이다. 칩을 빼면 차지샷도 None 이다. 발사 간격 안에 떼어 기억한 차지샷은 뗀 틱이 아니라
// 실제로 나가는 틱의 칩을 싣는다(간격을 모으는 시간보다 길게 늘려 본다)
bool RunChipShotElementTest(std::string& reason) {
    {
        loomzero::World world;
        if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
            return false;
        }
        world.SetChipUnlocked(Element::Volt, true);
        if (!world.EquipChip(Element::Volt)) {
            reason = "해금한 Volt 칩을 끼우지 못했다";
            return false;
        }
        Element normal = Element::Count;
        Element charged = Element::Count;
        if (!FireNormal(world, normal, reason) || !FireCharged(world, charged, reason)) {
            return false;
        }
        if (normal != Element::None || charged != Element::Volt) {
            reason = "Volt 칩을 끼웠는데 일반 샷이 None 이 아니거나 차지샷이 Volt 가 아니다(일반 " + ElementText(normal) + ", 차지 " + ElementText(charged) + ")";
            return false;
        }
        world.EquipChip(Element::None);
        if (!FireCharged(world, charged, reason)) {
            return false;
        }
        if (charged != Element::None) {
            reason = "칩을 뺐는데 차지샷이 None 이 아니다(" + ElementText(charged) + ")";
            return false;
        }
        if (!NoRuntimeErrors(world.RuntimeErrors(), reason)) {
            return false;
        }
    }
    const TuningGuard guard;
    loomzero::MutableTuning().shotFireInterval = kTickLimit / 4;
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
        return false;
    }
    const loomzero::Player& p = world.PlayerState();
    world.Step(PressShot());
    const int64_t first = p.muzzleTick;
    for (int t = 0; t < kTickLimit && p.charge != loomzero::ChargeLevel::Full; ++t) {
        world.Step(HoldShot());
    }
    world.Step(Hold(0));
    if (p.queuedShot != loomzero::QueuedShot::Charged || ChargedShots(world) != 0 || world.TickCount() >= first + kTuning.shotFireInterval) {
        reason = "검사 배치가 틀렸다: 발사 간격 안에 뗀 차지샷이 기억되지 않았다";
        return false;
    }
    world.SetChipUnlocked(Element::Volt, true);
    world.EquipChip(Element::Volt);
    for (int t = 0; t < kTickLimit && p.queuedShot == loomzero::QueuedShot::Charged; ++t) {
        world.Step(Hold(0));
    }
    Element charged = Element::Count;
    if (!ReadFiredElement(world, true, charged, reason)) {
        reason = "기억한 차지샷: " + reason;
        return false;
    }
    if (charged != Element::Volt) {
        reason = "칩 없이 떼어 기억한 차지샷이 Volt 칩을 끼운 뒤 나갔는데 속성이 Volt 가 아니다(" + ElementText(charged) + ")";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 차지샷이 잡몹에 맞은 자리 불꽃은 칩이 없으면 ChargedShot, Volt 칩이면 ChargedVolt 다. 표적은 잡몹 무적으로 쓰러지지 않게 둔다
bool RunChipHitSparkTest(std::string& reason) {
    loomzero::World world;
    if (!MakeDummyWorld(world, loomzero::DummyFire::None, kTickLimit, reason) || !StepUntilGrounded(world, Hold(0))) {
        return false;
    }
    world.MutablePractice().mobsInvincible = true;
    for (const Element chip : {Element::None, Element::Volt}) {
        world.SetChipUnlocked(Element::Volt, true);
        world.EquipChip(chip);
        Element charged = Element::Count;
        if (!FireCharged(world, charged, reason)) {
            return false;
        }
        const loomzero::HitSparkKind want = chip == Element::Volt ? loomzero::HitSparkKind::ChargedVolt : loomzero::HitSparkKind::ChargedShot;
        const loomzero::HitSparkKind other = chip == Element::Volt ? loomzero::HitSparkKind::ChargedShot : loomzero::HitSparkKind::ChargedVolt;
        bool hit = false;
        for (int t = 0; t < kTickLimit && !hit && ChargedShots(world) > 0; ++t) {
            world.Step(Hold(0));
            if (!NewSparks(world, other).empty()) {
                reason = ElementText(chip) + " 칩으로 쏜 차지샷의 명중 불꽃 종류가 틀렸다";
                return false;
            }
            hit = !NewSparks(world, want).empty();
        }
        if (!hit) {
            reason = ElementText(chip) + " 칩으로 쏜 차지샷이 표적에 맞아 그 속성의 불꽃을 남기지 않았다";
            return false;
        }
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 해금과 끼운 칩은 다시 시작과 문 전환에도 남고 Reset 이 지운다. 실제 보스를 쓰러뜨려 얻은 뒤 왼쪽 문으로 나가 본다
bool RunChipLifetimeTest(std::string& reason) {
    loomzero::World world;
    if (!MakeBossWorld(world, reason)) {
        return false;
    }
    const int bossRoom = world.CurrentRoomIndex();
    world.DamageMob(static_cast<size_t>(BossIndex(world)), world.FindBoss()->hp);
    StepPastHitstop(world);
    const auto kept = [&world]() { return world.ChipUnlocked(Element::Volt) && world.EquippedChip() == Element::Volt; };
    if (!kept()) {
        reason = "검사 배치가 틀렸다: 보스를 쓰러뜨렸는데 Volt 칩을 얻지 못했다";
        return false;
    }
    world.RespawnPlayer();
    if (!kept()) {
        reason = "다시 시작했더니 Volt 칩 해금이나 장착이 풀렸다";
        return false;
    }
    if (!StepUntilTransition(world, -1)) {
        reason = "검사 배치가 틀렸다: 보스를 쓰러뜨린 뒤 왼쪽 문으로 나가지 못했다";
        return false;
    }
    for (int t = 0; t < kTickLimit && Phase(world) != loomzero::TransitionPhase::None; ++t) {
        world.Step(Hold(0));
    }
    if (world.CurrentRoomIndex() == bossRoom || !kept()) {
        reason = "문으로 다른 방에 들어갔더니 Volt 칩 해금이나 장착이 풀렸다(또는 방을 나가지 못했다)";
        return false;
    }
    world.Reset();
    if (world.ChipUnlocked(Element::Volt) || world.EquippedChip() != Element::None) {
        reason = "Reset 뒤에도 Volt 칩 해금이나 장착이 남았다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// 디버그로 띄운 VoltHunter 도 스크립트가 보상 칩을 정하지만, 쓰러뜨려도 칩을 해금하지 않는다
bool RunChipDebugBossTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason) || !StepUntilGrounded(world, Hold(0))) {
        return false;
    }
    world.MutablePractice().godMode = true;
    const loomzero::Body& b = world.PlayerState().body;
    if (!world.SpawnDebugMob(kBossScript, b.x + 8.0f * kTileSize, Bottom(b))) {
        reason = "VoltHunter 를 디버그로 띄우지 못했다";
        return false;
    }
    world.Step(Hold(0));
    const int boss = BossIndex(world);
    if (boss < 0 || !world.Mobs()[static_cast<size_t>(boss)].debug || world.Mobs()[static_cast<size_t>(boss)].rewardChip != Element::Volt) {
        reason = "디버그로 띄운 VoltHunter 가 보스·디버그 표시가 아니거나 보상 칩이 Volt 가 아니다";
        return false;
    }
    world.DamageMob(static_cast<size_t>(boss), world.Mobs()[static_cast<size_t>(boss)].hp);
    if (BossIndex(world) >= 0) {
        reason = "검사 배치가 틀렸다: 디버그로 띄운 VoltHunter 가 쓰러지지 않았다";
        return false;
    }
    if (world.ChipUnlocked(Element::Volt) || world.EquippedChip() != Element::None) {
        reason = "디버그로 띄운 VoltHunter 를 쓰러뜨렸는데 Volt 칩이 해금되었거나 끼워졌다";
        return false;
    }
    return NoRuntimeErrors(world.RuntimeErrors(), reason);
}

// EquipChip 은 해금하지 않은 칩을 받지 않고(끼운 칩은 그대로) None 은 늘 받는다. 해금을 끄면(SetChipUnlocked) 그 칩을 끼우고 있었을 때 칩이 빠진다
bool RunChipEquipRulesTest(std::string& reason) {
    loomzero::World world;
    if (!MakeWorld(world, kFlatRoom, reason)) {
        return false;
    }
    if (world.EquipChip(Element::Volt) || world.EquippedChip() != Element::None) {
        reason = "해금하지 않은 Volt 칩을 끼웠다";
        return false;
    }
    if (!world.EquipChip(Element::None) || world.EquippedChip() != Element::None) {
        reason = "칩 빼기(None)를 받지 않았다";
        return false;
    }
    world.SetChipUnlocked(Element::Volt, true);
    if (!world.EquipChip(Element::Volt) || world.EquippedChip() != Element::Volt) {
        reason = "해금한 Volt 칩을 끼우지 못했다";
        return false;
    }
    if (!world.EquipChip(Element::None) || world.EquippedChip() != Element::None || !world.ChipUnlocked(Element::Volt)) {
        reason = "칩을 뺐더니 None 이 아니거나 해금이 풀렸다";
        return false;
    }
    world.EquipChip(Element::Volt);
    world.SetChipUnlocked(Element::Volt, false);
    if (world.ChipUnlocked(Element::Volt) || world.EquippedChip() != Element::None) {
        reason = "끼운 Volt 칩의 해금을 껐는데 해금이 남았거나 칩이 빠지지 않았다";
        return false;
    }
    return true;
}

}  // namespace

void RunLoomZeroChipTests(int& passed, int& failed) {
    RunTest("LoomZero/chip_boss_reward", RunChipBossRewardTest, passed, failed);
    RunTest("LoomZero/chip_shot_element", RunChipShotElementTest, passed, failed);
    RunTest("LoomZero/chip_hit_spark", RunChipHitSparkTest, passed, failed);
    RunTest("LoomZero/chip_lifetime", RunChipLifetimeTest, passed, failed);
    RunTest("LoomZero/chip_debug_boss", RunChipDebugBossTest, passed, failed);
    RunTest("LoomZero/chip_equip_rules", RunChipEquipRulesTest, passed, failed);
}
