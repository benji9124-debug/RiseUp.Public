#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_basics/juce_audio_basics.h>
#include "BassEngine.h"

class MyBassLineProcessor : public juce::AudioProcessor,
                            private juce::Timer
{
public:
    MyBassLineProcessor();
    ~MyBassLineProcessor() override;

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
    double getTailLengthSeconds() const override { return 0.5; }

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
    // Pattern actions (message thread only)
    void roll();
    void mutate();
    bool canGoBack() const    { return historyIndex > 0; }
    bool canGoForward() const { return historyIndex + 1 < (int) history.size(); }
    void goBack();
    void goForward();
    void toggleLock (int noteIndex);
    void clearLocks();
    bool importMidiFile (const juce::File& file);
    bool writeMidiFile (const juce::File& file) const;
    juce::File writeTempMidiFile() const;
    juce::String describePattern() const;

    const mbl::Pattern& getPattern() const { return current; }
    int getHistoryIndex() const { return historyIndex; }
    int getHistorySize() const  { return (int) history.size(); }

    // preview transport
    std::atomic<bool> previewPlaying { false };
    std::atomic<float> playheadStep { -1.0f };  // for the UI, -1 = stopped
    std::atomic<int> patternVersion { 0 };       // bumps whenever the pattern changes

private:
    void timerCallback() override;
    void pushPattern (const mbl::Pattern& p, bool addToHistory);
    void syncBarsParam();
    mbl::GenParams currentGenParams() const;
    mbl::EngineSettings currentEngineSettings() const;
    int midiBase() const;

    mbl::Engine engine;
    mbl::Generator generator;
    mbl::Pattern current;
    std::vector<mbl::Pattern> history;
    int historyIndex = -1;
    int lastScale = 0;

    juce::SpinLock patternLock;
    mbl::Pattern pending;
    std::atomic<bool> patternDirty { false };

    double previewPos = 0.0;
    bool previewWasPlaying = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MyBassLineProcessor)
};
