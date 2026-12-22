#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include "ChronoEngine.h"

class ChronoBeatProcessor : public juce::AudioProcessor
{
public:
    ChronoBeatProcessor();
    ~ChronoBeatProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    juce::AudioProcessorValueTreeState apvts;

    //==========================================================================
    // Slot bank, edited on the message thread. Call bankChanged() after every edit.
    cb::Bank& bank() { return *editBank; }
    void bankChanged();

    // editing target (kept here so it survives closing the window)
    bool editIsTime = true;
    int editSlot = 0;
    bool compact = false;

    cb::Envelope& editEnvelope()      { return editIsTime ? bank().time[editSlot] : bank().vol[editSlot]; }
    cb::SlotSettings& editSettings()  { return editIsTime ? bank().timeSet[editSlot] : bank().volSet[editSlot]; }

    void selectSlot (bool isTime, int slot);   // edit it and make it the playing slot
    void pushUndo();
    bool canUndo() const { return ! undoStack.empty(); }
    void undo();

    void copySlot();
    void pasteSlot();
    bool hasSlotClipboard() const { return hasClip; }
    void resetSlotToFactory (bool isTime, int slot);
    void swapSlots (bool isTime, int a, int b);
    void resetAllToFactory();

    juce::String stateAsXmlText();
    bool loadStateFromXmlText (const juce::String& text);

    const cb::Engine& getEngine() const { return *engine; }

private:
    juce::ValueTree bankToTree() const;
    void treeToBank (const juce::ValueTree& t);

    std::unique_ptr<cb::Engine> engine;
    std::unique_ptr<cb::Bank> editBank, pendingBank;
    juce::SpinLock bankLock;
    std::atomic<bool> bankDirty { false };

    struct UndoEntry { bool isTime; int slot; cb::Envelope env; cb::SlotSettings set; };
    std::vector<UndoEntry> undoStack;

    cb::Envelope clipEnv;
    cb::SlotSettings clipSet;
    bool hasClip = false;

    std::vector<cb::MidiEvent> midiScratch;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChronoBeatProcessor)
};
