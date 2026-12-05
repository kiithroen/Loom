#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace framework {

// 플랫폼별 저장 폴더에 작은 저장 파일(설정·진행)을 이름으로 읽고 쓴다. RunApp 이 첫 프레임 전에 InitStorage 를 부르고,
// IsStorageReady 가 true 가 된 뒤에 onInit 을 부른다.
// 저장 위치: Windows 는 %APPDATA%\<storageId>, 그 밖의 데스크톱은 $XDG_DATA_HOME(없으면 ~/.local/share)/<storageId>,
// 웹은 IndexedDB 와 동기화하는 메모리 FS 폴더 /<storageId>, 안드로이드는 앱 내부 저장소(internalDataPath)
void InitStorage(const std::string& storageId);

// 저장 파일을 불러오는 중이 아니면 true 다. 웹은 IndexedDB 에서 불러오기를 마칠 때까지 false 다
bool IsStorageReady();

// 저장 위치를 정한 플랫폼이면 true 다
bool IsStorageAvailable();

// name 은 경로 구분자가 없는 파일 이름이다. 파일이 없거나 읽지 못하면 nullopt
std::optional<std::string> ReadSaveFile(std::string_view name);

// 임시 파일에 다 쓴 뒤 이름을 바꿔 덮어쓴다(쓰다 끊겨도 옛 파일이 남는다). 웹은 쓴 뒤 IndexedDB 반영을 요청한다
bool WriteSaveFile(std::string_view name, std::string_view bytes);

}  // namespace framework
