# aidj_control: DJ control layer (spec 5.4) and application services: library scanning,
# background decoding, deck control. Runs on the message thread and worker threads;
# talks to the audio engine only through its command API.
add_library(aidj_control STATIC
    src/AnalysisService.cpp
    src/AppPaths.cpp
    src/AutoDj.cpp
    src/DemoLibrary.cpp
    src/DeckController.cpp
    src/LibraryScanner.cpp
    src/MidiMapping.cpp
    src/Http.cpp
    src/MusicServices.cpp
    src/OnlineMusic.cpp
    src/PlaylistImport.cpp
    src/Spotify.cpp
    src/StreamCache.cpp
    src/SessionReport.cpp
    src/TrackLoadService.cpp
    src/UpdateCheck.cpp)
add_library(aidj::control ALIAS aidj_control)
target_include_directories(aidj_control PUBLIC include)
target_link_libraries(aidj_control PUBLIC aidj::audio aidj::data aidj::analysis aidj::brain)
aidj_set_warnings(aidj_control)
