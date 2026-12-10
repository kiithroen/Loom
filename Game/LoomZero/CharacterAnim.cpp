#include "CharacterAnim.h"

#include <array>
#include <vector>

#include "Room.h"
#include "Tuning.h"
#include "World.h"

namespace loomzero {

namespace {

constexpr std::string_view kIdle = "idle";
constexpr std::string_view kRun = "run";
constexpr std::string_view kJump = "jump";
constexpr std::string_view kFall = "fall";
constexpr std::string_view kWall = "wall";
constexpr std::string_view kDash = "dash";
constexpr std::string_view kHurt = "hurt";
constexpr std::string_view kAir = "air";
constexpr std::string_view kWalk = "walk";
constexpr std::string_view kGuard = "guard";
constexpr std::string_view kGuardIdle = "guardidle";

// PlayerAnimTag 가 고를 수 있는 태그 전부
constexpr std::array<std::string_view, 7> kPlayerTags{kIdle, kRun, kJump, kFall, kWall, kDash, kHurt};
// 상태 태그와 그 사격 변형. 변형은 다리·몸통이 같은 프레임에 버스터 팔만 앞으로 뻗은 태그이고 시트에 없어도 된다(그때는 상태 태그를 튼다)
struct ShootVariant {
    std::string_view tag;
    std::string_view shoot;
};
constexpr std::array<ShootVariant, 6> kShootVariants{{
    {kIdle, "shoot"}, {kRun, "runshoot"}, {kJump, "jumpshoot"}, {kFall, "fallshoot"}, {kWall, "wallshoot"}, {kDash, "dashshoot"},
}};
// 플레이어 스크립트(Player.loom)가 WaitAttack 으로 트는 베기 태그. 시트를 읽을 때 미리 확인해 베는 순간의 런타임 오류를 막는다
constexpr std::array<std::string_view, 6> kPlayerAttackTags{"slash1", "slash2", "slash3", "airslash", "dashslash", "wallslash"};

const loom::FolderFile* FindFile(const std::vector<loom::FolderFile>& files, std::string_view fileName) {
    for (const loom::FolderFile& file : files) {
        if (file.name == fileName) {
            return &file;
        }
    }
    return nullptr;
}

}  // namespace

bool LoadCharacterSheets(const std::filesystem::path& dir, std::vector<CharacterSheet>& out, std::string& error,
                         loom::FolderReader read) {
    std::vector<loom::FolderFile> files;
    if (!read(dir, ".json", "스프라이트 시트", files, error)) {
        return false;
    }
    std::vector<std::string_view> names{kPlayerSheet};
    for (const SpawnGlyph& glyph : SpawnGlyphs()) {
        if (glyph.sheet) {
            names.push_back(glyph.script);
        }
    }
    std::vector<CharacterSheet> next;
    for (const std::string_view name : names) {
        const std::string fileName = std::string(name) + ".json";
        const loom::FolderFile* file = FindFile(files, fileName);
        if (file == nullptr) {
            error = fileName + ": 캐릭터 시트가 없다";
            return false;
        }
        auto set = std::make_shared<framework::SpriteAnimSet>();
        std::string parseError;
        if (!framework::ParseAsepriteSheet(file->text, *set, parseError)) {
            error = fileName + ": " + parseError;
            return false;
        }
        const bool player = name == kPlayerSheet;
        std::vector<std::string_view> tags(1, kIdle);
        if (player) {
            tags.assign(kPlayerTags.begin(), kPlayerTags.end());
            tags.insert(tags.end(), kPlayerAttackTags.begin(), kPlayerAttackTags.end());
        }
        for (const std::string_view tag : tags) {
            if (set->FindClip(tag) < 0) {
                error = fileName + ": 태그 " + std::string(tag) + " 가 없다";
                return false;
            }
        }
        // 베기 판정은 공격 상자 슬라이스와 그 상자를 켜는 같은 이름 이벤트가 둘 다 있어야 한다
        if (player && set->FindBox(kAttackBox) < 0) {
            error = fileName + ": 상자 " + std::string(kAttackBox) + " 가 없다";
            return false;
        }
        if (player && set->FindEvent(kAttackBox) < 0) {
            error = fileName + ": 이벤트 " + std::string(kAttackBox) + " 가 없다";
            return false;
        }
        // 피격 상자는 없어도 되지만, 슬라이스만 있거나 이벤트만 있으면 상자가 켜지지 않으니 그린 쪽의 실수로 본다
        const bool hurtSlice = set->FindBox(kHurtBox) >= 0;
        if (hurtSlice != (set->FindEvent(kHurtBox) >= 0)) {
            error = fileName + (hurtSlice ? ": 이벤트 " : ": 상자 ") + std::string(kHurtBox) + " 가 없다";
            return false;
        }
        next.push_back({std::string(name), std::move(set)});
    }
    out = std::move(next);
    return true;
}

std::string_view PlayerAnimTag(const Player& p) {
    const Body& b = p.body;
    if (p.hurtTicks > 0) {
        return kHurt;
    }
    if (p.dashTicks > 0) {
        return kDash;
    }
    if (p.wallSliding) {
        return kWall;
    }
    if (!b.grounded) {
        return b.vy < 0.0f ? kJump : kFall;
    }
    if (p.moveX != 0 && b.vx != 0.0f) {
        return kRun;
    }
    return kIdle;
}

std::string_view PlayerShootTag(std::string_view tag) {
    for (const ShootVariant& v : kShootVariants) {
        if (v.tag == tag) {
            return v.shoot;
        }
    }
    return {};
}

bool PlayerShootPose(const Player& player, int64_t tick) {
    if (player.muzzleTick < 0) {
        return false;
    }
    const int64_t age = tick - player.muzzleTick;
    return age >= 0 && age < kTuning.shootPoseTicks;
}

void StepPlayerAnim(Player& player, int64_t tick) {
    const framework::SpriteAnimSet* set = player.anim.animator.Set();
    if (set == nullptr) {
        return;
    }
    const std::string_view tag = PlayerAnimTag(player);
    std::string_view shoot = PlayerShootTag(tag);
    if (!shoot.empty() && set->FindClip(shoot) < 0) {
        shoot = {};
    }
    // 변형 쌍의 짝이 지금 돌고 있으면 다리 주기를 이어 간다(서로 프레임 수가 같을 때만 잇고, 다르면 PlayInPhase 가 처음부터 튼다)
    if (!shoot.empty() && PlayerShootPose(player, tick)) {
        StepCharacterAnim(player.anim, shoot, tag);
    } else {
        StepCharacterAnim(player.anim, tag, shoot);
    }
}

std::string_view MobAnimTag(const Mob& mob, const framework::SpriteAnimSet& set) {
    const Body& b = mob.body;
    if (mob.guarded) {
        if (mob.walkSpeed == 0.0f && set.FindClip(kGuardIdle) >= 0) {
            return kGuardIdle;
        }
        if (set.FindClip(kGuard) >= 0) {
            return kGuard;
        }
    }
    if (!b.grounded && set.FindClip(kAir) >= 0) {
        return kAir;
    }
    if (mob.walkSpeed != 0.0f && set.FindClip(kWalk) >= 0) {
        return kWalk;
    }
    return kIdle;
}

bool PlayScriptedAnim(CharacterAnim& anim, std::string_view tag, AnimOverride mode) {
    framework::SpriteAnimator& animator = anim.animator;
    const framework::SpriteAnimSet* set = animator.Set();
    if (set == nullptr) {
        return true;
    }
    const int clip = set->FindClip(tag);
    if (clip < 0) {
        return false;
    }
    framework::AnimPlayOptions options;
    if (mode == AnimOverride::Loop) {
        options.loop = framework::AnimLoop::Loop;
        options.restart = !(anim.scripted == AnimOverride::Loop && animator.Current() == tag);
    } else {
        options.loop = set->clips[static_cast<size_t>(clip)].repeat > 0 ? framework::AnimLoop::Default
                                                                         : framework::AnimLoop::Once;
        options.restart = true;
    }
    animator.Play(tag, options);
    anim.scripted = mode;
    return true;
}

void StepCharacterAnim(CharacterAnim& anim, std::string_view autoTag, std::string_view phaseTag) {
    framework::SpriteAnimator& animator = anim.animator;
    if (anim.scripted != AnimOverride::None && (animator.IsFinished() || animator.Current().empty())) {
        anim.scripted = AnimOverride::None;
    }
    // Play 는 같은 태그가 돌고 있으면 그대로 두므로 틱마다 불러도 된다. 막 바뀐 태그는 이 Step 에서 첫 프레임을 제 길이만큼 시작한다
    if (anim.scripted == AnimOverride::None) {
        if (!phaseTag.empty() && animator.Current() == phaseTag) {
            animator.PlayInPhase(autoTag);
        } else {
            animator.Play(autoTag);
        }
    }
    animator.Step();
}

}  // namespace loomzero
