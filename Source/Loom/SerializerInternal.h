#pragma once

#include <optional>
#include <string>

#include "Loom/Proto.h"

// Serializer.cpp 와 SerializerValidate.cpp 가 같이 쓰는 내부 선언이다
namespace loom::detail {

// 읽은 모듈의 번호·참조가 서로 맞는지, 멈출 수 없는 자리의 함수가 멈추거나 go 하지 않는지 본다. 맞으면 nullopt, 틀리면 그 이유.
// DeserializeModule 이 읽기를 마친 뒤 문자열을 인터닝하기 전에 부른다
std::optional<std::string> ValidateModule(const Module& m);

}  // namespace loom::detail
