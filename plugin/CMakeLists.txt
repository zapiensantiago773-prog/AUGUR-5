set(AUGUR_FORMATS VST3 Standalone)
if(APPLE)
    list(APPEND AUGUR_FORMATS AU)
endif()

# Manufacturer/plugin codes and bundle id identify the plugin inside every DAW
# (saved projects, presets, AU registry). Never change them after release.
juce_add_plugin(Augur5
    PRODUCT_NAME "AUGUR-5"
    COMPANY_NAME "TONAL LAB"
    COMPANY_COPYRIGHT "TONAL LAB"
    BUNDLE_ID "com.tonallab.augur5"
    VERSION ${PROJECT_VERSION}
    PLUGIN_MANUFACTURER_CODE Tnlb
    PLUGIN_CODE Au53
    FORMATS ${AUGUR_FORMATS}
    ICON_BIG resources/brand/augur5-app-icon.png
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    VST3_CATEGORIES Instrument Synth
    AU_MAIN_TYPE kAudioUnitType_MusicDevice
    COPY_PLUGIN_AFTER_BUILD FALSE
)

# JUCE writes the Windows resource file (the version Explorer and installers show) only when it is missing: when the
# configured version is not the one in it, remove it so the next build writes it again (1.8.0 shipped as 1.7.0 in the
# file properties before this, D-069).
set(AUGUR_RC_FILE "${CMAKE_CURRENT_BINARY_DIR}/Augur5_artefacts/JuceLibraryCode/Augur5_resources.rc")
if(EXISTS "${AUGUR_RC_FILE}")
    file(READ "${AUGUR_RC_FILE}" AUGUR_RC_TEXT)
    string(FIND "${AUGUR_RC_TEXT}" "\"FileVersion\",  \"${PROJECT_VERSION}\\0\"" AUGUR_RC_MATCH)
    if(AUGUR_RC_MATCH EQUAL -1)
        file(REMOVE "${AUGUR_RC_FILE}")
    endif()
endif()

# Embedded OFL fonts (licenses next to the files).
juce_add_binary_data(AugurBinary
    HEADER_NAME AugurBinary.h
    NAMESPACE AugurBinary
    SOURCES
        resources/fonts/Jost-Regular.ttf
        resources/fonts/Jost-Medium.ttf
        resources/fonts/Jost-Light.ttf
        resources/fonts/Michroma-Regular.ttf
        resources/fonts/JetBrainsMono-Medium.ttf
        resources/brand/tonal_lab/tonal-lab-logo-horizontal-light-bg.svg
        resources/brand/tonal_lab/tonal-lab-logo-stacked-light-bg.svg
        resources/brand/tonal_lab/tonal-lab-mark-brand-light-bg.svg
        resources/brand/tonal_lab/tonal-lab-logo-horizontal-dark-bg.svg
        resources/brand/tonal_lab/tonal-lab-logo-stacked-dark-bg.svg
        resources/brand/tonal_lab/tonal-lab-mark-brand.svg
        resources/knobs/knob_turret_white.png  # the knobs' bodies, modelled (augur_knob_lab assets, KnobArt.h)
        resources/knobs/knob_turret_dark.png
        resources/knobs/knob_turret_neon.png
        resources/knobs/knob_knurl_white.png
        resources/knobs/knob_knurl_dark.png
        resources/knobs/knob_knurl_neon.png
        resources/knobs/knob_skirt_white.png
        resources/knobs/knob_skirt_dark.png
        resources/knobs/knob_skirt_neon.png
        resources/knobs/key_white.png          # the keys, section plates, screws and fader caps (augur_knob_lab parts)
        resources/knobs/key_dark.png
        resources/knobs/key_neon.png
        resources/knobs/plate_white.png
        resources/knobs/plate_dark.png
        resources/knobs/plate_neon.png
        resources/knobs/screw_white.png
        resources/knobs/screw_dark.png
        resources/knobs/screw_neon.png
        resources/knobs/fader_white.png
        resources/knobs/fader_dark.png
        resources/knobs/fader_neon.png
        resources/knobs/cheek_white.png        # the case's cheeks, left then right (augur_knob_lab case)
        resources/knobs/cheek_dark.png
        resources/knobs/cheek_neon.png
)

