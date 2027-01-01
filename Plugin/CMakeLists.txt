juce_add_plugin(Noctuary
    COMPANY_NAME                "Rene Weller"
    BUNDLE_ID                   "com.reneweller.noctuary"
    IS_SYNTH                    TRUE
    NEEDS_MIDI_INPUT            TRUE
    NEEDS_MIDI_OUTPUT           TRUE    # the conductors' notes as they play (02.10.2026, NoteTap.h)
    IS_MIDI_EFFECT              FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD     FALSE
    PLUGIN_MANUFACTURER_CODE    Rnwl
    PLUGIN_CODE                 Noct
    FORMATS                     ${FAMILY_PLUGIN_FORMATS}   # VST3, Standalone; AU on macOS, LV2 on Linux (Family.cmake)
    LV2URI                      "https://github.com/reneweller-coding/Noctuary"
    VST3_CATEGORIES             Instrument Synth
    ICON_BIG                    "${CMAKE_CURRENT_SOURCE_DIR}/../docs/logo-256.png"
    ICON_SMALL                  "${CMAKE_CURRENT_SOURCE_DIR}/../docs/logo-64.png"
    VERSION                     ${PROJECT_VERSION}
    PRODUCT_NAME                "Noctuary")

target_sources(Noctuary PRIVATE
    PluginProcessor.cpp
    PluginEditor.cpp
    EditorViews.cpp
    EditorSpectrum.cpp
    EditorMatrix.cpp
    EditorModStrip.cpp
    EditorBrowse.cpp
    EditorDrag.cpp
    EditorPopOut.cpp
    PopOutOwner.cpp
    PresetPicker.cpp
    JourneyTimeline.cpp
    NoctuaryLookAndFeel.cpp Frame.cpp LinkClock.cpp Jam.cpp NightDesk.cpp Tape.cpp ScoreCues.cpp AudioStart.cpp)

target_compile_definitions(Noctuary PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0)
# ASIO in the standalone's audio dialog (Windows, 15.10.2026, as Empyrean): the Steinberg ASIO SDK under its GPLv3 option
# (since 29.10.2025), which goes with this program's AGPLv3. The SDK Steinberg publishes, where it lies beside the
# repositories (_Sources/ASIO-SDK/ASIOSDK, from https://www.steinberg.net/asiosdk); else the same headers JUCE carries.
if(WIN32)
    set(FAMILY_ASIO_SDK "${CMAKE_SOURCE_DIR}/../_Sources/ASIO-SDK/ASIOSDK/common" CACHE PATH "the ASIO SDK's common folder")
    target_compile_definitions(Noctuary PUBLIC JUCE_ASIO=1)
    if(EXISTS "${FAMILY_ASIO_SDK}/iasiodrv.h")
        target_compile_definitions(Noctuary PUBLIC JUCE_ASIO_USE_EXTERNAL_SDK=1)
        target_include_directories(Noctuary PUBLIC "${FAMILY_ASIO_SDK}")
        message(STATUS "Noctuary: ASIO from ${FAMILY_ASIO_SDK}")
    else()
        message(STATUS "Noctuary: ASIO from JUCE's copy of the SDK's headers")
    endif()
endif()

target_link_libraries(Noctuary
    PRIVATE
        NoctuaryCore
        juce::juce_audio_utils
        juce::juce_osc
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# Into bin/<preset> after every build (cmake/Family.cmake, 01.10.2026): the standalone and the VST3 bundle.
family_bin(Noctuary_Standalone)
family_bin(Noctuary_VST3 VST3)

family_link(Noctuary)   # Ableton Link in the standalone (cmake/Family.cmake, 02.10.2026)
