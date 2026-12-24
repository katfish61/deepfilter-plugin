// DeepFilter Denoise. Copyright (C) 2026 Keith Tunney
// SPDX-License-Identifier: AGPL-3.0-only
#include "PluginEditor.h"

namespace {
const juce::Colour kBg(0xff16191d), kPanel(0xff22262c), kText(0xffe6e6e6), kDim(0xff8a9099),
    kAccent(0xff4fb3ff), kWarn(0xffff8a3d);
}

DeepFilterEditor::DeepFilterEditor(DeepFilterProcessor& p) : AudioProcessorEditor(&p), proc(p) {
    const char* ids[] = { "reduction", "mix", "output" };
    const char* names[] = { "Max reduction", "Mix", "Output" };
    for (int i = 0; i < 3; i++) {
        auto& k = knobs[i];
        k.slider.setColour(juce::Slider::rotarySliderFillColourId, kAccent);
        k.slider.setColour(juce::Slider::rotarySliderOutlineColourId, kPanel.brighter(0.15f));
        k.slider.setColour(juce::Slider::thumbColourId, kText);
        k.slider.setColour(juce::Slider::textBoxTextColourId, kText);
        k.slider.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        k.slider.setTextBoxStyle(juce::Slider::TextBoxBelow, false, 90, 20);
        k.label.setText(names[i], juce::dontSendNotification);
        k.label.setJustificationType(juce::Justification::centred);
        k.label.setColour(juce::Label::textColourId, kDim);
        addAndMakeVisible(k.slider);
        addAndMakeVisible(k.label);
        k.att = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(p.params, ids[i], k.slider);
    }
    setSize(420, 260);
    startTimerHz(20);
}

void DeepFilterEditor::timerCallback() {
    shownReduction = 0.7f * shownReduction + 0.3f * proc.reductionDb.load();
    repaint(0, 200, getWidth(), 60);
}

void DeepFilterEditor::paint(juce::Graphics& g) {
    g.fillAll(kBg);
    g.setColour(kText);
    g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
    g.drawText("DeepFilter Denoise", 16, 10, 260, 24, juce::Justification::centredLeft);
    g.setColour(kDim);
    g.setFont(juce::FontOptions(11.0f));
    g.drawText("DeepFilterNet 3 speech noise reduction", 16, 32, 300, 16, juce::Justification::centredLeft);

    // reduction meter
    const juce::Rectangle<float> bar(16.0f, 206.0f, (float)getWidth() - 32.0f, 8.0f);
    g.setColour(kPanel);
    g.fillRoundedRectangle(bar, 3.0f);
    g.setColour(kAccent);
    g.fillRoundedRectangle(bar.withWidth(bar.getWidth() * juce::jlimit(0.0f, 1.0f, shownReduction / 40.0f)), 3.0f);
    g.setColour(kDim);
    g.setFont(juce::FontOptions(11.0f));
    g.drawText("Reduction " + juce::String(shownReduction, 0) + " dB", 16, 216, 160, 16, juce::Justification::centredLeft);

    juce::String status;
    bool warn = false;
    const double sr = proc.currentRate();
    if (!proc.rateOk) {
        status = "Can't run at " + juce::String(sr / 1000.0, 1) + " kHz: passing audio through";
        warn = true;
    } else {
        const auto khz = std::abs(sr - std::round(sr / 1000.0) * 1000.0) < 1.0 ? juce::String(sr / 1000.0, 0)
                                                                               : juce::String(sr / 1000.0, 1);
        status = khz + " kHz  \xc2\xb7  delay " + juce::String(juce::roundToInt(proc.getLatencySamples() * 1000.0 / sr))
               + " ms (compensated by the host)";
    }
    g.setColour(warn ? kWarn : kDim);
    g.drawText(juce::String::fromUTF8(status.toRawUTF8()), 16, 236, getWidth() - 32, 16, juce::Justification::centredLeft);
}

void DeepFilterEditor::resized() {
    const int w = (getWidth() - 32) / 3;
    for (int i = 0; i < 3; i++) {
        knobs[i].label.setBounds(16 + i * w, 56, w, 18);
        knobs[i].slider.setBounds(16 + i * w + 10, 74, w - 20, 120);
    }
}

juce::AudioProcessorEditor* DeepFilterProcessor::createEditor() { return new DeepFilterEditor(*this); }
