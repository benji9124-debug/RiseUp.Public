#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include "PluginProcessor.h"

class ChronoBeatEditor;

//==============================================================================
// 6 x 6 grid of slot buttons (one for Time, one for Volume)
class SlotGrid : public juce::Component
{
public:
    SlotGrid (ChronoBeatProcessor& p, bool isTime) : proc (p), time (isTime) {}
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    std::function<void()> onChange;

private:
    int slotAt (juce::Point<float>) const;
    juce::Rectangle<float> cell (int i) const;
    void showMenu (int slot);
    void rename (int slot);
    ChronoBeatProcessor& proc;
    bool time;
};

//==============================================================================
class EnvelopeEditor : public juce::Component
{
public:
    explicit EnvelopeEditor (ChronoBeatProcessor& p) : proc (p) {}

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

    float snapBeats = 0.25f;  // 0 = off
    bool drawMode = false, slideMode = false, freeze = false, pitchSnap = false;
    std::function<void()> onEdit;

private:
    juce::Rectangle<float> plot() const;
    float toX (float beats) const;
    float toY (float v) const;
    float fromX (float px) const;
    float fromY (float py) const;
    int pointAt (juce::Point<float>) const;
    int handleAt (juce::Point<float>) const;   // returns the point index whose tension handle is hit
    juce::Point<float> handlePos (int i) const;
    float snapX (float beats, bool noSnap) const;
    void showPointMenu (int i);
    void drawCells (const juce::MouseEvent&);
    void edited();

    ChronoBeatProcessor& proc;
    int dragPoint = -1, dragHandle = -1, hoverPoint = -1, hoverHandle = -1;
    float dragStartTension = 0, dragStartY = 0, dragLastX = 0;
    bool drawing = false;
};

//==============================================================================
class ChronoBeatEditor : public juce::AudioProcessorEditor,
                         private juce::Timer
{
public:
    explicit ChronoBeatEditor (ChronoBeatProcessor&);
    ~ChronoBeatEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void refreshSlotControls();
    void startRename();

private:
    void timerCallback() override;
    void showToolsMenu();
    void showOptionsMenu();
    void applyCompact();
    void analyzeAudioFile();
    void createSequence (float division);

    struct Look : public juce::LookAndFeel_V4
    {
        Look();
        void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                               float start, float end, juce::Slider&) override;
    };

    struct Knob
    {
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attach;
    };
    void setupKnob (Knob&, const juce::String& id, const juce::String& text);

    ChronoBeatProcessor& proc;
    Look look;

    SlotGrid timeGrid, volGrid;
    EnvelopeEditor envEditor;

    juce::TextButton timeTarget { "TIME" }, volTarget { "VOLUME" }, drawButton { "DRAW" }, slideButton { "SLIDE" },
                     freezeButton { "FREEZE" }, pitchButton { "PITCH SNAP" }, toolsButton { "TOOLS" }, undoButton { "UNDO" },
                     optionsButton { "OPTIONS" }, compactButton { "COMPACT" }, holdButton { "HOLD" };
    juce::ComboBox snapBox, trigSyncBox, posSyncBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> holdModeAttach;
    juce::ComboBox holdModeBox;
    juce::ToggleButton linkToggle { "Link" }, heldToggle { "Key-held" }, oneShotToggle { "One-shot" };
    juce::Label slotName, trigLabel, posLabel, snapLabel, scratchLabel;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> holdAttach;

    Knob timeMix, volMix, attack, release, tension, scratch;
    std::unique_ptr<juce::FileChooser> chooser;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChronoBeatEditor)
};
