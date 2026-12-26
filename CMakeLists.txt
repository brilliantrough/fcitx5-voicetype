cmake_minimum_required(VERSION 3.16)
project(fcitx5-voicetype VERSION 0.2.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

if(WIN32)
    if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "VoiceType requires x64 MSVC")
    endif()
    enable_language(RC)
    option(VOICETYPE_FIXTURE "Build only the offline Windows test harness" OFF)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Network)
    if(VOICETYPE_FIXTURE)
        set(VT_VARIANT fixture)
        set(VT_CFG -- --cfg voicetype_fixture)
    else()
        set(VT_VARIANT release)
    endif()
    get_filename_component(VT_BUILD_DIR "${CMAKE_BINARY_DIR}" NAME)
    if(NOT VT_BUILD_DIR STREQUAL "build-win-${VT_VARIANT}")
        message(FATAL_ERROR "Use a separate build-win-${VT_VARIANT} directory for this configuration")
    endif()
    set(CARGO_TARGET_DIR "${CMAKE_BINARY_DIR}/cargo")
    set(RUST_CORE "${CARGO_TARGET_DIR}/release/voice_type_core.lib")
    file(GLOB_RECURSE RUST_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/*.rs")
    add_custom_command(OUTPUT "${RUST_CORE}"
        COMMAND ${CMAKE_COMMAND} -E env "CARGO_TARGET_DIR=${CARGO_TARGET_DIR}"
                --unset=CARGO_BUILD_TARGET --unset=RUSTFLAGS --unset=CARGO_ENCODED_RUSTFLAGS
                cargo rustc --locked --lib --release --crate-type staticlib
                --manifest-path "${CMAKE_SOURCE_DIR}/Cargo.toml" ${VT_CFG}
        DEPENDS ${RUST_SOURCES} Cargo.toml Cargo.lock
        VERBATIM)
    add_custom_target(voice_type_core DEPENDS "${RUST_CORE}")
    add_compile_options(/W4 /WX /utf-8)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN UNICODE _UNICODE)
    add_library(voicetype-win-backend STATIC windows/session_controller.cpp
                windows/win_secfile.cpp windows/win_hotkey.cpp windows/win_focus.cpp
                windows/win_injector.cpp)
    add_dependencies(voicetype-win-backend voice_type_core)
    target_link_libraries(voicetype-win-backend PUBLIC "${RUST_CORE}"
        ws2_32 bcrypt advapi32 userenv ntdll secur32 crypt32 ncrypt iphlpapi ole32
        oleaut32 propsys winmm user32 gdi32 shell32 uiautomationcore uuid runtimeobject
        synchronization)
    add_library(bar-skins OBJECT skin.cpp skinpicker.cpp settingsdialog.cpp updater.cpp)
    set_target_properties(bar-skins PROPERTIES AUTOMOC ON)
    target_compile_definitions(bar-skins PUBLIC VOICETYPE_VERSION="${PROJECT_VERSION}")
    target_link_libraries(bar-skins PUBLIC Qt6::Widgets Qt6::Network voicetype-win-backend dwmapi)
    qt_add_resources(bar-skins "skins" PREFIX "/"
                     FILES themes/classic.json themes/jade.json themes/mist.json)
    add_executable(check-skins scripts/check-skins.cpp windows/win_preview.cpp)
    target_link_libraries(check-skins PRIVATE bar-skins shcore)
    if(VOICETYPE_FIXTURE)
        target_compile_definitions(bar-skins PUBLIC VOICETYPE_FIXTURE)
        set(VT_APP voicetype-win-fixture)
        add_executable(check-win-session windows/check_win_session.cpp)
        target_link_libraries(check-win-session PRIVATE voicetype-win-backend)
        target_link_options(check-win-session PRIVATE /EXPORT:VT_OFFLINE_FIXTURE,DATA)
    else()
        set(VT_APP voicetype-win)
    endif()
    add_executable(${VT_APP} WIN32 windows/main.cpp windows/win_bar.cpp
                   windows/win_preview.cpp windows/voicetype.rc
                   windows/voicetype.manifest)
    target_link_libraries(${VT_APP} PRIVATE bar-skins shcore)
    if(VOICETYPE_FIXTURE)
        target_link_options(${VT_APP} PRIVATE /EXPORT:VT_OFFLINE_FIXTURE,DATA)
    endif()
endif()

if(NOT WIN32)
find_package(ECM 1.0 REQUIRED)
set(CMAKE_MODULE_PATH "${ECM_MODULE_PATH}")
find_package(Fcitx5Core REQUIRED)
find_package(ALSA REQUIRED)
find_package(Threads REQUIRED)

# Rust core (microphone + streaming ASR), built by cargo as a static library.
set(CARGO_TARGET_DIR "${CMAKE_BINARY_DIR}/cargo")
set(RUST_CORE "${CARGO_TARGET_DIR}/release/libvoice_type_core.a")
file(GLOB_RECURSE RUST_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/*.rs")
add_custom_command(
    OUTPUT "${RUST_CORE}"
    COMMAND ${CMAKE_COMMAND} -E env "CARGO_TARGET_DIR=${CARGO_TARGET_DIR}"
            cargo build --locked --release --manifest-path "${CMAKE_SOURCE_DIR}/Cargo.toml"
    DEPENDS ${RUST_SOURCES} "${CMAKE_SOURCE_DIR}/Cargo.toml" "${CMAKE_SOURCE_DIR}/Cargo.lock"
    COMMENT "cargo build --release (voice_type_core)"
    VERBATIM)
add_custom_target(voice_type_core DEPENDS "${RUST_CORE}")

add_library(voicetype MODULE fcitx5/voicetype.cpp)
add_dependencies(voicetype voice_type_core)
target_link_libraries(voicetype PRIVATE Fcitx5::Core "${RUST_CORE}"
                      ALSA::ALSA Threads::Threads ${CMAKE_DL_LIBS} m)
target_link_options(voicetype PRIVATE -Wl,--exclude-libs,ALL -Wl,-z,defs)

option(VOICETYPE_BAR "Build the KDE Wayland microphone bar" OFF)
if(VOICETYPE_BAR)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets DBus Network)
    find_package(LayerShellQt REQUIRED)
    add_library(bar-skins OBJECT skin.cpp skinpicker.cpp settingsdialog.cpp updater.cpp)
    set_target_properties(bar-skins PROPERTIES AUTOMOC ON)
    target_compile_definitions(bar-skins PUBLIC VOICETYPE_VERSION="${PROJECT_VERSION}")
    target_link_libraries(bar-skins PUBLIC Qt6::Widgets Qt6::DBus Qt6::Network)
    qt_add_resources(bar-skins "skins" PREFIX "/"
                     FILES themes/classic.json themes/jade.json themes/mist.json)
    add_executable(check-skins EXCLUDE_FROM_ALL scripts/check-skins.cpp)
    target_link_libraries(check-skins PRIVATE bar-skins)
    add_executable(voicetype-bar bar.cpp)
    set_target_properties(voicetype-bar PROPERTIES AUTOMOC ON)
    target_link_libraries(voicetype-bar PRIVATE bar-skins Qt6::DBus LayerShellQt::Interface)
    install(TARGETS voicetype-bar DESTINATION bin)
endif()

install(TARGETS voicetype DESTINATION "${FCITX_INSTALL_ADDONDIR}")
install(FILES fcitx5/voicetype.conf DESTINATION "${FCITX_INSTALL_PKGDATADIR}/addon")
endif()
