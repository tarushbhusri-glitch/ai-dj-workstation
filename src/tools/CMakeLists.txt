# aidj_playcheck: command-line verification of device discovery and playback.
add_executable(aidj_playcheck PlayCheck.cpp)
target_link_libraries(aidj_playcheck PRIVATE aidj::audio)
aidj_set_warnings(aidj_playcheck)
