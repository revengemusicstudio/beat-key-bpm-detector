#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

class BeatKeyBpmDetectorEditor : public juce::AudioProcessorEditor,
                                 private juce::Timer
{
public:
    BeatKeyBpmDetectorEditor (BeatKeyBpmDetectorProcessor&);
    ~BeatKeyBpmDetectorEditor() override = default;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    BeatKeyBpmDetectorProcessor& processor;
    juce::TextButton resetButton { "Reset" };
    juce::TextButton holdButton { "Hold" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BeatKeyBpmDetectorEditor)
};
