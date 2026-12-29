#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <cmath>
#include <numeric>
#include <algorithm>

BeatKeyBpmDetectorProcessor::BeatKeyBpmDetectorProcessor()
    : AudioProcessor (BusesProperties()
                      .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                      .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      Thread ("AnalyzerThread")
{
    ringBuffer.resize (48000 * maxBufferSeconds, 0.0f);
    startThread();
}

BeatKeyBpmDetectorProcessor::~BeatKeyBpmDetectorProcessor()
{
    stopThread (2000);
}

void BeatKeyBpmDetectorProcessor::prepareToPlay (double sampleRate, int)
{
    currentSampleRate.store (sampleRate);
    int newSize = static_cast<int> (sampleRate * maxBufferSeconds);
    ringBuffer.assign (newSize, 0.0f);
    fifo.setTotalSize (newSize);
    fifo.reset();
}

void BeatKeyBpmDetectorProcessor::releaseResources() {}

bool BeatKeyBpmDetectorProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::mono()
        || layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void BeatKeyBpmDetectorProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    if (isHold.load()) return;

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numChannels == 0 || numSamples == 0) return;

    int start1, size1, start2, size2;
    fifo.prepareToWrite (numSamples, start1, size1, start2, size2);

    auto* left = buffer.getReadPointer (0);
    auto* right = numChannels > 1 ? buffer.getReadPointer (1) : left;

    for (int i = 0; i < size1; ++i)
        ringBuffer[start1 + i] = 0.5f * (left[i] + right[i]);

    for (int i = 0; i < size2; ++i)
        ringBuffer[start2 + i] = 0.5f * (left[size1 + i] + right[size1 + i]);

    fifo.finishedWrite (size1 + size2);
}

void BeatKeyBpmDetectorProcessor::resetAnalysis()
{
    needReset.store (true);
    detectedBpm.store (0.0f);
    detectedKeyIndex.store (-1);
    detectedConfidence.store (0.0f);
}

void BeatKeyBpmDetectorProcessor::run()
{
    std::vector<float> snapshot;

    while (! threadShouldExit())
    {
        if (needReset.exchange (false))
        {
            fifo.reset();
            snapshot.clear();
        }

        const int ready = fifo.getNumReady();
        if (ready > 0)
        {
            int start1, size1, start2, size2;
            fifo.prepareToRead (ready, start1, size1, start2, size2);

            for (int i = 0; i < size1; ++i) snapshot.push_back (ringBuffer[start1 + i]);
            for (int i = 0; i < size2; ++i) snapshot.push_back (ringBuffer[start2 + i]);

            fifo.finishedRead (size1 + size2);

            const double sr = currentSampleRate.load();
            const size_t maxSamples = static_cast<size_t> (sr * 10.0); // giữ 10 giây gần nhất
            if (snapshot.size() > maxSamples)
                snapshot.erase (snapshot.begin(), snapshot.begin() + (snapshot.size() - maxSamples));

            // Đợi đủ tối thiểu 4 giây audio mới bắt đầu phân tích
            if (! isHold.load() && snapshot.size() >= static_cast<size_t> (sr * 4.0))
                analyzeAudio (snapshot, sr);
        }

        wait (800); // phân tích lại mỗi 0.8 giây cho nhẹ CPU
    }
}

