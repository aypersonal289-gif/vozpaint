cmake_minimum_required(VERSION 3.22)
project(VOZPAINT VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(VOZPAINT PRODUCT_NAME "VOZPAINT" COMPANY_NAME "AdrianMusic"
  PLUGIN_MANUFACTURER_CODE Admu PLUGIN_CODE Vzpt FORMATS VST3
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE)
target_sources(VOZPAINT PRIVATE Source/Plugin.cpp)
target_compile_definitions(VOZPAINT PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(VOZPAINT PRIVATE juce::juce_audio_utils juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)
