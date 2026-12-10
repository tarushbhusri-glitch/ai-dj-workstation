# Third-party dependencies. Every entry here must also appear in docs/DEPENDENCY_LICENCES.md.
include(FetchContent)

# --- JUCE ------------------------------------------------------------------
# Pinned to an exact release tag. To use a local checkout instead of downloading:
#   cmake -DFETCHCONTENT_SOURCE_DIR_JUCE=C:/path/to/JUCE ...
set(AIDJ_JUCE_VERSION "9.0.7" CACHE STRING "JUCE release tag")
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        ${AIDJ_JUCE_VERSION}
    GIT_SHALLOW    TRUE
    GIT_PROGRESS   TRUE)
FetchContent_MakeAvailable(JUCE)

# --- Signalsmith Stretch (MIT): pitch-preserving time-stretching for key lock ------
# Header-only. Its CMake script pulls Signalsmith Linear (MIT) at a pinned tag.
set(AIDJ_STRETCH_VERSION "1.4.0" CACHE STRING "signalsmith-stretch release tag")
FetchContent_Declare(signalsmith_stretch
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/signalsmith-stretch.git
    GIT_TAG        ${AIDJ_STRETCH_VERSION}
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  aidj-headers-only)   # non-existent: download only, don't run its CMakeLists
FetchContent_Declare(signalsmith_linear
    GIT_REPOSITORY https://github.com/Signalsmith-Audio/linear.git
    GIT_TAG        0.6.4
    GIT_SHALLOW    TRUE
    SOURCE_SUBDIR  aidj-headers-only)
FetchContent_MakeAvailable(signalsmith_stretch signalsmith_linear)
add_library(aidj_signalsmith INTERFACE)
# SYSTEM: third-party headers must not trigger our warnings-as-errors policy.
target_include_directories(aidj_signalsmith SYSTEM INTERFACE
    "${signalsmith_stretch_SOURCE_DIR}/include"
    "${signalsmith_linear_SOURCE_DIR}/include")
add_library(aidj::signalsmith ALIAS aidj_signalsmith)

# --- SQLite (public domain), vendored amalgamation ------------------------------
# third_party/sqlite holds the unmodified official amalgamation (see its README.md).
add_library(aidj_sqlite STATIC "${CMAKE_SOURCE_DIR}/third_party/sqlite/sqlite3.c")
target_include_directories(aidj_sqlite SYSTEM PUBLIC "${CMAKE_SOURCE_DIR}/third_party/sqlite")
target_compile_definitions(aidj_sqlite PRIVATE
    SQLITE_DQS=0
    SQLITE_DEFAULT_FOREIGN_KEYS=1
    SQLITE_DEFAULT_WAL_SYNCHRONOUS=1
    SQLITE_OMIT_DEPRECATED
    SQLITE_OMIT_LOAD_EXTENSION   # no run-time loading of native code into the DB layer
    SQLITE_THREADSAFE=1
    SQLITE_USE_URI=0)
set_target_properties(aidj_sqlite PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
if(NOT MSVC)
    target_compile_options(aidj_sqlite PRIVATE -w)
    find_package(Threads REQUIRED)
    target_link_libraries(aidj_sqlite PUBLIC Threads::Threads ${CMAKE_DL_LIBS})
endif()
add_library(aidj::sqlite ALIAS aidj_sqlite)

# --- Catch2 (tests only) ---------------------------------------------------
if(AIDJ_BUILD_TESTS)
    set(AIDJ_CATCH2_VERSION "v3.16.1" CACHE STRING "Catch2 release tag")
    FetchContent_Declare(Catch2
        GIT_REPOSITORY https://github.com/catchorg/Catch2.git
        GIT_TAG        ${AIDJ_CATCH2_VERSION}
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(Catch2)
    list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
endif()
