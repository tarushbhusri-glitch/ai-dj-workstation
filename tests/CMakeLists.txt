include(Catch)

# --- Core tests: pure C++, no JUCE ---------------------------------------------
add_executable(aidj_core_tests
    core/SpscQueueTests.cpp
    core/EngineCommandTests.cpp
    core/FormatAndTimeTests.cpp)
target_link_libraries(aidj_core_tests PRIVATE aidj::core Catch2::Catch2WithMain)
aidj_set_warnings(aidj_core_tests)
catch_discover_tests(aidj_core_tests TEST_PREFIX "core: ")

# --- Audio tests: engine, decoding, devices -------------------------------------
add_executable(aidj_audio_tests
    audio/TestSignals.cpp
    audio/TrackLoaderTests.cpp
    audio/AudioEngineTests.cpp
    audio/DeviceTests.cpp)
target_link_libraries(aidj_audio_tests PRIVATE aidj::audio Catch2::Catch2WithMain)
target_compile_definitions(aidj_audio_tests PRIVATE
    AIDJ_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
aidj_set_warnings(aidj_audio_tests)
catch_discover_tests(aidj_audio_tests TEST_PREFIX "audio: ")

# --- Tool / end-to-end checks ---------------------------------------------------
if(TARGET aidj_playcheck)
    add_test(NAME "e2e: playcheck lists device types"
             COMMAND aidj_playcheck --list-devices)
    # Exit code 1 just means no devices (e.g. a headless CI box); only crashes fail.
    set_tests_properties("e2e: playcheck lists device types" PROPERTIES SKIP_RETURN_CODE 1)

    add_test(NAME "e2e: playcheck renders mp3 offline"
             COMMAND aidj_playcheck --offline "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/sine_440hz_1s.mp3" --seconds 2)
    add_test(NAME "e2e: playcheck rejects missing file"
             COMMAND aidj_playcheck --offline "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/does_not_exist.wav")
    set_tests_properties("e2e: playcheck rejects missing file" PROPERTIES WILL_FAIL TRUE)
endif()
