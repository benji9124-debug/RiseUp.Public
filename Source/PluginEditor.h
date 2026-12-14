#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

class RiseUpEditor : public juce::AudioProcessorEditor,
                     private juce::Timer
{
public:
    explicit RiseUpEditor (RiseUpProcessor&);
    ~RiseUpEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    void selectMode (int index);

    struct KnobLook : public juce::LookAndFeel_V4
    {
        void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                               float sliderPos, float startAngle, float endAngle,
                               juce::Slider&) override;
    };

    RiseUpProcessor& proc;
    KnobLook knobLook;

    juce::Slider amountKnob, outputKnob;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> amountAttach, outputAttach;
    juce::OwnedArray<juce::TextButton> modeButtons;
    juce::Label percentLabel, descLabel, outLabel;
    int shownMode = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RiseUpEditor)
};
