cmake_minimum_required(VERSION 3.16)
project(fcitx5-voicetype VERSION 0.2.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_VISIBILITY_PRESET hidden)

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
    add_library(bar-skins OBJECT skin.cpp skinpicker.cpp settingsdialog.cpp)
    set_target_properties(bar-skins PROPERTIES AUTOMOC ON)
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
