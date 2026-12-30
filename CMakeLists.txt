cmake_minimum_required(VERSION 3.22)

project(AYDINDraw VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(APPLE)
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "Minimum macOS deployment version")
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Build universal macOS binaries")
    set(AYDIN_PLUGIN_FORMATS AU VST3 Standalone)
else()
    set(AYDIN_PLUGIN_FORMATS VST3 Standalone)
endif()

add_subdirectory(third_party/JUCE)

juce_add_plugin(AYDINDraw
    VERSION 1.0.0
    COMPANY_NAME "AYDIN Audio"
    BUNDLE_ID "com.aydinaudio.aydindraw"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE Aydn
    PLUGIN_CODE Adrw
    FORMATS ${AYDIN_PLUGIN_FORMATS}
    PRODUCT_NAME "AYDIN Draw"
    VST3_CATEGORIES "Fx" "Delay" "Pitch Shift" "Modulation"
    AU_MAIN_TYPE kAudioUnitType_Effect
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT "AYDIN Draw needs microphone/audio input permission for standalone capture."
)

juce_generate_juce_header(AYDINDraw)

target_sources(AYDINDraw
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginEditor.cpp
        Source/UI/WaveformCanvas.cpp
)

target_include_directories(AYDINDraw
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Source
)

target_compile_definitions(AYDINDraw
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
        JUCE_MODAL_LOOPS_PERMITTED=0
        NOMINMAX
)

if(MSVC)
    target_compile_options(AYDINDraw PRIVATE /utf-8 /bigobj)
endif()

target_link_libraries(AYDINDraw
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
