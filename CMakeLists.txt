cmake_minimum_required(VERSION 3.22)

project(ModFXPro VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Local JUCE checkout is used when JUCE_PATH is supplied; otherwise JUCE is fetched.
set(JUCE_PATH "" CACHE PATH "Path to an existing JUCE checkout")
if(JUCE_PATH)
    message(STATUS "ModFX: using local JUCE at ${JUCE_PATH}")
    add_subdirectory("${JUCE_PATH}" JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        9.0.4
        GIT_SHALLOW    TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_binary_data(MFXAssets
    NAMESPACE MFXAssets
    SOURCES
        Assets/Fonts/BarlowCondensed-Medium.ttf
        Assets/Fonts/BarlowCondensed-SemiBold.ttf
        Assets/Fonts/BarlowCondensed-Bold.ttf
        Assets/Fonts/IBMPlexMono-Medium.ttf
        Assets/Fonts/IBMPlexMono-SemiBold.ttf)

set(MFX_CORE_SOURCES
    Source/PluginProcessor.cpp
    Source/PluginProcessor.h
    Source/dsp/Params.h
    Source/dsp/DspCore.h
    Source/dsp/Effects.h
    Source/dsp/Effects.cpp
    Source/dsp/GlitchEngine.h
    Source/dsp/FxChain.h
    Source/dsp/Presets.h)

juce_add_plugin(ModFX
    COMPANY_NAME "Moddy Audio"
    COMPANY_COPYRIGHT "Copyright (c) 2026 Moddy Audio"
    BUNDLE_ID "net.moddys.modfxpro"
    PLUGIN_MANUFACTURER_CODE Mddy
    PLUGIN_CODE MfxP
    FORMATS VST3 Standalone
    PRODUCT_NAME "ModFX Pro"
    DESCRIPTION "Tempo-synced glitch engine and reorderable six-slot FX rack"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    # JUCE prepends "Fx" itself; listing Fx here produced "Fx, Fx, Modulation" in the bundle's moduleinfo.json.
    VST3_CATEGORIES "Modulation|Distortion"
    COMPANY_WEBSITE "https://moddys.net/modfx/"
    COMPANY_EMAIL "admin@moddys.net"
    VST3_AUTO_MANIFEST TRUE
    C_BUNDLE_ID "net.moddys.modfxpro"
    VST3_COPYRIGHT "Copyright (c) 2026 Moddy Audio"
    VST3_HAS_DYNAMIC_AUTOMATION FALSE
    # juceaide rasterises these PNGs into the exe/VST3 .ico; Assets/icon.ico is the
    # ready-made multi-size icon for the installer and the desktop shortcut.
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/icon-256.png"
    ICON_SMALL "${CMAKE_CURRENT_SOURCE_DIR}/Assets/icon-32.png")

target_sources(ModFX PRIVATE
    ${MFX_CORE_SOURCES}
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/ui/Theme.h
    Source/ui/Theme.cpp
    Source/ui/Widgets.h
    Source/ui/Widgets.cpp
    Source/ui/SequencerView.cpp
    Source/ui/Panels.h
    Source/ui/Panels.cpp)

target_compile_definitions(ModFX
    PUBLIC
        JUCE_WEB_BROWSER=0
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0

        # JUCE 9 otherwise exposes 16x130 = 2080 "MIDI CC c|i" parameters to every
        # VST3 host (REAPER listed 2188 params). MIDI CC is handled natively by the
        # plugin's CC learn, so keep the host parameter list to the real controls.
        JUCE_VST3_EMULATE_MIDI_CC_WITH_PARAMETERS=0
        JUCE_REPORT_APP_USAGE=0
        DONT_SET_USING_JUCE_NAMESPACE=1
        MFX_VERSION="${PROJECT_VERSION}"
    INTERFACE
        JUCE_PLUGINHOST_VST3=0)

target_link_libraries(ModFX
    PRIVATE
        MFXAssets
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_audio_processors
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags)

if(MSVC)
    target_compile_options(ModFX PRIVATE /MP /W3 /Gy /Oi /favor:blend /utf-8)
    target_link_options(ModFX PRIVATE /OPT:REF /OPT:ICF)
endif()

# ---------------------------------------------------------------------------
# Themed standalone window: a custom JUCEApplication replaces the stock
# StandaloneFilterWindow chrome (title bar, mute notice strip). The standalone
# wrapper is compiled into both the shared code target and the standalone exe,
# so the flag goes on both; the VST3 build is unaffected.
# ---------------------------------------------------------------------------
if(TARGET ModFX_Standalone)
    target_compile_definitions(ModFX PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
    target_compile_definitions(ModFX_Standalone PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
    target_sources(ModFX_Standalone PRIVATE Source/Standalone/StandaloneApp.cpp)
endif()

# ---------------------------------------------------------------------------
# Headless test harness (shares the processor + DSP sources, no editor)
# ---------------------------------------------------------------------------
juce_add_console_app(ModFXTests PRODUCT_NAME "ModFXTests")
target_sources(ModFXTests PRIVATE
    Source/Tests/TestMain.cpp
    ${MFX_CORE_SOURCES})
target_include_directories(ModFXTests PRIVATE Source)
target_compile_definitions(ModFXTests PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=1
    MFX_TEST_HARNESS=1
    DONT_SET_USING_JUCE_NAMESPACE=1
    MFX_VERSION="${PROJECT_VERSION}")
target_link_libraries(ModFXTests PRIVATE
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_audio_processors)
if(MSVC)
    target_compile_options(ModFXTests PRIVATE /MP /W3 /utf-8)
endif()

# ---------------------------------------------------------------------------
# Off-screen GUI snapshot renderer (never creates a window on the desktop)
# ---------------------------------------------------------------------------
juce_add_console_app(ModFXSnap PRODUCT_NAME "ModFXSnap")
target_sources(ModFXSnap PRIVATE
    Source/Tests/SnapMain.cpp
    ${MFX_CORE_SOURCES}
    Source/PluginEditor.cpp
    Source/PluginEditor.h
    Source/ui/Theme.cpp
    Source/ui/Widgets.cpp
    Source/ui/SequencerView.cpp
    Source/ui/Panels.cpp)
target_include_directories(ModFXSnap PRIVATE Source)
target_compile_definitions(ModFXSnap PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_STANDALONE_APPLICATION=1
    MFX_TEST_HARNESS=1
    DONT_SET_USING_JUCE_NAMESPACE=1
    MFX_VERSION="${PROJECT_VERSION}")
target_link_libraries(ModFXSnap PRIVATE
    MFXAssets
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_audio_processors
    juce::juce_gui_basics)
if(MSVC)
    target_compile_options(ModFXSnap PRIVATE /MP /W3 /utf-8)
    target_link_options(ModFXSnap PRIVATE /OPT:REF /OPT:ICF)
endif()
