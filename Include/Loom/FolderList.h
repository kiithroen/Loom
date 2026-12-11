#pragma once

#include "Loom/Api.h"

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

// 스크립트·에셋 폴더를 하위 폴더까지 결정적 순서로 나열한다. 게임 런타임(ReadFolderFiles)·loom check·언어 서버가 같은 규칙을 쓰도록 언어 본체에 둔다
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

// 겹친 폴더들의 목록을 하나로 합친다(모드 폴더 겹쳐 읽기). layers 는 아래(기본 폴더)부터 위(마지막 모드)로 쌓은 순서이고, Item 은
// 폴더 기준 상대 경로 name 을 갖는다(FolderEntry, FolderFile). 같은 name 은 위 층 것이 이기고, 결과는 name 바이트 오름차순이라
// 폴더 하나를 나열한 순서와 같다. name 은 바이트로 견주므로 대소문자가 다르면 다른 파일이다
template <class Item>
std::vector<Item> OverlayByName(std::vector<std::vector<Item>> layers) {
    std::map<std::string, Item> byName;
    for (std::vector<Item>& layer : layers) {
        for (Item& item : layer) {
            std::string name = item.name;
            byName.insert_or_assign(std::move(name), std::move(item));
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
