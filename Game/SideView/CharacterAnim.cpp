#include "CharacterAnim.h"

#include <array>
#include <span>

#include "Room.h"
#include "World.h"

namespace sideview {

namespace {

constexpr std::string_view kIdle = "idle";
constexpr std::string_view kRun = "run";
constexpr std::string_view kJump = "jump";
constexpr std::string_view kFall = "fall";
constexpr std::string_view kWall = "wall";
constexpr std::string_view kDash = "dash";
constexpr std::string_view kSlide = "slide";
constexpr std::string_view kHurt = "hurt";
constexpr std::string_view kGuard = "guard";
constexpr std::string_view kAir = "air";
constexpr std::string_view kWalk = "walk";

// PlayerAnimTag 가 고를 수 있는 태그 전부
constexpr std::array<std::string_view, 8> kPlayerTags{kIdle, kRun, kJump, kFall, kWall, kDash, kSlide, kHurt};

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
        names.push_back(glyph.script);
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
        for (const std::string_view tag : player ? std::span<const std::string_view>(kPlayerTags)
                                                 : std::span<const std::string_view>(&kIdle, 1)) {
            if (set->FindClip(tag) < 0) {
                error = fileName + ": 태그 " + std::string(tag) + " 가 없다";
                return false;
            }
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
    if (p.sliding) {
        return kSlide;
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

std::string_view MobAnimTag(const Mob& mob, const framework::SpriteAnimSet& set) {
    const Body& b = mob.body;
    if (mob.guarded && set.FindClip(kGuard) >= 0) {
        return kGuard;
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

void StepCharacterAnim(CharacterAnim& anim, std::string_view autoTag) {
    framework::SpriteAnimator& animator = anim.animator;
    if (anim.scripted != AnimOverride::None && (animator.IsFinished() || animator.Current().empty())) {
        anim.scripted = AnimOverride::None;
    }
    // Play 는 같은 태그가 돌고 있으면 그대로 두므로 틱마다 불러도 된다. 막 바뀐 태그는 이 Step 에서 첫 프레임을 제 길이만큼 시작한다
    if (anim.scripted == AnimOverride::None) {
        animator.Play(autoTag);
    }
    animator.Step();
}

}  // namespace sideview
