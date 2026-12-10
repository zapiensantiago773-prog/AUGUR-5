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
)

target_sources(Augur5 PRIVATE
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
    PluginEditor.h
    PluginEditor.cpp
    gui/Theme.h
    gui/Theme.cpp
    gui/AugurLookAndFeel.h
    gui/AugurLookAndFeel.cpp
    gui/Widgets.h
    gui/Widgets.cpp
    gui/Displays.h
    gui/Displays.cpp
    gui/Horizon.h
    gui/Horizon.cpp
    gui/FxPage.h
    gui/FxPage.cpp
    gui/Overlays.h
    gui/Overlays.cpp
    gui/AuguryPage.h
    gui/AuguryPage.cpp
)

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
    ${CMAKE_SOURCE_DIR}/tools/preset_audit/ThreadCpu.h
    ${CMAKE_SOURCE_DIR}/tools/preset_audit/ThreadCpu.cpp
    PluginProcessor.cpp
    ParameterLayout.cpp
    Presets.cpp
    LegacyEffects.h
    LegacyEffects.cpp
    AuguryModel.cpp
    PluginEditor.cpp
    gui/Theme.cpp
    gui/AugurLookAndFeel.cpp
    gui/Widgets.cpp
    gui/Displays.cpp
    gui/Horizon.cpp
    gui/FxPage.cpp
    gui/Overlays.cpp
    gui/AuguryPage.cpp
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

# AUGUR-5 SPATIAL: a separate preview plugin built from the same engine, processor and presets, with the 3D,
# light-emitting interface in plugin/spatial (WHITE, DARK and NEON themes). Its own plugin code and bundle id, so it
# installs beside AUGUR-5 and never replaces it or the sessions that use it.
juce_add_plugin(Augur5Spatial
    PRODUCT_NAME "AUGUR-5 SPATIAL"
    COMPANY_NAME "TONAL LAB"
    COMPANY_COPYRIGHT "TONAL LAB"
    BUNDLE_ID "com.tonallab.augur5spatial"
    VERSION ${PROJECT_VERSION}
    PLUGIN_MANUFACTURER_CODE Tnlb
    PLUGIN_CODE Au5s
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

target_sources(Augur5Spatial PRIVATE ${AUGUR_PROCESSOR_SOURCES} ${AUGUR_SPATIAL_SOURCES})

target_compile_definitions(Augur5Spatial PUBLIC
    AUGUR_SPATIAL=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
)

target_link_libraries(Augur5Spatial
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

# The SPATIAL interface's checks, run without a host: the layout of every tab in every theme (exit code = issues),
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
    AUGUR_SPATIAL=1
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_MODAL_LOOPS_PERMITTED=1
    JucePlugin_Name="AUGUR-5 SPATIAL"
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
