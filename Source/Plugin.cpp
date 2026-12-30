#include "PluginEditor.h"
juce::AudioProcessorEditor* VozProcessor::createEditor() { return new VozEditor (*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VozProcessor(); }
