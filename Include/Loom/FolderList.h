#pragma once

#include <filesystem>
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
bool ListFolderFiles(const std::filesystem::path& dir, std::string_view ext, std::string_view noun, std::vector<FolderEntry>& out,
                     std::string& error);

}  // namespace loom
