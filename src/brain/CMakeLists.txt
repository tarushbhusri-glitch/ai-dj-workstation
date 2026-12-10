# aidj_brain: AI DJ decision layer (spec Part 8, Part 10). Pure C++20, no JUCE, no OS headers.
# Scores track compatibility, parses session requests, selects the next track and plans
# transitions as validated automation scripts that the audio engine executes on its own.
add_library(aidj_brain STATIC
    src/Compatibility.cpp
    src/Preferences.cpp
    src/SetPlanner.cpp
    src/SessionRequest.cpp
    src/TrackSelector.cpp
    src/TransitionPlanner.cpp)
add_library(aidj::brain ALIAS aidj_brain)
target_include_directories(aidj_brain PUBLIC include)
target_link_libraries(aidj_brain PUBLIC aidj::core)
target_compile_features(aidj_brain PUBLIC cxx_std_20)
aidj_set_warnings(aidj_brain)
