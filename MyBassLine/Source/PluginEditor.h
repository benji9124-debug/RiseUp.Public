#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

//==============================================================================
class PatternView : public juce::Component
{
public:
    explicit PatternView (MyBassLineProcessor& p) : proc (p) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;

private:
    int noteAt (juce::Point<float> pos) const;
    juce::Rectangle<float> noteRect (int i, int lo, int hi) const;
    void pitchRange (int& lo, int& hi) const;
    MyBassLineProcessor& proc;
    int hover = -1;
};

//==============================================================================
class DragMidiBox : public juce::Component
{
public:
    explicit DragMidiBox (MyBassLineProcessor& p) : proc (p) { setMouseCursor (juce::MouseCursor::DraggingHandCursor); }
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { dragging = false; repaint(); }

private:
    MyBassLineProcessor& proc;
    bool dragging = false;
};

//==============================================================================
class MyBassLineEditor : public juce::AudioProcessorEditor,
                         private juce::Timer
{
public:
    explicit MyBassLineEditor (MyBassLineProcessor&);
    ~MyBassLineEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;

    struct Look : public juce::LookAndFeel_V4
    {
        Look();
        void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                               float sliderPos, float startAngle, float endAngle, juce::Slider&) override;
    };

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach;
    };
    struct Combo
    {
        juce::ComboBox box;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> attach;
    };

    void setupKnob (Knob&, const juce::String& paramId, const juce::String& text);
    void setupCombo (Combo&, const juce::String& paramId, const juce::String& text);

    MyBassLineProcessor& proc;
    Look look;

    PatternView patternView;
    DragMidiBox dragBox;

    Combo style, key, scale, bars, sound, midiOct;
    Knob density, movement, octaves, length, fills, swing, tone, octave, bassVol, drumVol;

    juce::TextButton rollButton { "ROLL" }, mutateButton { "MUTATE" }, backButton { "<" }, fwdButton { ">" },
                     unlockButton { "UNLOCK" }, playButton { "PLAY" }, importButton { "IMPORT MIDI" },
                     saveButton { "SAVE MIDI" };
    juce::ToggleButton drumsToggle { "Drums" };
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> drumsAttach;
    juce::Label infoLabel;
    std::unique_ptr<juce::FileChooser> chooser;

    int shownVersion = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MyBassLineEditor)
};
