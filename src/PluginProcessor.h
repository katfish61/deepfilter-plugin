// DeepFilter Denoise. Copyright (C) 2026 Keith Tunney
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <atomic>
#include <vector>
#include "dfwrap.h"

// DeepFilterNet 3 noise reduction for speech. The model runs at 48 kHz; at other rates the wrapper resamples.
// Latency: one 10 ms frame of buffering + the model's own 30 ms (+ a few ms of resampling away from 48 kHz),
// reported to the host: 1920 samples at 48 kHz.
class DeepFilterProcessor : public juce::AudioProcessor {
public:
    static constexpr int kModelDelay = 1440;  // at 48 kHz, measured (tools/dfwtest)
    static constexpr int kMaxCh = 2;

    DeepFilterProcessor();
    ~DeepFilterProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "DeepFilter Denoise"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    juce::AudioProcessorValueTreeState params;
    // for the editor
    std::atomic<bool> rateOk { true }, modelOk { true };
    std::atomic<float> reductionDb { 0.0f };  // how much is being taken off right now (approx.)
    double currentRate() const { return rate; }

private:
    void run(juce::AudioBuffer<float>&, bool bypassed);
    void freeStates();

    double rate = 48000;
    int hop = 480, latency = 480 + kModelDelay;
    std::array<Dfw*, kMaxCh> st {};
    std::array<std::vector<float>, kMaxCh> inBuf, outBuf, dry;  // frame in, frame out, dry delay line
    int pos = 0, dryPos = 0;
    float lastAtten = -1.0f;
    juce::SmoothedValue<float> mixS, gainS;
    float inPow = 0, outPow = 0;
    std::atomic<float>* pReduction = nullptr;
    std::atomic<float>* pMix = nullptr;
    std::atomic<float>* pGain = nullptr;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DeepFilterProcessor)
};
