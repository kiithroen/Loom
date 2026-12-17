#pragma once

#include "Loom/Api.h"

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <unordered_map>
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
    size_t incomingLayer = 0;   // 1-based 모드 레이어 번호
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
// 폴더 기준 상대 경로 name 을 갖는다(FolderEntry, FolderFile). 같은 name 은 위 층 것이 이기고, 앞선 층과 대소문자만 다른 경로도
// 앞선 층의 정규 경로로 자동 매칭해 덮어쓰며 caseWarnings 에 경고를 남긴다. 결과는 정규 name 바이트 오름차순이다
template <class Item>
std::vector<Item> OverlayByName(std::vector<std::vector<Item>> layers,
                                std::vector<CaseCollisionWarning>* caseWarnings = nullptr) {
    std::map<std::string, Item> byName;
    std::unordered_map<std::string, std::string> lowerToCanonical;
    std::unordered_map<std::string, size_t> canonicalLayer;
    for (size_t layerIdx = 0; layerIdx < layers.size(); layerIdx++) {
        for (Item& item : layers[layerIdx]) {
            const std::string low = AsciiLowerPath(item.name);
            auto it = lowerToCanonical.find(low);
            if (it != lowerToCanonical.end()) {
                const std::string& canonical = it->second;
                if (canonical == item.name) {
                    byName.insert_or_assign(canonical, std::move(item));
                    canonicalLayer[low] = layerIdx;
                } else if (canonicalLayer[low] < layerIdx) {
                    if (caseWarnings != nullptr) {
                        caseWarnings->push_back({canonical, item.name, layerIdx});
                    }
                    item.name = canonical;
                    byName.insert_or_assign(canonical, std::move(item));
                    canonicalLayer[low] = layerIdx;
                } else {
                    // 같은 레이어 안에 대소문자만 다른 두 파일이 있으면(대소문자 구분 FS) 덮어쓰지 않고 유지한다
                    std::string name = item.name;
                    byName.insert_or_assign(std::move(name), std::move(item));
                }
            } else {
                std::string name = item.name;
                lowerToCanonical.emplace(low, name);
                canonicalLayer.emplace(low, layerIdx);
                byName.insert_or_assign(std::move(name), std::move(item));
            }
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
