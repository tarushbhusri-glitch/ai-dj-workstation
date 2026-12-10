# aidj_analysis: music intelligence (spec Part 7). Pure C++20 DSP, no JUCE, no OS headers.
# Turns decoded audio into a core::TrackAnalysis: tempo, beat grid, downbeats, key, energy,
# vocals estimate, sections and mixing points, each with a confidence and an algorithm version.
add_library(aidj_analysis STATIC
    src/Analyzer.cpp
    src/DemoTrack.cpp
    src/Features.cpp
    src/Fft.cpp
    src/KeyDetector.cpp
    src/RhythmAnalyzer.cpp
    src/StructureAnalyzer.cpp)
add_library(aidj::analysis ALIAS aidj_analysis)
target_include_directories(aidj_analysis PUBLIC include)
target_link_libraries(aidj_analysis PUBLIC aidj::core)
target_compile_features(aidj_analysis PUBLIC cxx_std_20)
aidj_set_warnings(aidj_analysis)
