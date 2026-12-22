cmake_minimum_required(VERSION 3.28)
project(SkidLang VERSION 0.0.3 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE Release)
endif()

option(SKID_COVERAGE "Count executed lines for gcov" OFF)

configure_file(src/SkidLang/build.hpp.in generated/build.hpp @ONLY)

file(GLOB_RECURSE skid_sources CONFIGURE_DEPENDS src/SkidLang/*.cpp)
file(GLOB_RECURSE skid_embedded CONFIGURE_DEPENDS library/*.skid templates/*)

set(embedded_source ${CMAKE_CURRENT_BINARY_DIR}/generated/Embedded.cpp)
add_custom_command(
	OUTPUT ${embedded_source}
	COMMAND ${CMAKE_COMMAND} -DOUTPUT=${embedded_source} "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}"
		-P ${CMAKE_CURRENT_SOURCE_DIR}/scripts/EmbedFiles.cmake
	DEPENDS ${skid_embedded} scripts/EmbedFiles.cmake
	VERBATIM)

add_executable(skid ${skid_sources} ${embedded_source})
target_include_directories(skid PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/generated src/SkidLang)
target_include_directories(skid SYSTEM PRIVATE third_party/tomlplusplus/include)
target_compile_definitions(skid PRIVATE TOML_EXCEPTIONS=0 TOML_ENABLE_FORMATTERS=0)

if(MSVC)
	target_compile_options(skid PRIVATE /W4 /utf-8)
else()
	target_compile_options(skid PRIVATE -Wall -Wextra)
endif()

if(SKID_COVERAGE)
	target_compile_options(skid PRIVATE --coverage)
	target_link_options(skid PRIVATE --coverage)
endif()

if(MINGW)
	target_link_options(skid PRIVATE -static -s)
endif()

install(TARGETS skid RUNTIME DESTINATION bin)
