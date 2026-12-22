cmake_minimum_required(VERSION 3.22)
project(DeepFilterDenoise VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "")

add_subdirectory(third_party/JUCE)

# Avid AAX SDK (from my.avid.com; not redistributed: unzip into third_party/aax)
set(AAX_SDK ${CMAKE_SOURCE_DIR}/third_party/aax/aax-sdk-2-10-0)
if(EXISTS ${AAX_SDK}/Interfaces)
    juce_set_aax_sdk_path(${AAX_SDK})
    set(DF_FORMATS AU VST3 AAX)
else()
    set(DF_FORMATS AU VST3)
endif()

# DeepFilterNet (Rust) through our small C wrapper: built by build.sh with cargo
set(DFWRAP_LIB ${CMAKE_SOURCE_DIR}/rust/dfwrap/target/universal/libdfwrap.a)

juce_add_plugin(DeepFilterDenoise
    COMPANY_NAME "Keith Tunney"
    PLUGIN_MANUFACTURER_CODE Ktny
    PLUGIN_CODE Dfn3
    FORMATS ${DF_FORMATS}
    AAX_IDENTIFIER com.keithtunney.deepfilterdenoise
    AAX_CATEGORY AAX_ePlugInCategory_NoiseReduction
    # unsigned AAX only loads in the Pro Tools Developer build: keep it in the build folder, not the system plug-ins folder
    AAX_COPY_DIR ${CMAKE_BINARY_DIR}/aax-unsigned
    PRODUCT_NAME "DeepFilter Denoise"
    BUNDLE_ID com.keithtunney.deepfilterdenoise
    AU_MAIN_TYPE kAudioUnitType_Effect
    VST3_CATEGORIES Fx Restoration
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    COPY_PLUGIN_AFTER_BUILD TRUE)

target_sources(DeepFilterDenoise PRIVATE src/PluginProcessor.cpp src/PluginEditor.cpp)
target_compile_definitions(DeepFilterDenoise PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_DISPLAY_SPLASH_SCREEN=0)
target_link_libraries(DeepFilterDenoise
    PRIVATE juce::juce_audio_utils juce::juce_dsp ${DFWRAP_LIB} "-framework Security" "-framework CoreFoundation"
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags juce::juce_recommended_warning_flags)
