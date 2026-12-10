# aidj_data: persistence (SQLite). Pure C++20 + SQLite; no JUCE.
add_library(aidj_data STATIC
    src/Database.cpp
    src/LibraryDatabase.cpp
    src/Schema.cpp)
add_library(aidj::data ALIAS aidj_data)
target_include_directories(aidj_data PUBLIC include)
target_link_libraries(aidj_data PUBLIC aidj::core PRIVATE aidj::sqlite)
aidj_set_warnings(aidj_data)
