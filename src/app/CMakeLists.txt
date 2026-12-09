# Desktop application (presentation layer). Owns UI only; all audio work is
# delegated to aidj::audio through its command API.
juce_add_gui_app(AiDjWorkstation
    PRODUCT_NAME "AI DJ Workstation"
    COMPANY_NAME "AI DJ Workstation Project"
    BUNDLE_ID "com.aidjworkstation.app"
    VERSION ${PROJECT_VERSION}
    MICROPHONE_PERMISSION_ENABLED FALSE)

target_sources(AiDjWorkstation PRIVATE
    Main.cpp
    MainComponent.cpp
    Theme.cpp)

target_link_libraries(AiDjWorkstation PRIVATE aidj::audio)
aidj_set_warnings(AiDjWorkstation)

set_target_properties(AiDjWorkstation PROPERTIES OUTPUT_NAME "AiDjWorkstation")

target_compile_definitions(AiDjWorkstation PRIVATE
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:AiDjWorkstation,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:AiDjWorkstation,JUCE_VERSION>")
