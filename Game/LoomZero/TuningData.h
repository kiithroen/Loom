// LoomZero 튜닝 데이터(Data/tuning.json)의 필드 표, 읽기·쓰기. raylib 을 쓰지 않는다
#pragma once

#include <filesystem>
#include <span>
#include <string>
#include <string_view>

#include "Loom/RuntimeTools.h"
#include "Tuning.h"

namespace loomzero {

// 튜닝 데이터 폴더(Data/) 안의 파일 이름
inline constexpr std::string_view kTuningFile = "tuning.json";

enum class TuningKind { Float, Int, Bool };

// Tuning 필드 하나. kind 에 맞는 멤버 포인터 하나만 채운다. min 은 Float·Int 필드의 최솟값(읽기 검사와 패널 하한)이고,
// dragSpeed 는 패널 드래그 폭이다. 이름은 JSON 키이자 패널 이름이다
struct TuningField {
    const char* name;
    TuningKind kind;
    float Tuning::* floatMember;
    int Tuning::* intMember;
    bool Tuning::* boolMember;
    double min;
    float dragSpeed;
};

// JSON 최상위 객체의 묶음 하나. 이름은 JSON 키이자 패널 머리말이다
struct TuningGroup {
    const char* name;
    std::span<const TuningField> fields;
};

// 묶음·필드 표. 로더·FormatTuning·디버그 패널이 모두 이 표를 쓰고, 표 순서가 JSON 출력 순서다
std::span<const TuningGroup> TuningGroups();

// 두 튜닝의 그 필드 값이 같은지
bool TuningFieldEqual(const TuningField& field, const Tuning& a, const Tuning& b);
// 그 필드 값을 JSON 값 표기로 적는다(FormatTuning 과 같은 표기)
std::string FormatTuningValue(const TuningField& field, const Tuning& tuning);

// tuning.json 문서를 읽는다. 표의 묶음·필드가 모두 정확히 한 번씩 있어야 하고(모르는 이름은 실패), Int 필드는 정수 리터럴만,
// Float 필드는 숫자(정수 리터럴 포함), Bool 필드는 true·false 만 받으며 최솟값보다 작으면 실패한다.
// 실패하면 error 에 "dash.dashTicks: 까닭" 처럼 자리를 붙인 까닭을 넣고 out 을 건드리지 않는다
bool ParseTuning(std::string_view json, Tuning& out, std::string& error);

// 표 순서로 tuning.json 문서를 적는다. 두 칸 들여쓰기, 필드 한 줄씩, LF 줄바꿈, 끝 줄바꿈. Float 는 다시 읽어 같은 float 가 되는
// 가장 짧은 표기이고 소수점·지수가 없으면 ".0" 을 붙인다. ParseTuning 으로 다시 읽으면 모든 필드가 같은 값이다
std::string FormatTuning(const Tuning& tuning);

// dataDir 의 tuning.json 을 read 로 읽는다. 성공하면 튜닝 저장소(MutableTuning)와 LoadedTuning 을 둘 다 바꾸고, 실패하면(파일이
// 없거나 ParseTuning 실패) 둘 다 그대로 두고 error 에 "tuning.json: 까닭" 을 넣는다
bool LoadTuning(const std::filesystem::path& dataDir, std::string& error, loom::FolderReader read = loom::ReadFolderFiles);

// 마지막으로 LoadTuning 이 읽은 값(파일 값). 읽기 전에는 모든 필드가 0 이다
const Tuning& LoadedTuning();

}  // namespace loomzero
