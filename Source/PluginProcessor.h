#pragma once
#include <JuceHeader.h>
#include <atomic>
#include <vector>

class BeatKeyBpmDetectorProcessor : public juce::AudioProcessor,
                                    private juce::Thread
{
public:
    BeatKeyBpmDetectorProcessor();
    ~BeatKeyBpmDetectorProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Beat Key BPM"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    // Kết quả gửi ra giao diện (UI)
    std::atomic<float> detectedBpm { 0.0f };
    std::atomic<int> detectedKeyIndex { -1 }; // 0..11 (C..B), -1 = chưa có
    std::atomic<bool> detectedIsMinor { false };
    std::atomic<float> detectedConfidence { 0.0f };
    std::atomic<bool> isHold { false };

    void resetAnalysis();

private:
    void run() override;
    void analyzeAudio (const std::vector<float>& audio, double sampleRate);

    static constexpr int maxBufferSeconds = 12;
    juce::AbstractFifo fifo { 48000 * maxBufferSeconds };
    std::vector<float> ringBuffer;
    std::atomic<double> currentSampleRate { 44100.0 };
    std::atomic<bool> needReset { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BeatKeyBpmDetectorProcessor)
};
