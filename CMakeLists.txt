# Dzira (formerly "Elixir"): VST3 drum synthesizer (sound engine ported from the GPL-3.0 LXR-02 firmware).
# The CMake target and code names stay "Elixir"; the product is called Dzira. Dzira is GPL-3.0; JUCE is used under its open-source (AGPLv3) licence option.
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

# --- Sound engine (ported LXR-02 DSP, no JUCE dependency) ----------------------
set(ELIXIR_ENGINE_SOURCES
    src/engine/Tables.cpp
    src/engine/Oscillator.cpp
    src/engine/ResonantFilter.cpp
    src/engine/DrumVoice.cpp
    src/engine/OtherVoices.cpp
    src/engine/SoundEngine.cpp
    src/engine/RateAdapter.cpp
    src/engine/FxBus.cpp
)

add_library(elixir_engine STATIC ${ELIXIR_ENGINE_SOURCES})
target_include_directories(elixir_engine PUBLIC src)
set_target_properties(elixir_engine PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Comparison tool: renders tools/reference/cases.txt with the port (see tools/reference/README.md)
add_executable(elixir_render tools/render/elixir_render.cpp ${ELIXIR_ENGINE_SOURCES})
target_include_directories(elixir_render PRIVATE src)
target_compile_definitions(elixir_render PRIVATE ELIXIR_EMULATE_X86_CASTS=1)

# Sequencer timing tests (pretend DAW: play, loop, jitter, late keys). Run build/Release/elixir_seqtest.exe
add_executable(elixir_seqtest tools/seqtest/seqtest.cpp)
target_include_directories(elixir_seqtest PRIVATE src)

# --- The plugin ---------------------------------------------------------------
juce_add_plugin(Elixir
    PRODUCT_NAME             "Dzira"
    COMPANY_NAME             "Dzira"
    BUNDLE_ID                "com.elixir.drumsynth"
    PLUGIN_MANUFACTURER_CODE Elxr
    PLUGIN_CODE              Exr1                       # kept from "Elixir" so saved projects still load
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

# starter kits and pattern sets (assets/factory, made by elixir_factory), copied to Documents/Dzira on first use
file(GLOB FACTORY_FILES RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS
     assets/factory/Kits/*.SND assets/factory/Patterns/*.dzpat)

juce_add_binary_data(ElixirAssets
    SOURCES
        assets/elixir-icon.svg
        assets/fonts/SpaceGrotesk-Bold.ttf
        assets/fonts/Inter-Regular.otf
        assets/fonts/Inter-SemiBold.otf
        assets/fonts/Inter-Bold.otf
        assets/fonts/JetBrainsMono-Regular.ttf
        assets/fonts/JetBrainsMono-SemiBold.ttf
        ${FACTORY_FILES}
)

target_sources(Elixir PRIVATE
    src/plugin/Parameters.cpp
    src/plugin/PluginProcessor.cpp
    src/ui/PluginEditor.cpp
    src/ui/GridView.cpp
    src/ui/PanelView.cpp
    src/plugin/PanelModel.cpp
    src/plugin/MidiLearn.cpp
    src/ui/Theme.cpp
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
        elixir_engine
        ElixirAssets
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

# MIDI Learn test: loads the plugin like a host and sends it CCs. Run build/Release/elixir_learntest.exe
add_executable(elixir_learntest tools/learntest/learntest.cpp)
target_include_directories(elixir_learntest PRIVATE src)
target_link_libraries(elixir_learntest PRIVATE Elixir juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)
target_compile_definitions(elixir_learntest PRIVATE JUCE_STANDALONE_APPLICATION=0)

# LFO check through the whole plugin (PANEL LFO page -> parameters -> sound). Run build/Release/elixir_lfotest.exe
add_executable(elixir_lfotest tools/lfotest/lfotest.cpp)
target_include_directories(elixir_lfotest PRIVATE src)
target_link_libraries(elixir_lfotest PRIVATE Elixir juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)
target_compile_definitions(elixir_lfotest PRIVATE JUCE_STANDALONE_APPLICATION=0)

# Kits / presets / morph checks. Run build/Release/elixir_kittest.exe
add_executable(elixir_kittest tools/kittest/kittest.cpp)
target_include_directories(elixir_kittest PRIVATE src)
target_link_libraries(elixir_kittest PRIVATE Elixir juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)
target_compile_definitions(elixir_kittest PRIVATE JUCE_STANDALONE_APPLICATION=0)

# FX bus comparison against the firmware (tools/reference/compare_fx.py)
add_executable(elixir_fxrender tools/render/fx_render.cpp src/engine/FxBus.cpp src/engine/Oscillator.cpp src/engine/Tables.cpp)
target_include_directories(elixir_fxrender PRIVATE src)
target_compile_definitions(elixir_fxrender PRIVATE ELIXIR_EMULATE_X86_CASTS=1)

# Off-screen screenshots of PANEL and GRID: build/Release/elixir_uishot.exe <folder>
add_executable(elixir_uishot tools/uishot/uishot.cpp)
target_include_directories(elixir_uishot PRIVATE src)
target_link_libraries(elixir_uishot PRIVATE Elixir juce::juce_audio_utils juce::juce_dsp
    juce::juce_recommended_config_flags)
target_compile_definitions(elixir_uishot PRIVATE JUCE_STANDALONE_APPLICATION=0)

# Factory kits / pattern sets generator (assets/factory): build/Release/elixir_factory.exe
add_executable(elixir_factory tools/factory/make_factory.cpp)
target_include_directories(elixir_factory PRIVATE src)
target_link_libraries(elixir_factory PRIVATE Elixir juce::juce_audio_utils juce::juce_audio_formats juce::juce_dsp
    juce::juce_recommended_config_flags)
target_compile_definitions(elixir_factory PRIVATE JUCE_STANDALONE_APPLICATION=0)
