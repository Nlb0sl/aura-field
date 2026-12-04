cmake_minimum_required(VERSION 3.22)

project(AuraField VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# -----------------------------------------------------------------------------
# Build Options
# -----------------------------------------------------------------------------
# Keep OFF by default so the core build uses only MIT-clean / JUCE-native DSP
# (no GPL-3.0 dependencies). Turn ON if you want to link adamstark/Gist and
# adamstark/Chord-Detector-and-Chromagram directly via FetchContent (GPL-3.0).
option(AURA_USE_GPL_ANALYZERS "Use adamstark/Gist and Chord-Detector (GPL-3.0) instead of built-in MIT DSP" OFF)
option(AURA_BUILD_TESTS "Build the sender integration tests" OFF)

# Build Standalone + VST3 (+ AU on macOS)
if(APPLE)
    set(AURA_PLUGIN_FORMATS VST3 AU Standalone)
    set(AURA_SENDER_FORMATS VST3 AU)
else()
    set(AURA_PLUGIN_FORMATS VST3 Standalone)
    set(AURA_SENDER_FORMATS VST3)
endif()

include(FetchContent)

# -----------------------------------------------------------------------------
# JUCE 8
# -----------------------------------------------------------------------------
if(DEFINED JUCE_DIR AND EXISTS "${JUCE_DIR}/CMakeLists.txt")
    add_subdirectory("${JUCE_DIR}" JUCE)
else()
    FetchContent_Declare(
        JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG        8.0.4
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(JUCE)
endif()

# -----------------------------------------------------------------------------
# Optional GPL-3.0 Audio Analysis Libraries (Adam Stark)
# -----------------------------------------------------------------------------
if(AURA_USE_GPL_ANALYZERS)
    FetchContent_Declare(
        Gist
        GIT_REPOSITORY https://github.com/adamstark/Gist.git
        GIT_TAG        master
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(Gist)

    FetchContent_Declare(
        ChordDetector
        GIT_REPOSITORY https://github.com/adamstark/Chord-Detector-and-Chromagram.git
        GIT_TAG        master
        GIT_SHALLOW    TRUE
    )
    FetchContent_MakeAvailable(ChordDetector)
endif()

# -----------------------------------------------------------------------------
# Plugin Target
# -----------------------------------------------------------------------------
juce_add_plugin(AuraField
    COMPANY_NAME "AuraFieldAudio"
    COMPANY_WEBSITE "https://github.com/nlb0sl/aura-field"
    BUNDLE_ID "com.aurafield.aurafield"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE AuFd
    PLUGIN_CODE AuFl
    FORMATS ${AURA_PLUGIN_FORMATS}
    PRODUCT_NAME "AURA FIELD"
    NEEDS_WEB_BROWSER TRUE
    NEEDS_WEBVIEW2 TRUE
)

juce_generate_juce_header(AuraField)

juce_add_plugin(AuraFieldSender
    COMPANY_NAME "AuraFieldAudio"
    COMPANY_WEBSITE "https://github.com/nlb0sl/aura-field"
    BUNDLE_ID "com.aurafield.sender"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE
    PLUGIN_MANUFACTURER_CODE AuFd
    PLUGIN_CODE AuFs
    FORMATS ${AURA_SENDER_FORMATS}
    PRODUCT_NAME "AURA FIELD Sender"
)
juce_generate_juce_header(AuraFieldSender)

# -----------------------------------------------------------------------------
# Embedded Web UI
# -----------------------------------------------------------------------------
juce_add_binary_data(AuraFieldAssets
    SOURCES
        Resources/ui/index.html
        Resources/ui/style.css
        Resources/ui/field.js
        Resources/ui/app.js
)

# -----------------------------------------------------------------------------
# C++ Sources
# -----------------------------------------------------------------------------
target_sources(AuraField
    PRIVATE
        Source/PluginProcessor.cpp
        Source/PluginProcessor.h
        Source/PluginEditor.cpp
        Source/PluginEditor.h
        Source/AnalyzerEngine.cpp
        Source/AnalyzerEngine.h
        Source/SenderLink.cpp
        Source/SenderLink.h
        Source/SenderReceiver.cpp
        Source/SenderReceiver.h
        Source/SpatialGrid.h
)

target_sources(AuraFieldSender PRIVATE
    Source/SenderFactory.cpp
    Source/SenderProcessor.cpp
    Source/SenderProcessor.h
    Source/SenderLink.cpp
    Source/SenderLink.h
    Source/SenderPublisher.cpp
    Source/SenderPublisher.h
    Source/SpatialGrid.h
)
target_compile_definitions(AuraFieldSender PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(AuraFieldSender PRIVATE
    juce::juce_audio_processors
    juce::juce_dsp
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)
if(APPLE)
    # JUCE lists system frameworks for all GUI modules, even with the web view disabled.
    target_link_options(AuraFieldSender INTERFACE "LINKER:-dead_strip_dylibs")
endif()

target_include_directories(AuraField
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/Source
)

if(AURA_USE_GPL_ANALYZERS)
    target_include_directories(AuraField
        PRIVATE
            ${gist_SOURCE_DIR}/src
            ${chorddetector_SOURCE_DIR}/src
    )
    target_compile_definitions(AuraField PRIVATE AURA_USE_GPL_ANALYZERS=1)
else()
    target_compile_definitions(AuraField PRIVATE AURA_USE_GPL_ANALYZERS=0)
endif()

# -----------------------------------------------------------------------------
# Compile Definitions
# -----------------------------------------------------------------------------
target_compile_definitions(AuraField
    PUBLIC
        JUCE_WEB_BROWSER=1
        JUCE_USE_CURL=0
        JUCE_VST3_CAN_REPLACE_VST2=0
        JUCE_DISPLAY_SPLASH_SCREEN=0
)

# -----------------------------------------------------------------------------
# Link Libraries
# -----------------------------------------------------------------------------
target_link_libraries(AuraField
    PRIVATE
        AuraFieldAssets
        juce::juce_audio_basics
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_audio_plugin_client
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_core
        juce::juce_data_structures
        juce::juce_dsp
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

if(AURA_BUILD_TESTS)
    enable_testing()
    add_executable(AuraFieldSenderTests
        tests/SenderOverlapTests.cpp
        Source/SenderProcessor.cpp
        Source/SenderPublisher.cpp
    )
    target_include_directories(AuraFieldSenderTests PRIVATE "$<TARGET_PROPERTY:AuraField,INCLUDE_DIRECTORIES>")
    target_compile_definitions(AuraFieldSenderTests PRIVATE "$<TARGET_PROPERTY:AuraField,COMPILE_DEFINITIONS>")
    target_link_libraries(AuraFieldSenderTests PRIVATE AuraField)
    add_test(NAME aura_sender_overlap COMMAND AuraFieldSenderTests)
endif()
