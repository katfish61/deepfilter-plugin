// DeepFilter Denoise. Copyright (C) 2026 Keith Tunney
// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace {
constexpr float kFull = 60.0f;  // Reduction at its top = no limit ("Full")

juce::AudioProcessorValueTreeState::ParameterLayout layout() {
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<AudioParameterFloat>(
        ParameterID { "reduction", 1 }, "Max reduction", NormalisableRange<float>(3.0f, kFull, 0.5f), 18.0f,
        AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction(
            [](float v, int) { return v >= kFull ? String("Full") : String(v, 1) + " dB"; })));
    l.add(std::make_unique<AudioParameterFloat>(
        ParameterID { "mix", 1 }, "Mix", NormalisableRange<float>(0.0f, 100.0f, 1.0f), 100.0f,
        AudioParameterFloatAttributes().withLabel("%").withStringFromValueFunction(
            [](float v, int) { return String(roundToInt(v)) + " %"; })));
    l.add(std::make_unique<AudioParameterFloat>(
        ParameterID { "output", 1 }, "Output", NormalisableRange<float>(-12.0f, 12.0f, 0.1f), 0.0f,
        AudioParameterFloatAttributes().withLabel("dB").withStringFromValueFunction(
            [](float v, int) { return (v > 0 ? "+" : "") + String(v, 1) + " dB"; })));
    return l;
}
}  // namespace

DeepFilterProcessor::DeepFilterProcessor()
    : AudioProcessor(BusesProperties()
                         .withInput("Input", juce::AudioChannelSet::stereo(), true)
                         .withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      params(*this, nullptr, "DeepFilterDenoise", layout()) {
    pReduction = params.getRawParameterValue("reduction");
    pMix = params.getRawParameterValue("mix");
    pGain = params.getRawParameterValue("output");
    setLatencySamples(latency);
}

DeepFilterProcessor::~DeepFilterProcessor() { freeStates(); }

bool DeepFilterProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

void DeepFilterProcessor::freeStates() {
    for (auto& s : st) {
        if (s) dfw_free(s);
        s = nullptr;
    }
}

void DeepFilterProcessor::prepareToPlay(double sampleRate, int) {
    freeStates();
    rate = sampleRate;
    const float lim = pReduction->load() >= kFull ? 100.0f : pReduction->load();
    const auto sr = (unsigned)std::lround(sampleRate);
    bool ok = true;
    for (int c = 0; c < kMaxCh; c++) {
        st[c] = dfw_create(lim, sr);
        ok = ok && st[c] != nullptr;
    }
    lastAtten = lim;
    if (ok) {
        hop = (int)dfw_frame_length(st[0]);
        latency = hop + (int)dfw_delay(st[0]);
    } else {  // unsupported rate (or no model): pass through, delayed 40 ms like the real thing
        freeStates();
        hop = juce::jmax(1, (int)std::lround(sampleRate / 100.0));
        latency = (int)std::lround(sampleRate * 0.04);
    }
    rateOk = ok;
    modelOk = true;
    setLatencySamples(latency);
    for (int c = 0; c < kMaxCh; c++) {
        inBuf[c].assign((size_t)hop, 0.0f);
        outBuf[c].assign((size_t)hop, 0.0f);
        dry[c].assign((size_t)latency, 0.0f);
    }
    pos = dryPos = 0;
    mixS.reset(sampleRate, 0.05);
    gainS.reset(sampleRate, 0.05);
    mixS.setCurrentAndTargetValue(pMix->load() / 100.0f);
    gainS.setCurrentAndTargetValue(juce::Decibels::decibelsToGain(pGain->load()));
    inPow = outPow = 0;
}

void DeepFilterProcessor::releaseResources() { freeStates(); }

void DeepFilterProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) { run(b, false); }
void DeepFilterProcessor::processBlockBypassed(juce::AudioBuffer<float>& b, juce::MidiBuffer&) { run(b, true); }

void DeepFilterProcessor::run(juce::AudioBuffer<float>& b, bool bypassed) {
    juce::ScopedNoDenormals noDenormals;
    const int nch = juce::jmin(b.getNumChannels(), kMaxCh), n = b.getNumSamples();
    if (inBuf[0].empty()) {  // not prepared yet
        b.clear();
        return;
    }
    const float lim = pReduction->load() >= kFull ? 100.0f : pReduction->load();
    if (lim != lastAtten) {
        for (auto s : st)
            if (s) dfw_set_atten_lim(s, lim);
        lastAtten = lim;
    }
    mixS.setTargetValue(pMix->load() / 100.0f);
    gainS.setTargetValue(juce::Decibels::decibelsToGain(pGain->load()));
    const bool wet = !bypassed && rateOk && modelOk;

    for (int i = 0; i < n; i++) {
        const float m = mixS.getNextValue(), g = gainS.getNextValue();
        for (int c = 0; c < nch; c++) {
            float* d = b.getWritePointer(c);
            const float x = d[i];
            inBuf[c][(size_t)pos] = x;
            const float y = outBuf[c][(size_t)pos];       // cleaned, `latency` samples late
            const float z = dry[c][(size_t)dryPos];       // original, delayed the same
            dry[c][(size_t)dryPos] = x;
            d[i] = wet ? (m * y + (1.0f - m) * z) * g : z;
        }
        if (++dryPos == latency) dryPos = 0;
        if (++pos == hop) {
            pos = 0;
            for (int c = 0; c < nch; c++) {
                if (wet && st[c] && dfw_process(st[c], inBuf[c].data(), outBuf[c].data()) == 0) {
                    if (c == 0) {  // for the meter: frame power in and out (out is 30 ms later; fine for display)
                        float pi = 0, po = 0;
                        for (int k = 0; k < hop; k++) {
                            pi += inBuf[0][(size_t)k] * inBuf[0][(size_t)k];
                            po += outBuf[0][(size_t)k] * outBuf[0][(size_t)k];
                        }
                        inPow = 0.8f * inPow + 0.2f * pi;
                        outPow = 0.8f * outPow + 0.2f * po;
                        reductionDb = inPow > 1e-9f ? juce::jlimit(0.0f, 60.0f, 10.0f * std::log10(inPow / juce::jmax(outPow, 1e-12f))) : 0.0f;
                    }
                } else {
                    std::fill(outBuf[c].begin(), outBuf[c].end(), 0.0f);
                }
            }
            if (!wet) reductionDb = 0.0f;
        }
    }
    for (int c = nch; c < b.getNumChannels(); c++) b.clear(c, 0, n);
}

void DeepFilterProcessor::getStateInformation(juce::MemoryBlock& dest) {
    if (auto xml = params.copyState().createXml()) copyXmlToBinary(*xml, dest);
}

void DeepFilterProcessor::setStateInformation(const void* data, int size) {
    if (auto xml = getXmlFromBinary(data, size))
        if (xml->hasTagName(params.state.getType())) params.replaceState(juce::ValueTree::fromXml(*xml));
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DeepFilterProcessor(); }
