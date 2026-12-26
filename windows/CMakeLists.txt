add_library(voicetype-win-backend STATIC session_controller.cpp win_secfile.cpp
            win_hotkey.cpp win_focus.cpp win_injector.cpp)
add_dependencies(voicetype-win-backend voice_type_core)
target_link_libraries(voicetype-win-backend PUBLIC voicetype-build PRIVATE "${RUST_CORE}"
    ws2_32 bcrypt advapi32 userenv ntdll secur32 crypt32 ncrypt iphlpapi ole32
    oleaut32 propsys winmm user32 gdi32 shell32 uiautomationcore uuid runtimeobject
    synchronization)
target_link_libraries(voicetype-desktop PUBLIC voicetype-win-backend dwmapi)
add_library(voicetype-win-preview STATIC win_preview.cpp)
target_link_libraries(voicetype-win-preview PRIVATE Qt6::Widgets voicetype-build shcore)
target_include_directories(voicetype-win-preview PRIVATE "${CMAKE_SOURCE_DIR}/desktop")
target_link_libraries(check-skins PRIVATE voicetype-win-preview)

if(VOICETYPE_FIXTURE)
    set(VT_APP voicetype-win-fixture)
    add_executable(check-win-session check_win_session.cpp)
    target_link_libraries(check-win-session PRIVATE voicetype-win-backend)
    target_link_options(check-win-session PRIVATE /EXPORT:VT_OFFLINE_FIXTURE,DATA)
else()
    set(VT_APP voicetype-win)
endif()
set(manifest "${CMAKE_CURRENT_BINARY_DIR}/voicetype.manifest")
configure_file(voicetype.manifest.in "${manifest}" @ONLY)
add_executable(${VT_APP} WIN32 main.cpp win_bar.cpp voicetype.rc "${manifest}")
target_link_libraries(${VT_APP} PRIVATE voicetype-desktop voicetype-win-preview shcore)
if(VOICETYPE_FIXTURE)
    target_link_options(${VT_APP} PRIVATE /EXPORT:VT_OFFLINE_FIXTURE,DATA)
endif()