# The processor, and the interface in plugin/spatial (WHITE, DARK and NEON themes; D-065).
set(AUGUR_PROCESSOR_SOURCES
    Parameters.h
    ParameterLayout.h
    ParameterLayout.cpp
    Presets.h
    Presets.cpp
    LegacyEffects.h
    LegacyEffects.cpp
    AudioTap.h
    AuguryModel.h
    AuguryModel.cpp
    PluginProcessor.h
    PluginProcessor.cpp
)
set(AUGUR_SPATIAL_SOURCES
    spatial/Look.h
    spatial/Look.cpp
    spatial/Controls.h
    spatial/Controls.cpp
    spatial/Screens.h
    spatial/Screens.cpp
    spatial/PageScreens.cpp
    spatial/Pages.h
    spatial/FxScreens.cpp
    spatial/AuguryScreens.cpp
    spatial/Panels.cpp
    spatial/SpatialEditor.h
    spatial/SpatialEditor.cpp
)

target_sources(Augur5 PRIVATE ${AUGUR_PROCESSOR_SOURCES} ${AUGUR_SPATIAL_SOURCES})

target_compile_definitions(Augur5 PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(Augur5
    PRIVATE
        augur_dsp
        AugurBinary
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)


# Factory library audit: a console app built from the same processor/preset sources, which plays every
# factory preset through the real processor and checks its level (see tools/preset_audit).
juce_add_console_app(augur_preset_audit PRODUCT_NAME "augur_preset_audit")
target_include_directories(augur_preset_audit PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_sources(augur_preset_audit PRIVATE
    ${CMAKE_SOURCE_DIR}/tools/preset_audit/main.cpp
    ${CMAKE_SOURCE_DIR}/tools/preset_audit/PackAnalysis.h
    ${CMAKE_SOURCE_DIR}/tools/preset_audit/InstrumentAudit.h
    ${CMAKE_SOURCE_DIR}/tools/preset_audit/InstrumentAudit.cpp
    ${CMAKE_SOURCE_DIR}/tools/preset_audit/ThreadCpu.h
    ${CMAKE_SOURCE_DIR}/tools/preset_audit/ThreadCpu.cpp
    ${AUGUR_PROCESSOR_SOURCES}
    ${AUGUR_SPATIAL_SOURCES}
)
target_compile_definitions(augur_preset_audit PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JucePlugin_Name="AUGUR-5"
    JucePlugin_VersionString="${PROJECT_VERSION}"
)
target_link_libraries(augur_preset_audit PRIVATE
    augur_dsp
    AugurBinary
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
)

# The interface's checks, run without a host: the layout of every tab in every theme (exit code = issues),
# snapshots, and the paint and horizon timings (see tools/spatial_check).
juce_add_console_app(augur_spatial_check PRODUCT_NAME "augur_spatial_check")
target_include_directories(augur_spatial_check PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_sources(augur_spatial_check PRIVATE
    ${CMAKE_SOURCE_DIR}/tools/spatial_check/main.cpp
    ${CMAKE_SOURCE_DIR}/tools/preset_audit/ThreadCpu.h
    ${CMAKE_SOURCE_DIR}/tools/preset_audit/ThreadCpu.cpp
    ${AUGUR_PROCESSOR_SOURCES}
    ${AUGUR_SPATIAL_SOURCES}
)
target_compile_definitions(augur_spatial_check PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JucePlugin_Name="AUGUR-5"
    JucePlugin_VersionString="${PROJECT_VERSION}"
)
target_link_libraries(augur_spatial_check PRIVATE
    augur_dsp
    AugurBinary
    juce::juce_audio_utils
    juce::juce_dsp
    juce::juce_recommended_config_flags
)
if(MSVC)
    target_compile_options(augur_spatial_check PRIVATE /utf-8)
endif()

# The modelled hardware: knobs, keys, plates and the case ray traced into the interface's pictures
# (tools/knob_lab, plugin/spatial/KnobArt.h). A look development tool: the plugin only reads its PNG files.
juce_add_console_app(augur_knob_lab PRODUCT_NAME "augur_knob_lab")
target_sources(augur_knob_lab PRIVATE ${CMAKE_SOURCE_DIR}/tools/knob_lab/main.cpp)
target_include_directories(augur_knob_lab PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/spatial)
target_compile_definitions(augur_knob_lab PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(augur_knob_lab PRIVATE juce::juce_graphics juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# The DAW session check: loads the built AUGUR-5.vst3 through JUCE's VST3 hosting, saves, closes, reopens and restores
# into a running instance (tools/host_check, D-071). Run it after building Augur5_VST3.
juce_add_console_app(augur_host_check PRODUCT_NAME "augur_host_check")
target_sources(augur_host_check PRIVATE ${CMAKE_SOURCE_DIR}/tools/host_check/main.cpp)
target_compile_definitions(augur_host_check PRIVATE
    JUCE_PLUGINHOST_VST3=1
    JUCE_MODAL_LOOPS_PERMITTED=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
)
target_link_libraries(augur_host_check PRIVATE
    juce::juce_audio_processors
    juce::juce_recommended_config_flags
)
