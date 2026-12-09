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
