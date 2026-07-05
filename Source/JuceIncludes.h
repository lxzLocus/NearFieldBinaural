#pragma once

// Include JUCE modules directly instead of the generated JuceHeader.h.
// This avoids a build-ordering race between juce_generate_juce_header and the
// source compiles, and is the approach JUCE recommends for CMake projects.

#include <juce_core/juce_core.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <juce_gui_basics/juce_gui_basics.h>
