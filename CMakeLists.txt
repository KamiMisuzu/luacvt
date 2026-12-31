cmake_minimum_required(VERSION 3.16)
project(LuaCvt LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(luacvt
    src/main.cpp
    src/compiler.cpp
    src/lexer.cpp
    src/parser.cpp
    src/ast.cpp
    src/sema.cpp
    src/typeinfer.cpp
    src/ir.cpp
    src/codegen.cpp
)

target_include_directories(luacvt PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/include
)

add_library(lcrt STATIC
    runtime/src/lcrt.c
    runtime/src/lcrt_lib.c
    runtime/src/lcrt_tablib.c
    runtime/src/lcrt_pat.c
    runtime/src/lcrt_pack.c
    runtime/src/lcrt_eval.c
    runtime/src/lcrt_luaapi.c
    runtime/src/lcrt_host.c
    third_party/lua-5.4.7/src/ltablib.c
    third_party/lua-5.4.7/src/lstrlib.c
    third_party/lua-5.4.7/src/lmathlib.c
    third_party/lua-5.4.7/src/lutf8lib.c
    third_party/lua-5.4.7/src/loslib.c
    third_party/lua-5.4.7/src/lbaselib.c
)
target_include_directories(lcrt PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/include
    ${CMAKE_CURRENT_SOURCE_DIR}/runtime/src
)

if (MSVC)
    target_compile_options(luacvt PRIVATE /W4)
    target_compile_options(lcrt PRIVATE /W4)
else()
    target_compile_options(luacvt PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(lcrt PRIVATE -Wall -Wextra -Wpedantic)
endif()
