# Elixir: VST3 drum synthesizer (sound engine ported from the GPL-3.0 LXR-02 firmware).
# Elixir is GPL-3.0; JUCE is used under its open-source (AGPLv3) licence option.
cmake_minimum_required(VERSION 3.22)

project(Elixir VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Build the Visual C++ runtime into the plugin, so it loads on PCs without the VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

# --- JUCE, downloaded automatically the first time you configure -------------
include(FetchContent)
set(FETCHCONTENT_UPDATES_DISCONNECTED ON)   # don't re-check GitHub on every configure
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG        8.0.17-security
    GIT_SHALLOW    TRUE
    GIT_PROGRESS   TRUE
)
FetchContent_MakeAvailable(JUCE)

# --- The plugin ---------------------------------------------------------------
juce_add_plugin(Elixir
    PRODUCT_NAME             "Elixir"
    COMPANY_NAME             "Elixir"
    BUNDLE_ID                "com.elixir.drumsynth"
    PLUGIN_MANUFACTURER_CODE Elxr
    PLUGIN_CODE              Exr1
    FORMATS                  VST3 Standalone
    IS_SYNTH                 TRUE
    NEEDS_MIDI_INPUT         TRUE
    NEEDS_MIDI_OUTPUT        FALSE
    IS_MIDI_EFFECT           FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES          Instrument Drum
    ICON_BIG                 "${CMAKE_CURRENT_SOURCE_DIR}/assets/elixir-icon.svg"
    COPY_PLUGIN_AFTER_BUILD  FALSE
)

juce_add_binary_data(ElixirAssets
    SOURCES assets/elixir-icon.svg
)

target_sources(Elixir PRIVATE
    src/plugin/PluginProcessor.cpp
    src/ui/PluginEditor.cpp
)

target_include_directories(Elixir PRIVATE src)

target_compile_definitions(Elixir PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
)

target_link_libraries(Elixir
    PRIVATE
        ElixirAssets
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)
