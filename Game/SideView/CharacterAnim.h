#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "Framework/SpriteAnim.h"
#include "Loom/RuntimeTools.h"

namespace sideview {

// 횡스크롤 캐릭터 애니메이션(헤드리스). Aseprite 시트 묶음을 읽고, 엔티티 상태로 재생할 태그를 고른다.
// 재생기(framework::SpriteAnimator)는 Player·Mob 에 있고 World 가 틱 끝마다 태그를 틀고 한 틱 진행한다. 렌더러는 지금 프레임만 그린다

struct Player;
struct Mob;

// 캐릭터 시트 하나. name 은 시트 JSON 파일 이름에서 확장자를 뺀 것이다
struct CharacterSheet {
    std::string name;
    std::shared_ptr<const framework::SpriteAnimSet> set;
};

// 플레이어 시트 이름. 잡몹 시트 이름은 그 잡몹을 띄우는 스크립트 이름(SpawnGlyphs)이다
inline constexpr std::string_view kPlayerSheet = "Player";
// 잡몹 시트에 이 태그가 있으면 체력이 절반 이하일 때 태그 첫 프레임을 몸 위에 겹쳐 그린다(보스 갑각의 금)
inline constexpr std::string_view kDamagedOverlayTag = "cracks";

// dir 의 *.json 을 read 로 읽어 플레이어와 SpawnGlyphs 의 스크립트마다 시트 하나씩 그 순서로 out 에 채운다. 다른 JSON 은 읽지 않는다.
// 플레이어 시트는 PlayerAnimTag 가 고르는 태그를 모두, 잡몹 시트는 idle 을 가져야 한다.
// 시트가 없거나 읽기에 실패하거나 태그가 모자라면 error 에 "파일 이름: 까닭"을 넣고 out 을 그대로 둔다
bool LoadCharacterSheets(const std::filesystem::path& dir, std::vector<CharacterSheet>& out, std::string& error,
                         loom::FolderReader read = loom::ReadFolderFiles);

// 플레이어 상태로 고른 태그. 피격 → 슬라이드 → 대시 → 벽 미끄럼 → 공중(오르면 jump, 내리면 fall) → 달리기 → 서기 순으로 먼저 맞는 것이다
std::string_view PlayerAnimTag(const Player& player);
// 잡몹 상태로 고른 태그. 막기(guard) → 공중(air) → 걷기(walk) → 서기(idle) 순으로 조건이 맞고 set 에 있는 첫 태그다
std::string_view MobAnimTag(const Mob& mob, const framework::SpriteAnimSet& set);

}  // namespace sideview
