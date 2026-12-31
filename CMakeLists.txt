cmake_minimum_required(VERSION 3.22)
project(DanceCompanion VERSION 0.3.13 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(DANCE_BUILD_TESTS "Build timing and protocol checks" ON)
add_subdirectory(third_party/JUCE)
# Explicit local header dependencies keep incremental builds reliable when
# localized MSVC /showIncludes output is not decoded correctly by Ninja.
file(GLOB DANCE_LOCAL_HEADERS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/Source/*.h")
set_property(SOURCE Source/Plugin.cpp Source/SystemAudio.cpp Source/SpriteImport.cpp Source/HostEditorBridge.cpp Source/HostWindowState.cpp Tests/CoreTests.cpp Tests/TempoTests.cpp Tests/IntegrationTests.cpp
    APPEND PROPERTY OBJECT_DEPENDS "${DANCE_LOCAL_HEADERS}")
juce_add_plugin(DanceCompanion
    COMPANY_NAME "Dance Companion"
    BUNDLE_ID "local.dancecompanion.plugin"
    PLUGIN_MANUFACTURER_CODE Dnce
    PLUGIN_CODE Dcpn
    PRODUCT_NAME "Dance Companion"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    FORMATS VST3 Standalone
    VST3_CATEGORIES Instrument Tools)
target_sources(DanceCompanion PRIVATE Source/Plugin.cpp Source/Plugin.h Source/DanceCore.h Source/SystemAudio.cpp Source/SystemAudio.h Source/TempoEstimator.h Source/SpriteImport.cpp Source/SpriteImport.h Source/HostEditorBridge.cpp Source/HostEditorBridge.h Source/HostWindowState.cpp Source/HostWindowState.h Source/ResettableSlider.h)
set(DANCE_VST3_SDK "${CMAKE_CURRENT_SOURCE_DIR}/third_party/JUCE/modules/juce_audio_processors_headless/format_types/VST3_SDK")
target_include_directories(DanceCompanion PRIVATE "${DANCE_VST3_SDK}")
target_sources(DanceCompanion_Standalone PRIVATE Source/StandaloneApp.cpp)
target_compile_definitions(DanceCompanion_Standalone PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
set_property(SOURCE Source/StandaloneApp.cpp APPEND PROPERTY OBJECT_DEPENDS "${DANCE_LOCAL_HEADERS}")
target_compile_definitions(DanceCompanion PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(DanceCompanion PRIVATE juce::juce_audio_utils PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
if(WIN32)
    target_link_libraries(DanceCompanion PRIVATE ole32 uuid windowscodecs)
endif()
if(DANCE_BUILD_TESTS)
    enable_testing()
    add_executable(DanceCoreTests Tests/CoreTests.cpp)
    target_include_directories(DanceCoreTests PRIVATE Source)
    add_test(NAME DanceCoreTests COMMAND DanceCoreTests)
    add_executable(DanceTempoTests Tests/TempoTests.cpp)
    target_include_directories(DanceTempoTests PRIVATE Source)
    add_test(NAME DanceTempoTests COMMAND DanceTempoTests)
    juce_add_console_app(DanceIntegrationTests PRODUCT_NAME "Dance integration checks")
    target_sources(DanceIntegrationTests PRIVATE Tests/IntegrationTests.cpp)
    target_include_directories(DanceIntegrationTests PRIVATE Source "${DANCE_VST3_SDK}")
    target_compile_definitions(DanceIntegrationTests PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_PLUGINHOST_VST3=1)
    target_link_libraries(DanceIntegrationTests PRIVATE DanceCompanion juce::juce_audio_utils)
    add_test(NAME DanceIntegrationTests COMMAND DanceIntegrationTests "${CMAKE_SOURCE_DIR}/validation" "$<TARGET_FILE:DanceCompanion_VST3>")
endif()
