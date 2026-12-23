cmake_minimum_required(VERSION 3.22)
project(GBADuoLinux LANGUAGES C CXX)

find_package(SDL3 3.2 REQUIRED CONFIG)
set(MGBA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../engine/mgba")
if(NOT EXISTS "${MGBA_DIR}/CMakeLists.txt")
    message(FATAL_ERROR "Run git submodule update --init engine/mgba from the repository root")
endif()

# The vendored mGBA still declares CMake 3.1 compatibility.
set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
foreach(option BUILD_STATIC DISABLE_FRONTENDS DISABLE_DEPS M_CORE_GBA M_CORE_GB SKIP_INSTALL_ALL)
    set(${option} ON CACHE BOOL "" FORCE)
endforeach()
foreach(option BUILD_SHARED BUILD_GL BUILD_GLES2 BUILD_GLES3 BUILD_LIBRETRO BUILD_LTO
               BUILD_TEST BUILD_SUITE BUILD_PERF USE_DEBUGGERS USE_GDB_STUB USE_DISCORD_RPC)
    set(${option} OFF CACHE BOOL "" FORCE)
endforeach()
add_subdirectory("${MGBA_DIR}" mgba EXCLUDE_FROM_ALL)

find_package(Freetype REQUIRED)
find_package(PNG REQUIRED)
find_package(JPEG REQUIRED)
find_package(CURL REQUIRED)
find_package(json-c CONFIG REQUIRED)
find_package(ZLIB REQUIRED)
set(RCHEEVOS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../engine/rcheevos")
file(GLOB RCHEEVOS_SOURCES
    "${RCHEEVOS_DIR}/src/rcheevos/*.c"
    "${RCHEEVOS_DIR}/src/rapi/*.c"
    "${RCHEEVOS_DIR}/src/rhash/hash.c"
    "${RCHEEVOS_DIR}/src/rhash/hash_rom.c"
    "${RCHEEVOS_DIR}/src/rhash/md5.c"
    "${RCHEEVOS_DIR}/src/rc_client.c"
    "${RCHEEVOS_DIR}/src/rc_compat.c"
    "${RCHEEVOS_DIR}/src/rc_util.c"
    "${RCHEEVOS_DIR}/src/rc_version.c")

add_library(rcheevos STATIC ${RCHEEVOS_SOURCES})
target_include_directories(rcheevos PUBLIC "${RCHEEVOS_DIR}/include")
target_compile_definitions(rcheevos PUBLIC
    RC_CLIENT_SUPPORTS_HASH
    RC_HASH_NO_DISC
    RC_HASH_NO_ENCRYPTED
    RC_HASH_NO_ZIP)

find_package(Threads REQUIRED)
add_library(preferences STATIC src/handheld.c src/launcher.cpp src/pixels.cpp src/ra_ui.cpp src/rom_archive.cpp src/achievements.cpp src/preferences.cpp src/picture.cpp src/sync.cpp src/touch.cpp)
target_compile_features(preferences PUBLIC cxx_std_17)
target_include_directories(preferences PUBLIC src)
target_link_libraries(preferences PUBLIC ${CMAKE_DL_LIBS} rcheevos CURL::libcurl JPEG::JPEG PNG::PNG ZLIB::ZLIB SDL3::SDL3)
find_package(LibArchive REQUIRED)
target_link_libraries(preferences PUBLIC Freetype::Freetype Threads::Threads LibArchive::LibArchive json-c::json-c)
option(RA_HARDCORE_APPROVED "Enable Hardcore submissions for RA review and approved builds" OFF)
if(RA_HARDCORE_APPROVED)
    target_compile_definitions(preferences PRIVATE RA_HARDCORE_APPROVED=1)
endif()
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
set(native "${CMAKE_CURRENT_SOURCE_DIR}/../app/src/main/cpp")
target_include_directories(preferences PUBLIC "${native}")
set(lua_dir "${CMAKE_CURRENT_SOURCE_DIR}/../engine/lua/src")
file(GLOB lua_sources "${lua_dir}/*.c")
list(REMOVE_ITEM lua_sources "${lua_dir}/lua.c" "${lua_dir}/luac.c")
add_library(pack_lua STATIC ${lua_sources} "${native}/script.c" "${native}/memwrite.c" "${native}/wide.c" src/pack_bus.c)
target_compile_definitions(pack_lua PRIVATE GBADUO_HOST_TEST LUA_PATTERN_STEP_HOOK=gbaduo_pattern_step
    M_CORE_GBA M_CORE_GB USE_PTHREADS)
target_include_directories(pack_lua PUBLIC "${native}" "${lua_dir}" PRIVATE "${MGBA_DIR}/include")
add_library(companion STATIC src/pack_store.cpp src/pack_runtime.cpp src/pack_layout.cpp
    src/pack_style.cpp src/pack_effects.cpp src/pack_interaction.cpp)
target_link_libraries(companion PUBLIC preferences json-c::json-c pack_lua Freetype::Freetype
    LibArchive::LibArchive OpenSSL::Crypto)
add_library(shelf STATIC src/release.cpp src/pack_browser.cpp src/pack_view.cpp src/pack_menu.cpp src/shelf.cpp src/library.cpp src/view.cpp src/settings.cpp src/pages.cpp src/providers.cpp src/cheat_codes.cpp src/patch.cpp)
target_compile_features(shelf PUBLIC cxx_std_17)
target_link_libraries(shelf PUBLIC companion CURL::libcurl json-c::json-c preferences Freetype::Freetype)
target_include_directories(shelf PUBLIC src)

# Share Android's typefaces without requiring the Android build.
set(font_dir "${CMAKE_CURRENT_SOURCE_DIR}/../app/src/main/res/font")
foreach(font silkscreen silkscreen_bold plex_mono_semibold plex_mono plex_mono_medium)
    configure_file("${font_dir}/${font}.ttf" "fonts/${font}.ttf" COPYONLY)
    install(FILES "${font_dir}/${font}.ttf" DESTINATION bin/fonts)
endforeach()

add_library(player STATIC "${native}/layers.c" src/player.c src/quick.cpp src/rom_launch.cpp)
target_compile_features(player PRIVATE c_std_11)
target_compile_definitions(player PRIVATE USE_PTHREADS M_CORE_GBA M_CORE_GB)
target_include_directories(player PRIVATE "${MGBA_DIR}/include" "${CMAKE_CURRENT_BINARY_DIR}/mgba/include")
target_link_libraries(player PRIVATE mgba companion preferences)

add_executable(gbaduo src/main.c)
target_link_libraries(gbaduo PRIVATE shelf player)
install(TARGETS gbaduo RUNTIME DESTINATION bin)
install(FILES gbaduo.desktop DESTINATION share/applications)

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME handheld_launch COMMAND "${Python3_EXECUTABLE}"
                 "${CMAKE_CURRENT_SOURCE_DIR}/tests/handheld_launch.py")
        add_test(NAME cartridge_smoke COMMAND "${Python3_EXECUTABLE}"
                 "${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke.py" $<TARGET_FILE:gbaduo>)
        execute_process(COMMAND "${Python3_EXECUTABLE}" -c "import PIL.Image"
                        RESULT_VARIABLE pillow_status ERROR_QUIET)
        if(pillow_status EQUAL 0)
            add_test(NAME android_library_comparison COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/compare.py" "${CMAKE_CURRENT_BINARY_DIR}")
            set_tests_properties(android_library_comparison PROPERTIES FIXTURES_REQUIRED captures)
        endif()
    endif()
    add_executable(handheld_test tests/handheld.c)
    target_link_libraries(handheld_test PRIVATE preferences)
    foreach(panel 640x480 1024x768 1280x720)
        add_test(NAME handheld_${panel} COMMAND handheld_test)
        set_tests_properties(handheld_${panel} PROPERTIES ENVIRONMENT
            "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy;GBADUO_HANDHELD=trimui;GBADUO_PANEL=${panel}")
    endforeach()
    add_executable(ra_control_test tests/ra_control.c)
    target_include_directories(ra_control_test PRIVATE src "${RCHEEVOS_DIR}/src")
    target_link_libraries(ra_control_test PRIVATE rcheevos m)
    add_test(NAME achievement_controls COMMAND ra_control_test)
    add_executable(settings_test tests/settings.cpp)
    target_compile_definitions(settings_test PRIVATE EXPECT_HARDCORE=$<BOOL:${RA_HARDCORE_APPROVED}>)
    target_link_libraries(settings_test PRIVATE shelf player)
    add_test(NAME settings_behavior COMMAND settings_test)
    configure_file("../docs-packs/examples/party-css/assets/mon-fire.png" "test-badge.png" COPYONLY)
    add_executable(library_test tests/library.cpp)
    target_link_libraries(library_test PRIVATE shelf player)
    add_test(NAME library_navigation COMMAND library_test)
    set_tests_properties(library_navigation PROPERTIES FIXTURES_SETUP captures TIMEOUT 15 ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy;LANG=C")
endif()

# Linux shares Android's preset parser, SPIR-V translation and GLES pass chain.
find_library(EGL_LIB EGL)
find_library(GLES_LIB GLESv2)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND EGL_LIB AND GLES_LIB)
    option(GBADUO_SLANG "Enable the libretro slang preset library" ON)
    if(GBADUO_SLANG)
        set(native "${CMAKE_CURRENT_SOURCE_DIR}/../app/src/main/cpp")
        include("${native}/slang_toolchain.cmake")
        add_library(presets STATIC "${native}/slang_source.cpp" "${native}/slang_preset.cpp"
            "${native}/slang_translate.cpp" "${native}/slang_chain_plan.cpp" "${native}/slang_chain.cpp")
        target_include_directories(presets PUBLIC "${native}")
        target_link_libraries(presets PRIVATE slang_toolchain PUBLIC ${GLES_LIB} ${EGL_LIB})
        target_compile_features(presets PUBLIC cxx_std_17)
        target_compile_definitions(preferences PUBLIC GBADUO_SLANG)
        target_link_libraries(preferences PUBLIC presets)
        target_sources(preferences PRIVATE src/shader.cpp)
        target_include_directories(preferences PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
        set(glsl_dir "${CMAKE_CURRENT_SOURCE_DIR}/../app/src/main/assets/shaders")
        set(glsl_header "")
        foreach(name common_vertex color_correction off lcd scanlines scale2x ambient tilt blit)
            if(EXISTS "${glsl_dir}/${name}.glsl")
                set(glsl_file "${glsl_dir}/${name}.glsl")
            else()
                set(glsl_file "${glsl_dir}/${name}/fragment.glsl")
            endif()
            set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${glsl_file}")
            file(READ "${glsl_file}" glsl)
            # SDL texture uploads start with row zero at the top.
            string(REPLACE "gl_Position = position;" "gl_Position = vec4(position.x,-position.y,0.,1.);" glsl "${glsl}")
            # All intermediate textures here are top-first too. Keep lighting in
            # Android picture coordinates and flip only at the sampling boundary.
            if(name STREQUAL "ambient")
                string(REPLACE "texture2D(tex, " "samplePicture(" glsl "${glsl}")
                string(REPLACE "varying vec2 texCoord;" "varying highp vec2 texCoord;\n#define texCoord vec2(texCoord.x,1.0-texCoord.y)\n" glsl "${glsl}")
                string(REPLACE "float luma(" "vec4 samplePicture(vec2 uv) { return texture2D(tex, vec2(uv.x,1.0-uv.y)); }\nfloat luma(" glsl "${glsl}")
            elseif(name STREQUAL "color_correction")
                string(REPLACE "max(ccView.zw, vec2(1.0));" "max(ccView.zw, vec2(1.0));\n    uv.y=1.0-uv.y;" glsl "${glsl}")
            endif()
            string(APPEND glsl_header "static const char *${name}_glsl = R\"GLSL(${glsl})GLSL\";\n")
        endforeach()
        file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/presets_glsl.h" CONTENT "${glsl_header}")
        if(BUILD_TESTING)
            add_executable(effects_test tests/effects.cpp)
            target_link_libraries(effects_test PRIVATE preferences)
            add_test(NAME shader_effects COMMAND effects_test)
            set_tests_properties(shader_effects PROPERTIES SKIP_RETURN_CODE 77 ENVIRONMENT "EGL_PLATFORM=surfaceless")
        endif()
    endif()
endif()

# Same default stylesheet and Roboto typefaces as the Android companion.
set(pack_lang "${CMAKE_CURRENT_SOURCE_DIR}/../app/src/main/assets/companion/lang")
file(GLOB_RECURSE dictionaries CONFIGURE_DEPENDS RELATIVE "${pack_lang}" "${pack_lang}/*.json")
foreach(dict IN LISTS dictionaries)
    configure_file("${pack_lang}/${dict}" "lang/${dict}" COPYONLY)
endforeach()
install(DIRECTORY "${pack_lang}" DESTINATION bin FILES_MATCHING PATTERN "*.json")
set(default_css "${CMAKE_CURRENT_SOURCE_DIR}/../app/src/main/assets/companion/default.css")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${default_css}")
file(READ "${default_css}" css)
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/pack_css.h"
     CONTENT "static const char *default_css=R\"CSS(${css})CSS\";\n")
target_include_directories(companion PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
foreach(font Roboto-Regular.ttf Roboto-Bold.ttf Roboto-LICENSE.txt)
    configure_file("fonts/${font}" "fonts/${font}" COPYONLY)
    install(FILES "fonts/${font}" DESTINATION bin/fonts)
endforeach()
if(BUILD_TESTING)
    add_executable(pack_live tests/pack_live.cpp)
    target_include_directories(pack_live PRIVATE "${MGBA_DIR}/include")
    target_compile_definitions(pack_live PRIVATE USE_PTHREADS M_CORE_GBA M_CORE_GB)
    target_link_libraries(pack_live PRIVATE shelf player)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_executable(display_live tests/audit/display_live.cpp)
        target_link_libraries(display_live PRIVATE shelf player)
        target_link_options(display_live PRIVATE -Wl,--wrap=SDL_GetDisplays -Wl,--wrap=SDL_GetDisplayBounds
            -Wl,--wrap=SDL_PollEvent)
    endif()
    add_executable(pack_test tests/packs.cpp)
    target_include_directories(pack_test PRIVATE "${MGBA_DIR}/include")
    target_compile_definitions(pack_test PRIVATE USE_PTHREADS M_CORE_GBA M_CORE_GB)
    target_link_libraries(pack_test PRIVATE shelf player)
    add_test(NAME companion_pack COMMAND pack_test "${CMAKE_CURRENT_SOURCE_DIR}/../docs-packs/examples" "${CMAKE_CURRENT_SOURCE_DIR}/tests/widgets")
    set_tests_properties(companion_pack PROPERTIES FIXTURES_SETUP pack_captures TIMEOUT 20
        ENVIRONMENT "SDL_VIDEO_DRIVER=dummy;SDL_AUDIO_DRIVER=dummy;LANG=C")
endif()
if(BUILD_TESTING AND Python3_Interpreter_FOUND AND pillow_status EQUAL 0)
    add_test(NAME android_pack_comparison COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/compare_packs.py" "${CMAKE_CURRENT_BINARY_DIR}")
    set_tests_properties(android_pack_comparison PROPERTIES FIXTURES_REQUIRED pack_captures)
endif()
