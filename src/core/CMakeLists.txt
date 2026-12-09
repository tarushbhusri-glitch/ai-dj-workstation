# aidj_core: platform-independent, framework-independent C++20 logic.
# Rule: nothing in this library may include JUCE or any OS header.
add_library(aidj_core STATIC
    src/EngineCommand.cpp
    src/SupportedFormats.cpp
    src/TimeFormat.cpp)
add_library(aidj::core ALIAS aidj_core)
target_include_directories(aidj_core PUBLIC include)
target_compile_features(aidj_core PUBLIC cxx_std_20)
aidj_set_warnings(aidj_core)
