# FBI HRT WP - a dk2ml plugin. The project name decides the DLL name (R17: pick a name unlikely to clash with other
# mods); the loader's settings folder is named after it too.
cmake_minimum_required(VERSION 3.20)
project(FHB_Ballistics VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# Static CRT: players need no VC++ redistributable. Release is the build for the Workshop (R21).
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Door Kickers 2 is 64-bit; configure with an x64 toolchain")
endif()

file(GLOB _FHB_DK2ML_CANDIDATES LIST_DIRECTORIES true
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../dk2ml-template-for-devs-v*/dk2ml")
list(SORT _FHB_DK2ML_CANDIDATES)
if(_FHB_DK2ML_CANDIDATES)
    list(GET _FHB_DK2ML_CANDIDATES -1 _FHB_DK2ML_DEFAULT_INCLUDE)
else()
    set(_FHB_DK2ML_DEFAULT_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/../../../dk2ml-template-for-devs-v2.0.3/dk2ml")
endif()
set(DK2ML_INCLUDE "${_FHB_DK2ML_DEFAULT_INCLUDE}" CACHE PATH "folder with dk2ml.h and dk2ml.hpp")
if(NOT EXISTS "${DK2ML_INCLUDE}/dk2ml.hpp")
    message(FATAL_ERROR "dk2ml.h/dk2ml.hpp not found in ${DK2ML_INCLUDE}")
endif()

add_library(${PROJECT_NAME} SHARED plugin.cpp)

# The shipped defaults are the single source of truth: they are baked into the DLL, so a missing settings file is
# recreated instead of leaving the plugin doing nothing.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/../defaults/penetration.ini" FHB_DEFAULT_HEX HEX)
string(REGEX REPLACE "([0-9A-Fa-f][0-9A-Fa-f])" ",0x\\1" FHB_DEFAULT_BYTES "${FHB_DEFAULT_HEX}")
string(REGEX REPLACE "^,0x" "0x" FHB_DEFAULT_BYTES "${FHB_DEFAULT_BYTES}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../defaults/penetration.ini")
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/defaults.h.in" "${CMAKE_CURRENT_BINARY_DIR}/defaults_generated.h" @ONLY)

target_include_directories(${PROJECT_NAME} PRIVATE "${DK2ML_INCLUDE}" "${CMAKE_CURRENT_BINARY_DIR}")
target_compile_definitions(${PROJECT_NAME} PRIVATE UNICODE _UNICODE NOMINMAX)
target_link_libraries(${PROJECT_NAME} PRIVATE user32 shell32)
set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME "FHB_Ballistics")
