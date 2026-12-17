#pragma once

#include "Loom/Api.h"

#include <filesystem>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// 스크립트·에셋 폴더를 하위 폴더까지 결정적 순서로 나열하고, 모드 폴더를 겹쳐 읽는 규칙(모드 순서, 대소문자 검사, 합치기)을 둔다.
// 게임 런타임(ReadFolderFiles)·loom check·언어 서버·게임 데이터가 같은 규칙을 쓰도록 언어 본체에 둔다
namespace loom {

// 폴더 안 파일 하나의 경로. name 은 FolderFile::name 과 같은 상대 경로다
struct FolderEntry {
    std::filesystem::path path;
    std::string name;
};

// dir 와 그 하위 폴더(점으로 시작하는 폴더 제외)에서 확장자가 ext 인 일반 파일을 상대 경로 오름차순으로 out 에 채운다(내용은 읽지 않는다).
// 런타임·CLI·언어 서버가 같은 파일 집합과 컴파일 순서를 보도록 이 함수 하나를 쓴다. 폴더가 아니거나 순회에 실패하면 false 이고
// 그때 error 에 noun 을 넣은 사유를 적는다. 파일이 없어도 성공이다
LOOM_API bool ListFolderFiles(const std::filesystem::path& dir, std::string_view ext, std::string_view noun, std::vector<FolderEntry>& out,
                     std::string& error);

// assetRoot/Mods/<모드>/<sub> 폴더들을 모드 폴더 이름(UTF-8 바이트) 오름차순으로 돌려준다. 이 순서로 기본 폴더 위에 얹는다.
// 점으로 시작하는 폴더와 sub 가 없는 모드는 건너뛴다. Mods 가 없으면 빈 목록이다
LOOM_API std::vector<std::filesystem::path> ListModDirs(const std::filesystem::path& assetRoot, std::string_view sub);

// 겹쳐 읽기 오류 하나. 모드 층의 파일 하나를 가리킨다
struct ModOverlayIssue {
    std::string file;     // 오류가 난 이 층 파일의 상대 경로
    std::string message;  // 사유(앞선 층의 경로를 함께 보인다)
};

// 층(0 번 기본, 1 번부터 모드)마다 겹쳐 읽기 오류를 모은다. layers[i] 는 i 번 층 파일들의 상대 경로('/' 구분)다. 모드 층을 앞에서부터
// 검사하고, 오류가 난 층은 뒤 층을 검사할 때 없는 것으로 본다. 앞선 층과 대소문자만 다른 경로는 오류다(정확히 같은 경로는 바꾸기라
// 오류가 아니다). 같은 층 안에서 대소문자만 다른 파일은 따로 두고 오류로 보지 않는다. 결과는 layers 와 같은 길이이고 0 번은 비어 있다
LOOM_API std::vector<std::vector<ModOverlayIssue>> CheckModOverlay(std::span<const std::vector<std::string>> layers);
// issues 의 message 를 줄마다 잇는다
LOOM_API std::string JoinModOverlayIssues(std::span<const ModOverlayIssue> issues);

// 뒤 층 항목이 앞선 층 항목을 바꾼 기록
struct OverlayOverwrite {
    std::string name;   // 바뀐 항목의 상대 경로
    size_t layer = 0;   // 바꾼 항목의 layers 인덱스
};

// 겹친 폴더들의 목록을 하나로 합친다(모드 폴더 겹쳐 읽기). layers 는 아래(기본 폴더)부터 위(마지막 모드)로 쌓은 순서이고, Item 은
// 폴더 기준 상대 경로 name 을 갖는다(FolderEntry, FolderFile). 앞선 층에 정확히 같은 name 이 있으면 위 층 항목으로 바꾸고 없으면 더한다
// (대소문자만 다른 name 은 다른 항목이다. 층끼리의 대소문자 오류는 CheckModOverlay 가 먼저 본다). overwrites 에는 바꾼 기록을 층 순서,
// 층 안에서는 항목 순서로 남긴다. 결과는 name 바이트 오름차순이다
template <class Item>
std::vector<Item> OverlayByName(std::vector<std::vector<Item>> layers, std::vector<OverlayOverwrite>* overwrites = nullptr) {
    std::map<std::string, Item> byName;
    for (size_t layerIdx = 0; layerIdx < layers.size(); layerIdx++) {
        for (Item& item : layers[layerIdx]) {
            if (auto exact = byName.find(item.name); exact != byName.end()) {
                if (overwrites != nullptr) {
                    overwrites->push_back({item.name, layerIdx});
                }
                exact->second = std::move(item);
                continue;
            }
            std::string name = item.name;
            byName.emplace(std::move(name), std::move(item));
        }
    }
    std::vector<Item> out;
    out.reserve(byName.size());
    for (auto& [name, item] : byName) {
        out.push_back(std::move(item));
    }
    return out;
}

}  // namespace loom
