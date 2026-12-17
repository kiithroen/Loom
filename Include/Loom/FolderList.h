#pragma once

#include "Loom/Api.h"

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// 스크립트·에셋 폴더를 하위 폴더까지 결정적 순서로 나열한다. 게임 런타임(ReadFolderFiles)·loom check·언어 서버가 같은 규칙을 쓰도록 언어 본체에 둔다
namespace loom {

// 폴더 안 파일 하나의 경로. name 은 FolderFile::name 과 같은 상대 경로다
struct FolderEntry {
    std::filesystem::path path;
    std::string name;
};

// 모드 레이어에서 앞선 레이어와 대소문자만 다른 상대 경로가 자동 매칭됐을 때 남기는 경고
struct CaseCollisionWarning {
    std::string canonicalName;  // 앞선 레이어의 원래 상대 경로
    std::string incomingName;   // 뒤 레이어의 대소문자만 다른 상대 경로
    size_t incomingLayer = 0;   // OverlayByName layers 인덱스(0 이 기본 폴더이므로 1-based 모드 번호)
};

// 뒤 레이어 항목이 앞선 레이어 항목을 덮어쓴 기록(정확 일치와 대소문자 자동 매칭 모두)
struct OverlayOverwrite {
    std::string name;   // 덮어써진 앞선 레이어 항목의 상대 경로(결과 목록의 name)
    size_t layer = 0;   // 덮어쓴 항목의 layers 인덱스
};

// UTF-8 문자열에서 ASCII 영문 대문자('A'..'Z')만 소문자로 바꾼다
inline std::string AsciiLowerPath(std::string_view text) {
    std::string out(text);
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return out;
}

// dir 와 그 하위 폴더(점으로 시작하는 폴더 제외)에서 확장자가 ext 인 일반 파일을 상대 경로 오름차순으로 out 에 채운다(내용은 읽지 않는다).
// 런타임·CLI·언어 서버가 같은 파일 집합과 컴파일 순서를 보도록 이 함수 하나를 쓴다. 폴더가 아니거나 순회에 실패하면 false 이고
// 그때 error 에 noun 을 넣은 사유를 적는다. 파일이 없어도 성공이다
LOOM_API bool ListFolderFiles(const std::filesystem::path& dir, std::string_view ext, std::string_view noun, std::vector<FolderEntry>& out,
                     std::string& error);

// 겹친 폴더들의 목록을 하나로 합친다(모드 폴더 겹쳐 읽기). layers 는 아래(기본 폴더)부터 위(마지막 모드)로 쌓은 순서이고, Item 은
// 폴더 기준 상대 경로 name 을 갖는다(FolderEntry, FolderFile). 위 층 항목은 앞선 층에 정확히 같은 name 이 있으면 그것을 덮어쓴다.
// 없으면 앞선 층과 대소문자만 다른 경로를 정규 경로(그 소문자 키로 처음 들어온 name)로 자동 매칭해 덮어쓰고 caseWarnings 에 경고를
// 남긴다. 같은 층 안에서 대소문자만 다른 항목(대소문자 구분 FS)은 서로 덮어쓰지 않고 따로 둔다. overwrites 에는 덮어쓴 기록을
// 층 순서, 층 안에서는 항목 순서로 남긴다. 결과는 name 바이트 오름차순이다
template <class Item>
std::vector<Item> OverlayByName(std::vector<std::vector<Item>> layers,
                                std::vector<CaseCollisionWarning>* caseWarnings = nullptr,
                                std::vector<OverlayOverwrite>* overwrites = nullptr) {
    std::map<std::string, Item> byName;
    std::unordered_map<std::string, std::string> lowerToCanonical;  // 소문자 키 -> 그 키로 처음 들어온 name
    std::unordered_map<std::string, size_t> lastLayer;               // 소문자 키 -> 그 키의 항목을 마지막으로 쓴 층
    std::unordered_set<std::string> exactLows;
    for (size_t layerIdx = 0; layerIdx < layers.size(); layerIdx++) {
        // 이 층에서 정확히 같은 name 으로 덮어쓸 소문자 키를 먼저 모은다. 그 키의 대소문자 변형은 항목 순서상 앞서도
        // 이 층의 다른 파일이므로 자동 매칭하지 않는다
        exactLows.clear();
        for (const Item& item : layers[layerIdx]) {
            if (byName.contains(item.name)) {
                exactLows.insert(AsciiLowerPath(item.name));
            }
        }
        for (Item& item : layers[layerIdx]) {
            const std::string low = AsciiLowerPath(item.name);
            if (auto exact = byName.find(item.name); exact != byName.end()) {
                if (overwrites != nullptr) {
                    overwrites->push_back({item.name, layerIdx});
                }
                exact->second = std::move(item);
                lastLayer[low] = layerIdx;
                continue;
            }
            auto canonical = lowerToCanonical.find(low);
            if (canonical == lowerToCanonical.end()) {
                lowerToCanonical.emplace(low, item.name);
                lastLayer[low] = layerIdx;
                std::string name = item.name;
                byName.emplace(std::move(name), std::move(item));
                continue;
            }
            if (lastLayer[low] == layerIdx || exactLows.contains(low)) {
                // 같은 층의 대소문자 변형은 덮어쓰지 않고 따로 둔다
                std::string name = item.name;
                byName.emplace(std::move(name), std::move(item));
                continue;
            }
            const std::string& canonicalName = canonical->second;
            if (caseWarnings != nullptr) {
                caseWarnings->push_back({canonicalName, item.name, layerIdx});
            }
            if (overwrites != nullptr) {
                overwrites->push_back({canonicalName, layerIdx});
            }
            item.name = canonicalName;
            byName.insert_or_assign(canonicalName, std::move(item));
            lastLayer[low] = layerIdx;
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
