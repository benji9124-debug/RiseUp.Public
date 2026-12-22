#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessorValueTreeState::ParameterLayout ChronoBeatProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto pct = AudioParameterFloatAttributes().withStringFromValueFunction (
        [] (float v, int) { return String (roundToInt (v * 100.0f)) + "%"; });
    auto ms = AudioParameterFloatAttributes().withStringFromValueFunction (
        [] (float v, int) { return String (roundToInt (v)) + " ms"; });

    l.add (std::make_unique<AudioParameterInt> (ParameterID { "timeSlot", 1 }, "Time Slot", 1, cb::kNumSlots, 1));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "volSlot", 1 }, "Volume Slot", 1, cb::kNumSlots, 1));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "timeMix", 1 }, "Time Mix", NormalisableRange<float> (0, 1), 1.0f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "volMix", 1 }, "Volume Mix", NormalisableRange<float> (0, 1), 1.0f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "attack", 1 }, "Attack", NormalisableRange<float> (0, 500, 0, 0.4f), 2.0f, ms));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "release", 1 }, "Release", NormalisableRange<float> (0, 1000, 0, 0.4f), 5.0f, ms));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "tension", 1 }, "Tension", NormalisableRange<float> (-1, 1), 0.0f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "scratch", 1 }, "Time Offset",
        NormalisableRange<float> (0, 8), 0.0f,
        AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 2) + " beats"; })));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "hold", 1 }, "Hold", false));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "holdMode", 1 }, "Hold Mode", StringArray { "Last bar", "Next bar" }, 0));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "midiTrig", 1 }, "Trigger From MIDI", true));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "clickRed", 1 }, "Click Reduction", true));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "dc", 1 }, "Remove DC", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "hq", 1 }, "HQ Resampling", false));
    return l;
}

ChronoBeatProcessor::ChronoBeatProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    engine = std::make_unique<cb::Engine>();
    editBank = std::make_unique<cb::Bank>();
    pendingBank = std::make_unique<cb::Bank>();
    cb::presets::loadFactory (*editBank);
    engine->setBank (*editBank);
    *pendingBank = *editBank;
    midiScratch.reserve (512);
}

bool ChronoBeatProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    return layouts.getMainInputChannelSet() == out;
}

void ChronoBeatProcessor::prepareToPlay (double sampleRate, int)
{
    engine->prepare (sampleRate);
    engine->setBank (*editBank);
}

void ChronoBeatProcessor::bankChanged()
{
    {
        const juce::SpinLock::ScopedLockType sl (bankLock);
        *pendingBank = *editBank;
    }
    bankDirty = true;
}

void ChronoBeatProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    if (n == 0) return;

    if (bankDirty.load())
    {
        const juce::SpinLock::ScopedTryLockType sl (bankLock);
        if (sl.isLocked()) { engine->setBank (*pendingBank); bankDirty = false; }
    }

    double bpm = 120.0, ppq = 0.0;
    bool playing = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) bpm = *b;
            playing = pos->getIsPlaying();
            if (auto q = pos->getPpqPosition()) ppq = *q;
        }

    midiScratch.clear();
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        if (m.isNoteOn()) midiScratch.push_back ({ meta.samplePosition, m.getNoteNumber(), true });
        else if (m.isNoteOff()) midiScratch.push_back ({ meta.samplePosition, m.getNoteNumber(), false });
        if (midiScratch.size() >= 500) break;
    }
    midi.clear();

    auto v = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    cb::EngineParams p;
    p.timeSlot = juce::jlimit (0, cb::kNumSlots - 1, (int) v ("timeSlot") - 1);
    p.volSlot = juce::jlimit (0, cb::kNumSlots - 1, (int) v ("volSlot") - 1);
    p.timeMix = v ("timeMix");
    p.volMix = v ("volMix");
    p.attackMs = v ("attack");
    p.releaseMs = v ("release");
    p.tension = v ("tension");
    p.scratchBeats = v ("scratch");
    p.hold = v ("hold") > 0.5f;
    p.holdMode = (int) v ("holdMode");
    p.triggerFromMidi = v ("midiTrig") > 0.5f;
    p.clickReduction = v ("clickRed") > 0.5f;
    p.removeDC = v ("dc") > 0.5f;
    p.hq = v ("hq") > 0.5f;

    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, n);

    float* L = buffer.getWritePointer (0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    engine->process (L, R, n, ppq, bpm / 60.0 / getSampleRate(), playing,
                     midiScratch.data(), (int) midiScratch.size(), p);
}

