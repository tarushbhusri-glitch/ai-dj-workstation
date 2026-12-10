include(Catch)

# --- Core tests: pure C++, no JUCE ---------------------------------------------
add_executable(aidj_core_tests
    core/SpscQueueTests.cpp
    core/EngineCommandTests.cpp
    core/FormatAndTimeTests.cpp
    core/MusicTheoryTests.cpp
    core/TagReaderTests.cpp)
target_link_libraries(aidj_core_tests PRIVATE aidj::core Catch2::Catch2WithMain)
aidj_set_warnings(aidj_core_tests)
catch_discover_tests(aidj_core_tests TEST_PREFIX "core: ")

# --- Data tests: SQLite library ------------------------------------------------
add_executable(aidj_data_tests
    data/LibraryDatabaseTests.cpp)
target_link_libraries(aidj_data_tests PRIVATE aidj::data Catch2::Catch2WithMain)
aidj_set_warnings(aidj_data_tests)
catch_discover_tests(aidj_data_tests TEST_PREFIX "data: ")

# --- Analysis tests: music intelligence on synthetic audio ----------------------
add_executable(aidj_analysis_tests
    analysis/AnalysisTests.cpp)
target_link_libraries(aidj_analysis_tests PRIVATE aidj::analysis Catch2::Catch2WithMain)
aidj_set_warnings(aidj_analysis_tests)
catch_discover_tests(aidj_analysis_tests TEST_PREFIX "analysis: ")

# --- Brain tests: AI DJ decisions -----------------------------------------------
add_executable(aidj_brain_tests
    brain/BrainTests.cpp)
target_link_libraries(aidj_brain_tests PRIVATE aidj::brain Catch2::Catch2WithMain)
aidj_set_warnings(aidj_brain_tests)
catch_discover_tests(aidj_brain_tests TEST_PREFIX "brain: ")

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

# --- Control layer tests: scanner, deck controller -------------------------------
add_executable(aidj_control_tests
    audio/TestSignals.cpp
    control/ControlTests.cpp
    control/OnlineMusicTests.cpp)
target_link_libraries(aidj_control_tests PRIVATE aidj::control Catch2::Catch2WithMain)
target_compile_definitions(aidj_control_tests PRIVATE AIDJ_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
aidj_set_warnings(aidj_control_tests)
catch_discover_tests(aidj_control_tests TEST_PREFIX "control: ")

if(TARGET aidj_analyze)
    add_test(NAME "e2e: analyze reports too-short audio as a failure"
             COMMAND aidj_analyze "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/sine_440hz_1s.mp3")
    set_tests_properties("e2e: analyze reports too-short audio as a failure" PROPERTIES WILL_FAIL TRUE)
endif()

if(TARGET aidj_automix)
    add_test(NAME "e2e: automix plays a beat-matched demo session"
             COMMAND aidj_automix --demo 3 --short --minutes 6 --out "${CMAKE_CURRENT_BINARY_DIR}/automix_demo.wav")
endif()

# --- Robustness: random / mutated input for every parser of external data -------
add_executable(aidj_robustness_tests
    robustness/RobustnessTests.cpp)
target_link_libraries(aidj_robustness_tests PRIVATE aidj::control aidj::brain aidj::core Catch2::Catch2WithMain)
aidj_set_warnings(aidj_robustness_tests)
catch_discover_tests(aidj_robustness_tests TEST_PREFIX "robustness: ")
