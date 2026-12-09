// 데스크톱 개발 빌드의 에셋 핫 리로드 판단. raylib 을 쓰지 않는다
#pragma once

#include <filesystem>
#include <utility>
#include <vector>

#include "Framework/Input.h"
#include "Loom/RuntimeTools.h"

namespace framework {

#if defined(LOOM_DEV) && !defined(__ANDROID__) && !defined(__EMSCRIPTEN__)

// 틱마다 Update 를 부르면 Button::Reload 를 눌렀거나(키는 게임 바인딩 표가 정한다), pollTicks 틱마다 살핀 폴더의 파일이 바뀌었을 때
// true 를 돌려준다. 무엇을 다시 읽고 실패하면 무엇을 남길지는 게임이 정한다. 웹·안드로이드 판은 에셋이 묶여 있어 늘 false 다(아래)
class HotReload {
public:
    explicit HotReload(int pollTicks = 30) : pollTicks_(pollTicks > 0 ? pollTicks : 1) {}

    // 살필 폴더를 정하고 지금 상태를 기준으로 잡는다
    void Watch(std::vector<std::filesystem::path> dirs) { watcher_.Watch(std::move(dirs)); }

    bool Update(const InputState& input) {
        bool reload = input.IsPressed(Button::Reload);
        if (++ticks_ >= pollTicks_) {
            ticks_ = 0;
            // 폴링은 Reload 누름과 관계없이 기준을 새로 잡도록 늘 부른다
            reload = watcher_.Poll() || reload;
        }
        return reload;
    }

private:
    int pollTicks_;
    int ticks_ = 0;
    loom::SourceWatcher watcher_;
};

#else

class HotReload {
public:
    explicit HotReload(int pollTicks = 30) { (void)pollTicks; }
    void Watch(std::vector<std::filesystem::path> dirs) { (void)dirs; }
    bool Update(const InputState& input) {
        (void)input;
        return false;
    }
};

#endif

}  // namespace framework
