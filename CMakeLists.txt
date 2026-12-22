cmake_minimum_required(VERSION 3.24)
project(Virgil VERSION 0.11.0 LANGUAGES C CXX)

if(NOT WIN32 OR NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR CMAKE_GENERATOR_PLATFORM MATCHES "ARM")
    message(FATAL_ERROR "Use a Visual Studio generator with -A x64 on Windows 11.")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(JUCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps/JUCE" CACHE PATH "JUCE 8.0.12")
set(ARA_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps/ARA_SDK" CACHE PATH "ARA SDK 2.2.0")
add_subdirectory("${JUCE_DIR}" JUCE)
juce_set_ara_sdk_path("${ARA_DIR}")

function(virgil_host target)
    target_include_directories(${target} PRIVATE source "${ARA_DIR}"
        "${JUCE_DIR}/modules/juce_audio_processors_headless/format_types/VST3_SDK")
    target_compile_options(${target} PRIVATE /bigobj /utf-8)
    target_compile_definitions(${target} PUBLIC
        NOMINMAX JUCE_USE_WINDOWS_MEDIA_FORMAT=0 JUCE_PLUGINHOST_VST3=1
        JUCE_PLUGINHOST_ARA=1 JUCE_USE_OGGVORBIS=1 JUCE_USE_FLAC=0
        JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(${target} PRIVATE
        juce::juce_audio_processors juce::juce_audio_formats juce::juce_gui_extra winmm ole32 crypt32)
endfunction()

juce_add_plugin(Virgil
    COMPANY_NAME "Virgil Audio"
    PLUGIN_MANUFACTURER_CODE Vrga
    PLUGIN_CODE Vrgl
    PRODUCT_NAME "VIRGIL"
    FORMATS VST3
    VST3_CATEGORIES Fx Tools
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE)
target_sources(Virgil PRIVATE source/Plugin.cpp)
target_link_libraries(Virgil PRIVATE comctl32 shell32)
virgil_host(Virgil)

add_executable(VirgilImport WIN32 tools/Import.cpp tools/midi.rc)
target_include_directories(VirgilImport PRIVATE source tools scripts/VIRGIL)
# The RC already includes the application manifest for both toolchains.
target_link_options(VirgilImport PRIVATE /MANIFEST:NO)
target_compile_definitions(VirgilImport PRIVATE NOMINMAX UNICODE _UNICODE JucePlugin_VersionString="${PROJECT_VERSION}")
target_link_libraries(VirgilImport PRIVATE shell32 user32 advapi32 ole32 uuid winmm crypt32)
set_target_properties(VirgilImport PROPERTIES OUTPUT_NAME "VIRGIL")

include(CTest)
option(VIRGIL_TEST_VOVIOUS "Enable tests that open the installed Vovious VST3" OFF)
option(VIRGIL_TEST_MELODYNE "Enable tests that open the installed Melodyne VST3" OFF)
if(BUILD_TESTING)
    add_executable(VirgilCheck tests/Check.cpp source/Plugin.cpp)
    target_compile_definitions(VirgilCheck PRIVATE JucePlugin_Name="VIRGIL" JucePlugin_VersionString="${PROJECT_VERSION}")
    target_link_libraries(VirgilCheck PRIVATE comctl32 shell32)
    set_target_properties(VirgilCheck PROPERTIES OUTPUT_NAME "VIRGIL-Check")
    virgil_host(VirgilCheck)
    add_dependencies(VirgilCheck Virgil_VST3 VirgilImport)
    add_executable(VirgilFormat tests/Format.cpp)
    set_target_properties(VirgilFormat PROPERTIES OUTPUT_NAME "VIRGIL-Format")

    function(virgil_test name mode label)
        add_test(NAME virgil.${name} COMMAND VirgilCheck "--${mode}" --batch)
        set_tests_properties(virgil.${name} PROPERTIES
            WORKING_DIRECTORY "$<TARGET_FILE_DIR:Virgil_VST3>"
            LABELS "${label}" RUN_SERIAL TRUE TIMEOUT 240)
    endfunction()
    virgil_test(core core core)
    virgil_test(vst3 plugin core)
    if(VIRGIL_TEST_VOVIOUS)
        virgil_test(vovious ara vovious)
        virgil_test(reconnect reconnect vovious)
        virgil_test(rates rates vovious)
        virgil_test(playback playback vovious)
    endif()
    if(VIRGIL_TEST_MELODYNE)
        virgil_test(melodyne melodyne melodyne)
        virgil_test(melodyne_rates melodyne-rates melodyne)
    endif()
endif()