void BeatKeyBpmDetectorProcessor::analyzeAudio (const std::vector<float>& audio, double sampleRate)
{
    // --- 1. ƯỚC LƯỢNG BPM (Energy Envelope + Autocorrelation) ---
    const int hop = 512;
    const int numFrames = static_cast<int> (audio.size()) / hop;
    if (numFrames < 60) return;

    std::vector<float> env (numFrames, 0.0f);
    for (int f = 0; f < numFrames; ++f)
    {
        float sum = 0.0f;
        int base = f * hop;
        for (int i = 0; i < hop; ++i)
            sum += std::abs (audio[base + i]);
        env[f] = sum / hop;
    }

    // Lấy phần tăng đột biến (onset)
    std::vector<float> onset (numFrames, 0.0f);
    for (int f = 1; f < numFrames; ++f)
        onset[f] = std::max (0.0f, env[f] - env[f - 1]);

    const double envRate = sampleRate / hop;
    const int minLag = static_cast<int> (envRate * 60.0 / 180.0); // 180 BPM
    const int maxLag = static_cast<int> (envRate * 60.0 / 70.0);  // 70 BPM

    float bestCorr = 0.0f;
    int bestLag = minLag;
    for (int lag = minLag; lag <= maxLag && lag < numFrames; ++lag)
    {
        float corr = 0.0f;
        for (int i = 0; i < numFrames - lag; ++i)
            corr += onset[i] * onset[i + lag];
        if (corr > bestCorr)
        {
            bestCorr = corr;
            bestLag = lag;
        }
    }

    if (bestLag > 0)
    {
        float bpm = static_cast<float> (60.0 * envRate / bestLag);
        detectedBpm.store (bpm);
    }

    // --- 2. ƯỚC LƯỢNG KEY (FFT -> 12 Chroma -> Krumhansl Profile) ---
    constexpr int fftOrder = 12; // 4096 samples
    constexpr int fftSize = 1 << fftOrder;
    juce::dsp::FFT fft (fftOrder);
    std::vector<float> fftData (fftSize * 2, 0.0f);
    std::vector<float> chroma (12, 0.0f);

    int stride = fftSize;
    int numWindows = (static_cast<int> (audio.size()) - fftSize) / stride;
    if (numWindows <= 0) return;

    for (int w = 0; w < numWindows; ++w)
    {
        std::fill (fftData.begin(), fftData.end(), 0.0f);
        int base = w * stride;
        for (int i = 0; i < fftSize; ++i)
        {
            float win = 0.5f * (1.0f - std::cos (2.0f * juce::MathConstants<float>::pi * i / (fftSize - 1)));
            fftData[i] = audio[base + i] * win;
        }

        fft.performFrequencyOnlyForwardTransform (fftData.data());

        for (int bin = 1; bin < fftSize / 2; ++bin)
        {
            double freq = bin * sampleRate / fftSize;
            if (freq < 60.0 || freq > 2000.0) continue;
            double midi = 69.0 + 12.0 * std::log2 (freq / 440.0);
            int pc = (static_cast<int> (std::round (midi)) % 12 + 12) % 12;
            chroma[pc] += fftData[bin];
        }
    }

    // Template Krumhansl-Schmuckler
    static constexpr float majProfile[12] = { 6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f };
    static constexpr float minProfile[12] = { 6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f };

    auto correlate = [&] (const float* prof, int shift) -> float {
        float sum = 0.0f;
        for (int i = 0; i < 12; ++i)
            sum += chroma[(i + shift) % 12] * prof[i];
        return sum;
    };

    float bestScore = -1.0f;
    float secondScore = -1.0f;
    int bestKey = 0;
    bool bestMinor = false;

    for (int k = 0; k < 12; ++k)
    {
        float maj = correlate (majProfile, k);
        if (maj > bestScore) { secondScore = bestScore; bestScore = maj; bestKey = k; bestMinor = false; }
        else if (maj > secondScore) secondScore = maj;

        float mn = correlate (minProfile, k);
        if (mn > bestScore) { secondScore = bestScore; bestScore = mn; bestKey = k; bestMinor = true; }
        else if (mn > secondScore) secondScore = mn;
    }

    detectedKeyIndex.store (bestKey);
    detectedIsMinor.store (bestMinor);
    float conf = (bestScore > 0.0f) ? juce::jlimit (0.0f, 100.0f, (bestScore - secondScore) / bestScore * 500.0f) : 0.0f;
    detectedConfidence.store (conf);
}

juce::AudioProcessorEditor* BeatKeyBpmDetectorProcessor::createEditor()
{
    return new BeatKeyBpmDetectorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new BeatKeyBpmDetectorProcessor();
}