//==============================================================================
void ChronoBeatProcessor::selectSlot (bool isTime, int slot)
{
    editIsTime = isTime;
    editSlot = juce::jlimit (0, cb::kNumSlots - 1, slot);
    if (auto* param = apvts.getParameter (isTime ? "timeSlot" : "volSlot"))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 ((float) (editSlot + 1)));
        param->endChangeGesture();
    }
}

void ChronoBeatProcessor::pushUndo()
{
    undoStack.push_back ({ editIsTime, editSlot, editEnvelope(), editSettings() });
    if (undoStack.size() > 200) undoStack.erase (undoStack.begin());
}

void ChronoBeatProcessor::undo()
{
    if (undoStack.empty()) return;
    const auto u = undoStack.back();
    undoStack.pop_back();
    if (u.isTime) { bank().time[u.slot] = u.env; bank().timeSet[u.slot] = u.set; }
    else          { bank().vol[u.slot] = u.env;  bank().volSet[u.slot] = u.set; }
    editIsTime = u.isTime;
    editSlot = u.slot;
    bankChanged();
}

void ChronoBeatProcessor::copySlot()
{
    clipEnv = editEnvelope();
    clipSet = editSettings();
    hasClip = true;
}

void ChronoBeatProcessor::pasteSlot()
{
    if (! hasClip) return;
    pushUndo();
    editEnvelope() = clipEnv;
    editSettings() = clipSet;
    bankChanged();
}

void ChronoBeatProcessor::resetSlotToFactory (bool isTime, int slot)
{
    if (isTime) cb::presets::timePreset (slot, bank().time[slot], bank().timeSet[slot] = cb::SlotSettings());
    else        cb::presets::volPreset (slot, bank().vol[slot], bank().volSet[slot] = cb::SlotSettings());
    bankChanged();
}

void ChronoBeatProcessor::swapSlots (bool isTime, int a, int b)
{
    if (a == b || a < 0 || b < 0 || a >= cb::kNumSlots || b >= cb::kNumSlots) return;
    if (isTime) { std::swap (bank().time[a], bank().time[b]); std::swap (bank().timeSet[a], bank().timeSet[b]); }
    else        { std::swap (bank().vol[a], bank().vol[b]);   std::swap (bank().volSet[a], bank().volSet[b]); }
    bankChanged();
}

void ChronoBeatProcessor::resetAllToFactory()
{
    cb::presets::loadFactory (bank());
    undoStack.clear();
    bankChanged();
}

//==============================================================================
static juce::String envToString (const cb::Envelope& e)
{
    juce::String s;
    for (int i = 0; i < e.num; ++i)
    {
        const auto& p = e.pts[i];
        s << juce::String (p.x, 5) << "," << juce::String (p.y, 5) << "," << juce::String (p.tension, 4) << "," << p.type;
        if (i + 1 < e.num) s << ";";
    }
    return s;
}

static void stringToEnv (const juce::String& s, cb::Envelope& e)
{
    juce::StringArray pts;
    pts.addTokens (s, ";", "");
    if (pts.size() < 2) return;
    e.num = 0;
    for (auto& ps : pts)
    {
        juce::StringArray f;
        f.addTokens (ps, ",", "");
        if (f.size() < 4 || e.num >= cb::kMaxPoints) continue;
        e.pts[e.num++] = { f[0].getFloatValue(), f[1].getFloatValue(), f[2].getFloatValue(), f[3].getIntValue() };
    }
    if (e.num < 2) e.setFlat (1.0f);
    e.tidy();
}

