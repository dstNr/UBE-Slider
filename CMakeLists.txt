cmake_minimum_required(VERSION 3.21)
project(UBEComp VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# nifly: NIF read/write, GPL-3 (the reason this project is GPL-3). Its own tests stay out.
add_subdirectory(extern/nifly EXCLUDE_FROM_ALL)
find_package(nanoflann CONFIG REQUIRED)
find_package(tinyxml2 CONFIG REQUIRED)

add_library(ubeconv STATIC
    core/ubeconv.h
    core/Formats.cpp
    core/Interp.cpp
    core/Mesh.cpp
    core/Convert.cpp
    core/Compare.cpp
)
target_include_directories(ubeconv PUBLIC core)
target_link_libraries(ubeconv PUBLIC nifly PRIVATE nanoflann::nanoflann tinyxml2::tinyxml2)

enable_testing()
add_executable(ubeconv-tests
    tests/check.h
    tests/main.cpp
    tests/test_formats.cpp
    tests/test_interp.cpp
    tests/test_mesh.cpp
    tests/test_convert.cpp
)
target_link_libraries(ubeconv-tests PRIVATE ubeconv)
add_test(NAME ubeconv-tests COMMAND ubeconv-tests)

add_executable(ubeconv-cli cli/main.cpp)
target_link_libraries(ubeconv-cli PRIVATE ubeconv)
if (MSVC)
    target_compile_options(ubeconv-cli PRIVATE /permissive- /Zc:preprocessor /utf-8)
    target_link_options(ubeconv-cli PRIVATE /PDBALTPATH:%_PDB%)
endif()

if (MSVC)
    foreach(t ubeconv ubeconv-tests)
        target_compile_options(${t} PRIVATE /permissive- /Zc:preprocessor /utf-8)
    endforeach()
    # Privacy: keep the build path (which contains the user folder) out of every binary.
    target_link_options(ubeconv-tests PRIVATE /PDBALTPATH:%_PDB%)
endif()
