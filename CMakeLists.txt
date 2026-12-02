cmake_minimum_required(VERSION 3.25)
project(Loom LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(MSVC)
    # 소스와 문자열이 UTF-8 이다(한국어 오류 메시지)
    add_compile_options(/utf-8 /W4 /permissive-)
endif()

# 언어 본체. CLI·테스트·게임이 모두 이것을 링크한다
add_library(loom_core STATIC
    Source/Loom/Token.cpp
    Source/Loom/Lexer.cpp
    Source/Loom/Ast.cpp
    Source/Loom/Parser.cpp
    Source/Loom/Value.cpp
    Source/Loom/Opcode.cpp
    Source/Loom/Compiler.cpp
    Source/Loom/Disassembler.cpp
    Source/Loom/Operations.cpp
    Source/Loom/Vm.cpp
    Source/Loom/Scheduler.cpp
    Source/Loom/Host.cpp
    Source/Loom/StdLib.cpp
    Source/Loom/Debug.cpp
)
target_include_directories(loom_core PUBLIC Source)

# loom.exe — 단계마다 하위 명령이 는다(tokens, ast, dis, run)
add_executable(loom_cli Source/Cli/Main.cpp)
target_link_libraries(loom_cli PRIVATE loom_core)
set_target_properties(loom_cli PROPERTIES OUTPUT_NAME loom)

# 골든 테스트 러너
add_executable(loom_tests Tests/Runner.cpp)
target_link_libraries(loom_tests PRIVATE loom_core)
target_compile_definitions(loom_tests PRIVATE LOOM_TESTS_DIR="${CMAKE_SOURCE_DIR}/Tests")

enable_testing()
add_test(NAME golden COMMAND loom_tests)
