// DeepFilter Denoise. Copyright (C) 2026 Keith Tunney
// SPDX-License-Identifier: AGPL-3.0-only
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "PluginProcessor.h"

class DeepFilterEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit DeepFilterEditor(DeepFilterProcessor&);
    ~DeepFilterEditor() override = default;
    void paint(juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    struct Knob {
        juce::Slider slider { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> att;
    };
    DeepFilterProcessor& proc;
    Knob knobs[3];
    float shownReduction = 0;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DeepFilterEditor)
};
