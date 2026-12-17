#pragma once

#include "Loom/Api.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "Loom/FolderList.h"
#include "Loom/Host.h"
#include "Loom/Scheduler.h"

// 게임마다 되풀이하지 않도록 2계층 헤드리스 런타임에 둔 도구: 추적 로그, 정렬된 폴더 읽기, 호스트 매니페스트 덤프, 핫 리로드 감지
namespace loom {

// TraceHooks 로 받은 상태 전환·이벤트·시그널을 한 줄씩 적어 최근 capacity 줄만 남긴다(디버그 HUD·인스펙터 표시용)
class LOOM_API TraceRecorder {
public:
    explicit TraceRecorder(size_t capacity = 8) : capacity_(capacity > 0 ? capacity : 1) {}

    // 이 기록기에 줄을 쌓는 훅. 훅을 건 스케줄러보다 기록기가 오래 살아야 한다
    TraceHooks Hooks();
    void Push(std::string line);
    void Clear() { lines_.clear(); }
    // 오래된 줄이 앞에 온다
    const std::vector<std::string>& Lines() const { return lines_; }

private:
    size_t capacity_;
    std::vector<std::string> lines_;
};

// 트랙이 멈춘 까닭을 짧게 적는다: wait 면 "남은 틱t", 호스트 대기면 호스트 함수 이름, 시그널 대기면 "sig:이름". 그 밖에는 빈 문자열
LOOM_API std::string DescribeTrackWait(const TrackSnapshot& snapshot);

// 런타임 오류를 로그에 남길 여러 줄로 적는다. 첫 줄은 FormatDiagnostic("파일:줄:칸: 메시지"), 그 아래는 호출 스택(맨 위부터,
// 깊으면 맨 위와 맨 아래 몇 단만 남기고 가운데를 줄인다)과 난 곳(스크립트 인스턴스와 상태)을 두 칸 들여 적는다. 끝에 줄바꿈은 없다
LOOM_API std::string FormatRuntimeError(const Diagnostic& d);

// 폴더에서 읽은 파일 하나. name 은 읽은 폴더 기준 상대 경로(구분자 '/', 확장자 포함, 바로 아래 파일이면 파일 이름), text 는 바이트 그대로의 내용이다
struct FolderFile {
    std::string name;
    std::string text;
};

// dir 와 그 하위 폴더에서 확장자가 ext(".loom" 처럼 점 포함)인 일반 파일을 상대 경로(FolderFile::name) 오름차순으로 모두 읽어 out 을 채운다.
// 디렉터리 순회 순서에 기대지 않으므로 결과 순서가 결정적이다. 이름이 점으로 시작하는 하위 폴더는 건너뛴다. 폴더가 없거나 순회·읽기에 실패하거나 파일이 하나도 없으면
// error 에 noun(예: "스크립트")을 넣은 사유를 적고 false 를 돌려준다. 실패하면 out 은 건드리지 않는다
LOOM_API bool ReadFolderFiles(const std::filesystem::path& dir, std::string_view ext, std::string_view noun,
                     std::vector<FolderFile>& out, std::string& error);

// ReadFolderFiles 와 같은 계약(하위 폴더 포함, 상대 경로 순서, 실패하면 out 을 건드리지 않음)으로 폴더 하나를 읽는 함수.
// 플랫폼마다 에셋을 읽는 방법이 달라 폴더를 읽는 로드 함수가 받는다(안드로이드 APK 에셋: framework::ReadAssetFolder)
using FolderReader = bool (*)(const std::filesystem::path& dir, std::string_view ext, std::string_view noun,
                              std::vector<FolderFile>& out, std::string& error);

// 명령줄에서 `--dump-host <경로>` 를 찾아 경로를 돌려준다. 빌드가 이 경로로 host_manifest.json 을 갱신한다
LOOM_API std::optional<std::filesystem::path> FindDumpHostArg(int argc, char** argv);

// 호스트 매니페스트 JSON(Host::ExportManifestJson)을 파일로 쓴다. tickRate 는 호스트가 스크립트를 컴파일할 때 주는 틱 레이트다.
// 함수·enum 을 등록한 C++ 파일은 매니페스트 폴더 기준 상대 경로로 적는다. 있는 파일과 줄바꿈만 다르면 파일을 건드리지 않는다.
// 실패하면 error 에 사유를 적고 false 를 돌려준다
LOOM_API bool WriteHostManifest(const Host& host, const std::filesystem::path& path, std::string& error,
                                int tickRate = kDefaultTickRate);

// --dump-host 처리: WriteHostManifest 로 쓰고 실패하면 사유를 stderr 에 찍는다. main 이 그대로 돌려줄 종료 코드(성공 0, 실패 1)다
LOOM_API int DumpHostManifest(const Host& host, const std::filesystem::path& path, int tickRate = kDefaultTickRate);

// 디렉터리들의 파일 목록과 파일마다 크기·수정 시각을 잡아 두고 바뀌었는지 본다(개발용 핫 리로드 감지).
// 하위 디렉터리까지 본다. 없는 디렉터리는 빈 디렉터리로 본다
class LOOM_API SourceWatcher {
public:
    // 볼 디렉터리를 정하고 지금 상태를 기준으로 잡는다
    void Watch(std::vector<std::filesystem::path> dirs);
    // 기준을 잡은 뒤로 파일이 생기거나 지워지거나 크기·수정 시각이 바뀌었으면 true 를 돌려주고 지금 상태를 새 기준으로 잡는다
    bool Poll();

private:
    struct FileStamp {
        std::string path;
        uintmax_t size = 0;
        int64_t writeTime = 0;
        bool operator==(const FileStamp&) const = default;
    };
    // 디렉터리 순회 순서에 기대지 않도록 경로 순으로 정렬해 돌려준다
    static std::vector<FileStamp> Scan(const std::vector<std::filesystem::path>& dirs);

    std::vector<std::filesystem::path> dirs_;
    std::vector<FileStamp> stamps_;
};

}  // namespace loom
