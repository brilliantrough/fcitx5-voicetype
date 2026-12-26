add_library(voicetype-build INTERFACE)
target_include_directories(voicetype-build INTERFACE "${CMAKE_SOURCE_DIR}/include")
if(WIN32)
    if(VOICETYPE_FIXTURE)
        set(VT_VARIANT fixture)
        set(VT_CFG -- --cfg voicetype_fixture)
        target_compile_definitions(voicetype-build INTERFACE VOICETYPE_FIXTURE)
    else()
        set(VT_VARIANT release)
    endif()
    get_filename_component(VT_BUILD_DIR "${CMAKE_BINARY_DIR}" NAME)
    if(NOT VT_BUILD_DIR STREQUAL "build-win-${VT_VARIANT}")
        message(FATAL_ERROR "Use a separate build-win-${VT_VARIANT} directory for this configuration")
    endif()
endif()

set(CARGO_TARGET_DIR "${CMAKE_BINARY_DIR}/cargo")
set(RUST_CORE "${CARGO_TARGET_DIR}/release/${CMAKE_STATIC_LIBRARY_PREFIX}voice_type_core${CMAKE_STATIC_LIBRARY_SUFFIX}")
file(GLOB_RECURSE RUST_SOURCES CONFIGURE_DEPENDS "${CMAKE_SOURCE_DIR}/src/*.rs")
add_custom_command(OUTPUT "${RUST_CORE}"
    COMMAND ${CMAKE_COMMAND} -E env "CARGO_TARGET_DIR=${CARGO_TARGET_DIR}"
            --unset=CARGO_BUILD_TARGET --unset=RUSTFLAGS --unset=CARGO_ENCODED_RUSTFLAGS
            cargo rustc --locked --lib --release --crate-type staticlib
            --manifest-path "${CMAKE_SOURCE_DIR}/Cargo.toml" ${VT_CFG}
    DEPENDS ${RUST_SOURCES} Cargo.toml Cargo.lock
    VERBATIM)
add_custom_target(voice_type_core DEPENDS "${RUST_CORE}")
