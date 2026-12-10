# Desktop application (presentation layer). Owns UI only; all audio work is
# delegated to aidj::audio / aidj::control through their command APIs.
juce_add_gui_app(AiDjWorkstation
    PRODUCT_NAME "AI DJ Workstation"
    COMPANY_NAME "AI DJ Workstation Project"
    BUNDLE_ID "com.aidjworkstation.app"
    VERSION ${PROJECT_VERSION}
    MICROPHONE_PERMISSION_ENABLED FALSE
    ICON_BIG "${PROJECT_SOURCE_DIR}/resources/AppIcon.png")

target_sources(AiDjWorkstation PRIVATE
    AiAssistantPanel.cpp
    AppServices.cpp
    DeckPanel.cpp
    DecksPage.cpp
    HistoryPage.cpp
    HomePage.cpp
    LibraryPage.cpp
    Main.cpp
    MainComponent.cpp
    MidiController.cpp
    OnlinePage.cpp
    OnlineServices.cpp
    MixerPanel.cpp
    SetPlannerPage.cpp
    SettingsPage.cpp
    SettingsPanels.cpp
    StudioPage.cpp
    Theme.cpp
    TrackBrowser.cpp
    WaveformView.cpp
    Widgets.cpp)

target_link_libraries(AiDjWorkstation PRIVATE aidj::control aidj::audio aidj::data aidj::core)
aidj_set_warnings(AiDjWorkstation)

set_target_properties(AiDjWorkstation PROPERTIES OUTPUT_NAME "AiDjWorkstation")

target_compile_definitions(AiDjWorkstation PRIVATE
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:AiDjWorkstation,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:AiDjWorkstation,JUCE_VERSION>"
    AIDJ_UPDATE_FEED_URL="${AIDJ_UPDATE_FEED_URL}")
