# aidj_playcheck: command-line verification of device discovery and playback.
add_executable(aidj_playcheck PlayCheck.cpp)
target_link_libraries(aidj_playcheck PRIVATE aidj::audio)
aidj_set_warnings(aidj_playcheck)

# aidj_analyze: prints the music-intelligence analysis of audio files.
add_executable(aidj_analyze Analyze.cpp)
target_link_libraries(aidj_analyze PRIVATE aidj::analysis aidj::audio)
aidj_set_warnings(aidj_analyze)

# aidj_automix: runs the Autopilot offline through the real engine and renders the mix.
add_executable(aidj_automix AutoMix.cpp)
target_link_libraries(aidj_automix PRIVATE aidj::control)
aidj_set_warnings(aidj_automix)
