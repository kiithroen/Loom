#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace game {

// 런을 넘어 남는 메타 진행(영혼 조각과 해금한 id). World 가 들고, 런이 끝나면 조각을 더하고 제단에서 해금하면 바꾼다.
// 저장 파일은 `키=값` 줄 모음이다: version=1, shards=<0 이상 정수>, unlock=<id>(해금한 순서대로 한 줄씩)
struct MetaProgress {
    int shards = 0;
    std::vector<std::string> unlocked;

    bool HasUnlocked(std::string_view id) const;
};

// 저장 파일 내용을 읽는다. 모르는 키, 정수가 아닌 shards, 빈 id 와 중복된 unlock 줄은 건너뛰고 shards 는 0 이상으로 자른다
MetaProgress ParseMetaProgress(std::string_view text);

// ParseMetaProgress 가 그대로 되읽는 저장 파일 내용을 만든다
std::string SerializeMetaProgress(const MetaProgress& progress);

}  // namespace game
