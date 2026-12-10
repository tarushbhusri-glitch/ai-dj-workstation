# --- aidj_juce ---------------------------------------------------------------
# JUCE modules compiled ONCE into a static library, shared by the app, tools and
# tests. JUCE modules are CMake INTERFACE targets that add their sources to every
# consumer, so linking them into several executables directly would compile JUCE
# repeatedly; this wrapper avoids that and keeps module config in one place.
add_library(aidj_juce STATIC)
add_library(aidj::juce ALIAS aidj_juce)

target_link_libraries(aidj_juce
    PRIVATE
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_core
        juce::juce_dsp
        juce::juce_data_structures
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags)
if(AIDJ_ENABLE_LTO)
    target_link_libraries(aidj_juce PUBLIC juce::juce_recommended_lto_flags)
endif()

target_compile_definitions(aidj_juce
    PUBLIC
        JUCE_STANDALONE_APPLICATION=1
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_MODAL_LOOPS_PERMITTED=0
        JUCE_STRICT_REFCOUNTEDPOINTER=1
        # Decoders (see docs/DEPENDENCY_LICENCES.md)
        JUCE_USE_FLAC=1
        JUCE_USE_OGGVORBIS=1
        JUCE_USE_MP3AUDIOFORMAT=1
        JUCE_USE_WINDOWS_MEDIA_FORMAT=1
        # Windows audio back-ends. ASIO needs Steinberg's SDK + licence: off for now.
        JUCE_WASAPI=1
        JUCE_DIRECTSOUND=1
        JUCE_ASIO=0
        # Linux back-ends (used for CI/dev only)
        JUCE_ALSA=1
        JUCE_JACK=0
        # Not needed by this app
        JUCE_PLUGINHOST_VST3=0
        JUCE_PLUGINHOST_AU=0
        JUCE_PLUGINHOST_LADSPA=0
        JUCE_PLUGINHOST_LV2=0
        JUCE_USE_OPUS=1
    INTERFACE
        $<TARGET_PROPERTY:aidj_juce,COMPILE_DEFINITIONS>)

target_include_directories(aidj_juce SYSTEM
    INTERFACE $<TARGET_PROPERTY:aidj_juce,INCLUDE_DIRECTORIES>)

set_target_properties(aidj_juce PROPERTIES
    POSITION_INDEPENDENT_CODE TRUE
    VISIBILITY_INLINES_HIDDEN TRUE
    C_VISIBILITY_PRESET hidden
    CXX_VISIBILITY_PRESET hidden)

# --- aidj_audio --------------------------------------------------------------
# Real-time audio engine: decks, command scheduling, track loading.
add_library(aidj_audio STATIC
    src/AudioEngine.cpp
    src/DeckPlayer.cpp
    src/DecodedTrack.cpp
    src/MixerDsp.cpp
    src/TrackLoader.cpp
    src/DeviceSettings.cpp
    src/platform/PlatformFormats.cpp)
if(WIN32)
    target_sources(aidj_audio PRIVATE src/platform/MediaFoundationFormat.cpp)
    target_link_libraries(aidj_audio PRIVATE mfplat mfreadwrite mfuuid propsys ole32)
endif()
add_library(aidj::audio ALIAS aidj_audio)
target_include_directories(aidj_audio PUBLIC include)
target_link_libraries(aidj_audio PUBLIC aidj::core aidj::juce PRIVATE aidj::signalsmith)
aidj_set_warnings(aidj_audio)
