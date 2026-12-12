cmake_minimum_required(VERSION 3.5)

set(CMAKE_TOOLCHAIN_FILE "${CMAKE_SOURCE_DIR}/sys/cmake/toolchain.cmake")
project(smo-lunakit VERSION 1.0 LANGUAGES ASM C CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(config/config.cmake)

file(GLOB_RECURSE SOURCES_ASM ${PROJECT_SOURCE_DIR}/src/*.S)
file(GLOB_RECURSE SOURCES_C ${PROJECT_SOURCE_DIR}/src/*.c)
file(GLOB_RECURSE SOURCES_CXX ${PROJECT_SOURCE_DIR}/src/*.cpp)
set(SOURCES ${SOURCES_ASM} ${SOURCES_C} ${SOURCES_CXX})
add_executable(${PROJECT_NAME} ${SOURCES})
option(LUNAKIT_TAS_DETERMINISM "Write TAS comparison traces to SD" OFF)
if(LUNAKIT_TAS_DETERMINISM)
    target_compile_definitions(${PROJECT_NAME} PRIVATE LUNAKIT_TAS_DETERMINISM=1)
endif()

include_directories(lib/vendor)
include_directories(lib/vendor/agl)
include_directories(lib/vendor/al)
include_directories(lib/vendor/game)
include_directories(lib/vendor/sead)

include_directories(lib/OdysseyHeaders)
add_subdirectory(lib/OdysseyHeaders)
target_link_libraries(${PROJECT_NAME} PRIVATE OdysseyHeaders)

include_directories(src)

include(sys/cmake/module.cmake)

# Apply the version-candidate fix to a build-local copy, leaving sys/ pristine.
option(LUNAKIT_SAIL_SKIP_RETRIES "Skip redundant sail version probes and their diagnostics" ON)
if(USE_SAIL AND LUNAKIT_SAIL_SKIP_RETRIES)
    set(sail_source src/hk/sail/detail.cpp)
    set(sail_patch "${PROJECT_SOURCE_DIR}/tools/patches/hakkun-sail-candidates.patch")
    set(sail_work "${PROJECT_BINARY_DIR}/sail-patched")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${sail_patch}")
    configure_file("sys/hakkun/${sail_source}" "${sail_work}/hakkun/${sail_source}" COPYONLY)
    execute_process(COMMAND git apply --no-index "${sail_patch}"
                    WORKING_DIRECTORY "${sail_work}" RESULT_VARIABLE patch_result)
    get_target_property(hakkun_sources LibHakkun SOURCES)
    if(NOT patch_result EQUAL 0 OR NOT sail_source IN_LIST hakkun_sources)
        message(FATAL_ERROR "Check the sail candidate patch against the Hakkun revision in sys/")
    endif()
    list(REMOVE_ITEM hakkun_sources "${sail_source}")
    set_property(TARGET LibHakkun PROPERTY SOURCES ${hakkun_sources} "${sail_work}/hakkun/${sail_source}")
endif()

include(sys/cmake/deploy.cmake)
include(sys/cmake/sail.cmake)
usesail(${PROJECT_NAME})

execute_process(
  COMMAND git describe --tags --abbrev=0
  WORKING_DIRECTORY ${CMAKE_CURRENT_LIST_DIR}
  OUTPUT_VARIABLE GIT_VER
  OUTPUT_STRIP_TRAILING_WHITESPACE
)
target_compile_definitions(${PROJECT_NAME} PRIVATE DEBUGLOG=${DEBUGLOG})
add_compile_definitions(GIT_VER="${GIT_VER}")
add_compile_definitions(SWITCH=1)

target_compile_definitions(${PROJECT_NAME} PRIVATE IMGUI_USER_CONFIG="${CMAKE_CURRENT_SOURCE_DIR}/include/imconfig.h")

option(LUNAKIT_PROFILE "Report hook ticks every 120 draws" OFF)
target_compile_options(${PROJECT_NAME} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-includeFrameProfile.h>")
if(LUNAKIT_PROFILE)
    target_compile_definitions(${PROJECT_NAME} PRIVATE LUNAKIT_PROFILE=1)
endif()
