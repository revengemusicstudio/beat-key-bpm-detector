#include "PluginEditor.h"

BeatKeyBpmDetectorEditor::BeatKeyBpmDetectorEditor (BeatKeyBpmDetectorProcessor& p)
    : AudioProcessorEditor (&p), processor (p)
{
    setSize (360, 220);

    addAndMakeVisible (resetButton);
    resetButton.onClick = [this] { processor.resetAnalysis(); };

    addAndMakeVisible (holdButton);
    holdButton.setClickingTogglesState (true);
    holdButton.onClick = [this] {
        bool held = holdButton.getToggleState();
        processor.isHold.store (held);
        holdButton.setButtonText (held ? "Locked" : "Hold");
    };

    startTimerHz (10);
}

void BeatKeyBpmDetectorEditor::timerCallback()
{
    repaint();
}

void BeatKeyBpmDetectorEditor::paint (juce::Graphics& g)
{
    g.fillAll (juce::Colour (0xff16181d));

    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    g.drawText ("BEAT KEY & BPM DETECTOR", 0, 14, getWidth(), 24, juce::Justification::centred);

    static const char* noteNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    int keyIdx = processor.detectedKeyIndex.load();
    bool isMin = processor.detectedIsMinor.load();
    float bpm = processor.detectedBpm.load();
    float conf = processor.detectedConfidence.load();

    juce::String keyText = (keyIdx >= 0) ? (juce::String (noteNames[keyIdx]) + (isMin ? " Minor" : " Major")) : "Listening...";
    juce::String bpmText = (bpm > 1.0f) ? juce::String (std::round (bpm), 0) + " BPM" : "-- BPM";

    g.setColour (juce::Colour (0xff4de1ff));
    g.setFont (juce::FontOptions (34.0f, juce::Font::bold));
    g.drawText (keyText, 0, 56, getWidth(), 44, juce::Justification::centred);

    g.setColour (juce::Colour (0xffffd166));
    g.setFont (juce::FontOptions (26.0f, juce::Font::bold));
    g.drawText (bpmText, 0, 106, getWidth(), 34, juce::Justification::centred);

    g.setColour (juce::Colours::lightgrey);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("Confidence: " + juce::String (conf, 0) + "%", 0, 142, getWidth(), 20, juce::Justification::centred);
}

void BeatKeyBpmDetectorEditor::resized()
{
    resetButton.setBounds (70, 174, 100, 32);
    holdButton.setBounds (190, 174, 100, 32);
}