juce::ValueTree ChronoBeatProcessor::bankToTree() const
{
    juce::ValueTree t ("BANK");
    for (int k = 0; k < 2; ++k)
        for (int i = 0; i < cb::kNumSlots; ++i)
        {
            const bool isTime = (k == 0);
            const auto& env = isTime ? editBank->time[i] : editBank->vol[i];
            const auto& set = isTime ? editBank->timeSet[i] : editBank->volSet[i];
            juce::ValueTree s (isTime ? "T" : "V");
            s.setProperty ("i", i, nullptr);
            s.setProperty ("name", juce::String (set.name), nullptr);
            s.setProperty ("link", set.link, nullptr);
            s.setProperty ("held", set.keyHeld, nullptr);
            s.setProperty ("oneshot", set.oneShot, nullptr);
            s.setProperty ("tsync", set.triggerSync, nullptr);
            s.setProperty ("psync", set.positionSync, nullptr);
            s.setProperty ("env", envToString (env), nullptr);
            t.appendChild (s, nullptr);
        }
    return t;
}

void ChronoBeatProcessor::treeToBank (const juce::ValueTree& t)
{
    for (int c = 0; c < t.getNumChildren(); ++c)
    {
        auto s = t.getChild (c);
        const bool isTime = s.hasType ("T");
        if (! isTime && ! s.hasType ("V")) continue;
        const int i = (int) s.getProperty ("i", -1);
        if (i < 0 || i >= cb::kNumSlots) continue;
        auto& env = isTime ? editBank->time[i] : editBank->vol[i];
        auto& set = isTime ? editBank->timeSet[i] : editBank->volSet[i];
        set.setName (s.getProperty ("name").toString().toRawUTF8());
        set.link = s.getProperty ("link");
        set.keyHeld = s.getProperty ("held");
        set.oneShot = s.getProperty ("oneshot");
        set.triggerSync = juce::jlimit (0, cb::kNumSync - 1, (int) s.getProperty ("tsync"));
        set.positionSync = juce::jlimit (0, cb::kNumSync - 1, (int) s.getProperty ("psync"));
        stringToEnv (s.getProperty ("env").toString(), env);
    }
}

void ChronoBeatProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.appendChild (bankToTree(), nullptr);
    juce::ValueTree ui ("UI");
    ui.setProperty ("editTime", editIsTime, nullptr);
    ui.setProperty ("editSlot", editSlot, nullptr);
    ui.setProperty ("compact", compact, nullptr);
    state.appendChild (ui, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void ChronoBeatProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        loadStateFromXmlText (xml->toString());
}

juce::String ChronoBeatProcessor::stateAsXmlText()
{
    juce::MemoryBlock mb;
    getStateInformation (mb);
    if (auto xml = getXmlFromBinary (mb.getData(), (int) mb.getSize()))
        return xml->toString();
    return {};
}

bool ChronoBeatProcessor::loadStateFromXmlText (const juce::String& text)
{
    auto xml = juce::parseXML (text);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return false;
    auto tree = juce::ValueTree::fromXml (*xml);
    auto b = tree.getChildWithName ("BANK");
    auto ui = tree.getChildWithName ("UI");
    if (b.isValid()) { tree.removeChild (b, nullptr); treeToBank (b); }
    if (ui.isValid())
    {
        tree.removeChild (ui, nullptr);
        editIsTime = ui.getProperty ("editTime", true);
        editSlot = juce::jlimit (0, cb::kNumSlots - 1, (int) ui.getProperty ("editSlot", 0));
        compact = ui.getProperty ("compact", false);
    }
    apvts.replaceState (tree);
    undoStack.clear();
    bankChanged();
    return true;
}

juce::AudioProcessorEditor* ChronoBeatProcessor::createEditor()
{
    return new ChronoBeatEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new ChronoBeatProcessor();
}
