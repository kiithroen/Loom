#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/SpriteAnim.h"
#include "Loom/RuntimeTools.h"

namespace loomzero {

// LoomZero 캐릭터 애니메이션(헤드리스). Aseprite 시트 묶음을 읽고, 엔티티 상태로 재생할 태그를 고른다.
// 재생기는 Player·Mob 의 CharacterAnim 에 있고 World 가 틱 끝마다 태그를 틀고 한 틱 진행한다. 스크립트가 튼 태그는 상태로 고른 태그를 덮는다.
// 렌더러는 지금 프레임만 그린다

struct Player;
struct Mob;

// 캐릭터 시트 하나. name 은 시트 JSON 파일 이름에서 확장자를 뺀 것이다
struct CharacterSheet {
    std::string name;
    std::shared_ptr<const framework::SpriteAnimSet> set;
};

// 스크립트가 튼 태그가 상태로 고른 태그를 덮는 방식
enum class AnimOverride : uint8_t {
    None,  // 덮지 않는다. World 가 틱마다 상태로 고른 태그를 튼다
    Once,  // PlayAnim·WaitAnim. 태그가 끝나면 풀린다
    Loop,  // LoopAnim. StopAnim 하거나 다른 태그를 틀 때까지 돈다
};

// 엔티티 하나의 애니메이션 상태
struct CharacterAnim {
    framework::SpriteAnimator animator;  // 그리기용. 시트를 읽지 않았으면 비어 있다
    AnimOverride scripted = AnimOverride::None;
};

// 플레이어 시트 이름. 잡몹 시트 이름은 그 잡몹을 띄우는 스크립트 이름(SpawnGlyphs)이다
inline constexpr std::string_view kPlayerSheet = "Player";
// 잡몹 시트에 이 태그가 있으면 체력이 절반 이하일 때 태그 첫 프레임을 몸 위에 겹쳐 그린다(보스 갑각의 금)
inline constexpr std::string_view kDamagedOverlayTag = "cracks";
// 잡몹 시트에 이 태그가 있으면 막는 동안 막기 번쩍임 틱(Mob::guardFlashTicks)이 남아 있을 때 태그 첫 프레임을 흰 실루엣으로 겹쳐 그린다(방패 번쩍임).
// 태그 프레임에는 막기 태그(guard·guardidle) 프레임과 같은 자리에 방패만 그린다
inline constexpr std::string_view kGuardFlashTag = "guardflash";
// 공격 상자 이름(플레이어·잡몹 시트 공통). 같은 이름 이벤트(셀 사용자 데이터)가 있는 프레임에서만 켜진다.
// 플레이어의 켜진 상자는 닿은 잡몹을 베고, 잡몹의 켜진 상자는 닿은 플레이어에게 접촉 피해를 준다
inline constexpr std::string_view kAttackBox = "attack";
// 피격 상자 이름(플레이어·잡몹 시트 공통, 없어도 된다). 공격 상자와 같이 같은 이름 이벤트가 있는 프레임에서만 켜지고,
// 켜진 프레임에서는 기본 피격 판정(플레이어는 튜닝 크기 상자, 잡몹은 몸통)을 갈음한다(World::PlayerHurtBox·MobHurtBox)
inline constexpr std::string_view kHurtBox = "hurtbox";
// 세이버 땅 콤보의 마지막 타(3타) 태그. 이 베기가 잡몹을 맞히면 브레이크 게이지를 깎는다
inline constexpr std::string_view kComboFinishTag = "slash3";

// dir 의 *.json 을 read 로 읽어 플레이어와 SpawnGlyphs 의 스크립트(시트가 없는 것으로 표시한 스크립트는 뺀다)마다 시트 하나씩 그 순서로 out 에 채운다. 다른 JSON 은 읽지 않는다.
// 플레이어 시트는 PlayerAnimTag 가 고르는 태그와 베기 태그(slash1·slash2·slash3·airslash·dashslash·wallslash),
// 공격 상자(kAttackBox)와 같은 이름 이벤트를(사격 변형 PlayerShootTag 는 없어도 된다),
// 잡몹 시트는 idle 을 가져야 한다. 피격 상자(kHurtBox)는 어느 시트든 없어도 되지만 상자와 같은 이름 이벤트가 함께 있어야 한다.
// 시트가 없거나 읽기에 실패하거나 태그가 모자라면 error 에 "파일 이름: 까닭"을 넣고 out 을 그대로 둔다
bool LoadCharacterSheets(const std::filesystem::path& dir, std::vector<CharacterSheet>& out, std::string& error,
                         loom::FolderReader read = loom::ReadFolderFiles);

// 플레이어 상태로 고른 태그. 피격 → 대시 → 벽 미끄럼 → 공중(오르면 jump, 내리면 fall) → 달리기 → 서기 순으로 먼저 맞는 것이다
std::string_view PlayerAnimTag(const Player& player);
// 상태 태그 tag 의 사격 변형(idle → shoot, run·jump·fall·wall·dash → 이름 뒤에 shoot). 변형이 없는 태그(hurt 등)면 빈 문자열이다
std::string_view PlayerShootTag(std::string_view tag);
// 지금 월드 틱 tick 이 샷이 나간 틱(Player::muzzleTick)부터 kTuning.shootPoseTicks 틱 안이면 true 다(사격 자세)
bool PlayerShootPose(const Player& player, int64_t tick);
// 틱 끝에 플레이어 애니메이션을 한 틱 진행한다(시트가 없으면 아무것도 하지 않는다). 상태 태그(PlayerAnimTag)를 고르되 사격 자세이고 시트에
// 그 사격 변형이 있으면 변형을 튼다. 상태 태그와 그 변형 사이를 오갈 때는 위상을 잇는다(SpriteAnimator::PlayInPhase). 스크립트가 덮은 태그가 먼저다
void StepPlayerAnim(Player& player, int64_t tick);
// 잡몹 상태로 고른 태그. 막기(멈춰 있으면 guardidle, 아니면 guard) → 공중(air) → 걷기(walk) → 서기(idle) 순으로 조건이 맞고 set 에 있는 첫 태그다.
// 멈춰 막는데 guardidle 이 없으면 guard 를 쓴다
std::string_view MobAnimTag(const Mob& mob, const framework::SpriteAnimSet& set);

// 스크립트 동사가 tag 를 mode(None 이 아니다)로 덮어 튼다. Once 는 태그에 repeat 가 있으면 그만큼, 없으면 한 바퀴 돈다.
// 처음부터 다시 틀되, 같은 태그를 Loop 로 덮어 돌리는 중에 다시 Loop 로 틀면 그대로 둔다.
// 시트가 없으면 아무것도 하지 않고 true, 시트에 tag 가 없으면 false 이고 아무것도 바꾸지 않는다
bool PlayScriptedAnim(CharacterAnim& anim, std::string_view tag, AnimOverride mode);
// 틱 끝에 부른다. 덮은 태그가 끝났거나 시트를 바꾸며 사라졌으면 풀고, 풀려 있으면 autoTag 를 튼 뒤 한 틱 진행한다.
// phaseTag 가 비어 있지 않고 지금 도는 태그면 autoTag 를 그 위상에 이어 튼다(SpriteAnimator::PlayInPhase)
void StepCharacterAnim(CharacterAnim& anim, std::string_view autoTag, std::string_view phaseTag = {});

}  // namespace loomzero
