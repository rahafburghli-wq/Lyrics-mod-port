cmake_minimum_required(VERSION 3.22)
project(show_the_lyrics_levipack LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(PRELOADER_ANDROID_ROOT
    "${CMAKE_CURRENT_LIST_DIR}/vendor/preloader-android"
    CACHE PATH "Path to the Preloader Android SDK checkout")

if(NOT EXISTS "${PRELOADER_ANDROID_ROOT}/include/pl/Config.hpp")
    message(FATAL_ERROR
        "PRELOADER_ANDROID_ROOT must point to a preloader-android checkout. "
        "Missing: ${PRELOADER_ANDROID_ROOT}/include/pl/Config.hpp")
endif()

include(FetchContent)
set(LYRICS_DEPS)

if(NOT TARGET nlohmann_json::nlohmann_json)
    FetchContent_Declare(nlohmann_json
        GIT_REPOSITORY https://github.com/nlohmann/json.git
        GIT_TAG v3.11.3)
    list(APPEND LYRICS_DEPS nlohmann_json)
endif()

if(NOT TARGET Boost::pfr)
    FetchContent_Declare(boost_pfr
        GIT_REPOSITORY https://github.com/boostorg/pfr.git
        GIT_TAG boost-1.88.0)
    list(APPEND LYRICS_DEPS boost_pfr)
endif()

if(NOT TARGET magic_enum::magic_enum)
    FetchContent_Declare(magic_enum
        GIT_REPOSITORY https://github.com/Neargye/magic_enum.git
        GIT_TAG v0.9.7)
    list(APPEND LYRICS_DEPS magic_enum)
endif()

if(NOT TARGET fmt::fmt)
    FetchContent_Declare(fmt
        GIT_REPOSITORY https://github.com/fmtlib/fmt.git
        GIT_TAG 11.2.0)
    set(FMT_DOC OFF CACHE BOOL "Disable fmt docs" FORCE)
    set(FMT_TEST OFF CACHE BOOL "Disable fmt tests" FORCE)
    set(FMT_INSTALL OFF CACHE BOOL "Disable fmt install rules" FORCE)
    list(APPEND LYRICS_DEPS fmt)
endif()

if(LYRICS_DEPS)
    FetchContent_MakeAvailable(${LYRICS_DEPS})
endif()

function(configure_lyrics_target target_name)
    target_include_directories(${target_name} PRIVATE
        "${CMAKE_CURRENT_LIST_DIR}/src"
        "${PRELOADER_ANDROID_ROOT}/include")
    target_link_libraries(${target_name} PRIVATE
        nlohmann_json::nlohmann_json
        Boost::pfr
        magic_enum::magic_enum
        fmt::fmt)
    target_compile_options(${target_name} PRIVATE
        $<$<COMPILE_LANG_AND_ID:CXX,Clang,GNU>:-Wall -Wextra -Wpedantic>)
endfunction()

if(NOT ANDROID)
    add_executable(lyrics_config_gen src/GenerateConfig.cpp)
    configure_lyrics_target(lyrics_config_gen)
    target_compile_definitions(lyrics_config_gen PRIVATE PL_CONFIG_NO_RUNTIME)
endif()

if(ANDROID)
    option(SHOW_THE_LYRICS_LINK_PRELOADER
        "Build and link the local Preloader Android runtime target" ON)

    if(SHOW_THE_LYRICS_LINK_PRELOADER AND NOT TARGET preloader)
        add_subdirectory("${PRELOADER_ANDROID_ROOT}"
            "${CMAKE_BINARY_DIR}/_preloader_android")
    endif()

    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY
        "${CMAKE_BINARY_DIR}/out/${ANDROID_ABI}")
    find_library(ANDROID_LOG_LIB log)

    add_library(show_the_lyrics SHARED src/ShowTheLyrics.cpp)
    set_target_properties(show_the_lyrics PROPERTIES OUTPUT_NAME "show_the_lyrics")
    configure_lyrics_target(show_the_lyrics)
    target_compile_options(show_the_lyrics PRIVATE
        $<$<COMPILE_LANG_AND_ID:CXX,Clang,GNU>:-fvisibility=hidden -fvisibility-inlines-hidden>)

    if(ANDROID_LOG_LIB)
        target_link_libraries(show_the_lyrics PRIVATE "${ANDROID_LOG_LIB}")
    endif()

    if(TARGET preloader)
        target_link_libraries(show_the_lyrics PRIVATE preloader)
    else()
        # Allows runtime resolution when linking against the host's Preloader.
        target_link_options(show_the_lyrics PRIVATE
            -Wl,--unresolved-symbols=ignore-all)
    endif()
endif()
