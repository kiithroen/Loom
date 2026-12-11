#pragma once

#include "Loom/Api.h"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "Loom/Proto.h"
#include "Loom/Value.h"

namespace loom {

struct DeserializeResult {
    std::unique_ptr<Module> module;
    std::string error;
    bool Ok() const { return module != nullptr; }
};

// 컴파일된 Module 과 그 안의 문자열 상수들을 리틀 엔디안 바이트코드로 직렬화한다
LOOM_API std::vector<uint8_t> SerializeModule(const Module& module, const StringPool& strings);

// 바이트코드에서 Module 을 복원하고, 문자열 상수들은 strings 에 Intern 한다.
// 손상되었거나 버전이 다르면 nullptr 과 오류 메시지를 돌려준다
LOOM_API DeserializeResult DeserializeModule(std::span<const uint8_t> bytes, StringPool& strings);

// 바이트코드를 C++ 헤더 문자열(constexpr uint8_t 배열 + 크기 상수)로 내보낸다
LOOM_API std::string EmitBytecodeHeader(std::span<const uint8_t> bytes, std::string_view symbolName,
                               std::string_view namespaceName = {});

}  // namespace loom
