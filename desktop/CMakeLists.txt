add_library(voicetype-config STATIC config/config_models.cpp config/voice_config.cpp config/quick_ops.cpp)
target_link_libraries(voicetype-config PUBLIC Qt6::Core)
if(NOT WIN32)
    target_sources(voicetype-config PRIVATE config/fcitx_ini.cpp)
endif()

add_library(voicetype-desktop OBJECT ui/skin.cpp ui/skin_picker.cpp ui/skin_store.cpp
            ui/ui_style.cpp ui/quick_menu_panel.cpp
            settings/sync_page.cpp settings/settings_dialog.cpp settings/settings_theme.cpp settings/general_page.cpp
            settings/asr_page.cpp settings/polish_page.cpp settings/polish_tester.cpp
            settings/wordbook_page.cpp settings/compare_page.cpp settings/appearance_page.cpp
            updater/updater.cpp sync/sync_model.cpp sync/webdav_client.cpp sync/webdav_sync.cpp)
set_target_properties(voicetype-desktop PROPERTIES AUTOMOC ON)
target_include_directories(voicetype-desktop PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_SOURCE_DIR}")
target_compile_definitions(voicetype-desktop PRIVATE VOICETYPE_VERSION="${PROJECT_VERSION}")
target_link_libraries(voicetype-desktop PUBLIC voicetype-config Qt6::Widgets Qt6::Network voicetype-build)
qt_add_resources(voicetype-desktop "skins" PREFIX "/" BASE "${CMAKE_SOURCE_DIR}"
    FILES "${CMAKE_SOURCE_DIR}/themes/classic.json" "${CMAKE_SOURCE_DIR}/themes/jade.json"
          "${CMAKE_SOURCE_DIR}/themes/mist.json")

set(desktop_tests test_skins test_updater test_webdav_sync test_settings_unified)
if(WIN32)
    list(APPEND desktop_tests test_win_preview)
else()
    list(APPEND desktop_tests test_settings_linux_legacy)
endif()
foreach(test IN LISTS desktop_tests)
    add_executable(${test} EXCLUDE_FROM_ALL "${CMAKE_SOURCE_DIR}/tests/desktop/${test}.cpp")
    target_link_libraries(${test} PRIVATE voicetype-desktop)
endforeach()
