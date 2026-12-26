add_library(voicetype-desktop OBJECT ui/skin.cpp ui/skin_picker.cpp
            settings/settings_dialog.cpp updater/updater.cpp)
set_target_properties(voicetype-desktop PROPERTIES AUTOMOC ON)
target_include_directories(voicetype-desktop PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}")
target_compile_definitions(voicetype-desktop PRIVATE VOICETYPE_VERSION="${PROJECT_VERSION}")
target_link_libraries(voicetype-desktop PUBLIC Qt6::Widgets Qt6::Network voicetype-build)
qt_add_resources(voicetype-desktop "skins" PREFIX "/" BASE "${CMAKE_SOURCE_DIR}"
    FILES "${CMAKE_SOURCE_DIR}/themes/classic.json" "${CMAKE_SOURCE_DIR}/themes/jade.json"
          "${CMAKE_SOURCE_DIR}/themes/mist.json")
add_executable(check-skins EXCLUDE_FROM_ALL ../scripts/check-skins.cpp)
target_link_libraries(check-skins PRIVATE voicetype-desktop)
