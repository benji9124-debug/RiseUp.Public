#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace
{
juce::StringArray makeList (const char* (*fn) (int), int count)
{
    juce::StringArray a;
    for (int i = 0; i < count; ++i) a.add (fn (i));
    return a;
}
const char* scaleNameFn (int i) { return mbl::scaleDef (i).name; }
const char* soundNameFn (int i) { return mbl::soundPreset (i).name; }
const int kBarsChoices[] = { 1, 2, 4, 8, 16 };
int barsIndexFor (int bars) { return bars <= 1 ? 0 : bars == 2 ? 1 : bars <= 4 ? 2 : bars <= 8 ? 3 : 4; }
}

juce::AudioProcessorValueTreeState::ParameterLayout MyBassLineProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    auto pct = AudioParameterFloatAttributes().withStringFromValueFunction (
        [] (float v, int) { return String (roundToInt (v * 100.0f)) + "%"; });

    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "style", 1 }, "Style", makeList (mbl::styleName, mbl::NumStyles), 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "key", 1 }, "Key", makeList (mbl::keyName, 12), 9));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "scale", 1 }, "Scale", makeList (scaleNameFn, mbl::kNumScales), 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "bars", 1 }, "Bars", StringArray { "1 bar", "2 bars", "4 bars", "8 bars", "16 bars" }, 2));

    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "density", 1 },   "Density",  NormalisableRange<float> (0, 1), 0.5f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "movement", 1 },  "Movement", NormalisableRange<float> (0, 1), 0.35f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "octaves", 1 },   "Octaves",  NormalisableRange<float> (0, 1), 0.4f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "length", 1 },    "Length",   NormalisableRange<float> (0, 1), 0.3f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "variation", 1 }, "Fills",    NormalisableRange<float> (0, 1), 0.5f, pct));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "swing", 1 },     "Swing",    NormalisableRange<float> (0, 1), 0.15f, pct));

    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "sound", 1 }, "Sound", makeList (soundNameFn, mbl::kNumSounds), 0));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "tone", 1 }, "Tone", NormalisableRange<float> (0, 1), 0.5f, pct));
    l.add (std::make_unique<AudioParameterInt> (ParameterID { "octave", 1 }, "Octave", -2, 2, 0));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "bassVol", 1 }, "Bass Volume", NormalisableRange<float> (0, 1), 0.8f, pct));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "drums", 1 }, "Drums", true));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { "drumVol", 1 }, "Drum Volume", NormalisableRange<float> (0, 1), 0.6f, pct));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "midiOct", 1 }, "MIDI Octave", StringArray { "Low", "Mid", "High" }, 1));
    return l;
}

MyBassLineProcessor::MyBassLineProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout()),
      generator ((uint32_t) juce::Random::getSystemRandom().nextInt())
{
    lastScale = (int) apvts.getRawParameterValue ("scale")->load();
    roll(); // start with a bassline
    startTimerHz (10);
}

MyBassLineProcessor::~MyBassLineProcessor() { stopTimer(); }

bool MyBassLineProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono();
}

void MyBassLineProcessor::prepareToPlay (double sampleRate, int)
{
    engine.prepare (sampleRate);
    engine.setPattern (current);
}

//==============================================================================
mbl::GenParams MyBassLineProcessor::currentGenParams() const
{
    auto v = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    mbl::GenParams g;
    g.style = (int) v ("style");
    g.scale = (int) v ("scale");
    g.bars = kBarsChoices[juce::jlimit (0, 4, (int) v ("bars"))];
    g.density = v ("density");
    g.movement = v ("movement");
    g.octaves = v ("octaves");
    g.length = v ("length");
    g.variation = v ("variation");
    return g;
}

mbl::EngineSettings MyBassLineProcessor::currentEngineSettings() const
{
    auto v = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    mbl::EngineSettings s;
    s.key = (int) v ("key");
    s.sound = (int) v ("sound");
    s.octave = (int) v ("octave");
    s.tone = v ("tone");
    s.swing = v ("swing");
    s.bassVol = v ("bassVol");
    s.drumVol = v ("drumVol");
    s.drumsOn = v ("drums") > 0.5f;
    return s;
}

int MyBassLineProcessor::midiBase() const
{
    static const int bases[] = { 24, 36, 48 };
    return bases[juce::jlimit (0, 2, (int) apvts.getRawParameterValue ("midiOct")->load())];
}

void MyBassLineProcessor::pushPattern (const mbl::Pattern& p, bool addToHistory)
{
    current = p;
    if (addToHistory)
    {
        if (historyIndex + 1 < (int) history.size())
            history.erase (history.begin() + historyIndex + 1, history.end());
        history.push_back (p);
        if (history.size() > 100) history.erase (history.begin());
        historyIndex = (int) history.size() - 1;
    }
    else if (historyIndex >= 0 && historyIndex < (int) history.size())
    {
        history[(size_t) historyIndex] = p;
    }
    {
        const juce::SpinLock::ScopedLockType sl (patternLock);
        pending = p;
    }
    patternDirty = true;
    ++patternVersion;
}

void MyBassLineProcessor::roll()
{
    generator.reseed ((uint32_t) juce::Random::getSystemRandom().nextInt());
    pushPattern (generator.generate (currentGenParams(), current), true);
}

void MyBassLineProcessor::mutate()
{
    auto g = currentGenParams();
    auto p = generator.mutate (g, current);
    pushPattern (p, true);
}

void MyBassLineProcessor::syncBarsParam()
{
    if (auto* bp = apvts.getParameter ("bars"))
        bp->setValueNotifyingHost (bp->convertTo0to1 ((float) barsIndexFor (current.bars)));
}

void MyBassLineProcessor::goBack()
{
    if (! canGoBack()) return;
    --historyIndex;
    pushPattern (history[(size_t) historyIndex], false);
    syncBarsParam();
}

void MyBassLineProcessor::goForward()
{
    if (! canGoForward()) return;
    ++historyIndex;
    pushPattern (history[(size_t) historyIndex], false);
    syncBarsParam();
}

void MyBassLineProcessor::toggleLock (int i)
{
    if (i < 0 || i >= current.num) return;
    auto p = current;
    p.notes[i].locked = ! p.notes[i].locked;
    pushPattern (p, false);
}

void MyBassLineProcessor::clearLocks()
{
    auto p = current;
    for (int i = 0; i < p.num; ++i) p.notes[i].locked = false;
    pushPattern (p, false);
}

void MyBassLineProcessor::timerCallback()
{
    // When the scale changes, re-map the existing notes into the new scale.
    // When Bars changes, apply it straight away: longer repeats the line, shorter cuts it.
    const int wantBars = kBarsChoices[juce::jlimit (0, 4, (int) apvts.getRawParameterValue ("bars")->load())];
    if (wantBars != current.bars)
        pushPattern (mbl::resizeBars (current, wantBars), true);

    const int sc = (int) apvts.getRawParameterValue ("scale")->load();
    if (sc != lastScale)
    {
        for (auto& h : history) mbl::remapScale (h, lastScale, sc);
        auto p = current;
        mbl::remapScale (p, lastScale, sc);
        lastScale = sc;
        pushPattern (p, false);
    }
}

//==============================================================================
void MyBassLineProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    midi.clear();
    const int n = buffer.getNumSamples();
    buffer.clear();
    if (n == 0) return;

    if (patternDirty.load())
    {
        const juce::SpinLock::ScopedTryLockType sl (patternLock);
        if (sl.isLocked())
        {
            engine.setPattern (pending);
            patternDirty = false;
        }
    }

    double bpm = 124.0, ppq = 0.0;
    bool hostPlaying = false;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
        {
            if (auto b = pos->getBpm()) bpm = *b;
            hostPlaying = pos->getIsPlaying();
            if (auto q = pos->getPpqPosition()) ppq = *q;
        }

    const double stepsPerSample = bpm / 60.0 * 4.0 / getSampleRate();
    const bool preview = previewPlaying.load();
    if (preview && ! previewWasPlaying) previewPos = 0.0;
    previewWasPlaying = preview;

    double start = 0.0;
    bool playing = false;
    if (hostPlaying) { start = ppq * 4.0; playing = true; }
    else if (preview) { start = previewPos; playing = true; previewPos += n * stepsPerSample; }

    const auto settings = currentEngineSettings();
    float* L = buffer.getWritePointer (0);
    float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer (1) : nullptr;
    if (R != nullptr)
        engine.render (L, R, n, start, stepsPerSample, playing, settings);
    else
    {
        juce::HeapBlock<float> tmp ((size_t) n); // mono hosts only
        engine.render (L, tmp.get(), n, start, stepsPerSample, playing, settings);
    }

    const double len = engine.getPattern().lengthSteps();
    playheadStep = playing && len > 0 ? (float) std::fmod (std::fmod (start, len) + len, len) : -1.0f;
}

//==============================================================================
juce::String MyBassLineProcessor::describePattern() const
{
    const int key = (int) apvts.getRawParameterValue ("key")->load();
    const int sc = (int) apvts.getRawParameterValue ("scale")->load();
    const int st = (int) apvts.getRawParameterValue ("style")->load();
    return juce::String (mbl::keyName (key)) + " " + mbl::scaleDef (sc).name + " - " + mbl::styleName (st);
}

bool MyBassLineProcessor::writeMidiFile (const juce::File& file) const
{
    const int tpq = 960;
    const int key = (int) apvts.getRawParameterValue ("key")->load();
    const float swing = apvts.getRawParameterValue ("swing")->load();
    const int base = midiBase();

    juce::MidiMessageSequence seq;
    for (int i = 0; i < current.num; ++i)
    {
        const auto& nt = current.notes[i];
        const int note = juce::jlimit (0, 127, base + key + nt.semi);
        const double on = mbl::swungStep (nt.step, swing) * tpq / 4.0;
        double off = (nt.step + nt.len) * tpq / 4.0;
        if (i + 1 < current.num) off = std::min (off, mbl::swungStep (current.notes[i + 1].step, swing) * tpq / 4.0);
        off = std::max (off, on + tpq / 16.0);
        seq.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) nt.vel), on);
        seq.addEvent (juce::MidiMessage::noteOff (1, note), off);
    }
    seq.addEvent (juce::MidiMessage::endOfTrack(), current.lengthSteps() * tpq / 4.0);
    seq.updateMatchedPairs();

    juce::MidiFile mf;
    mf.setTicksPerQuarterNote (tpq);
    mf.addTrack (seq);

    file.deleteFile();
    juce::FileOutputStream os (file);
    if (! os.openedOk()) return false;
    return mf.writeTo (os);
}

juce::File MyBassLineProcessor::writeTempMidiFile() const
{
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("MyBassLine");
    dir.createDirectory();
    const int key = (int) apvts.getRawParameterValue ("key")->load();
    const int sc = (int) apvts.getRawParameterValue ("scale")->load();
    auto name = juce::String ("MyBassLine ") + mbl::keyName (key) + " " + mbl::scaleDef (sc).name
              + " " + juce::String (juce::Time::getCurrentTime().toMilliseconds() % 100000) + ".mid";
    auto f = dir.getChildFile (juce::File::createLegalFileName (name));
    writeMidiFile (f);
    return f;
}

bool MyBassLineProcessor::importMidiFile (const juce::File& file)
{
    juce::FileInputStream in (file);
    if (! in.openedOk()) return false;
    juce::MidiFile mf;
    if (! mf.readFrom (in)) return false;
    const int tf = mf.getTimeFormat();
    const double tpq = tf > 0 ? (double) tf : 960.0;

    std::vector<mbl::Generator::RawNote> raw;
    for (int t = 0; t < mf.getNumTracks(); ++t)
    {
        juce::MidiMessageSequence seq (*mf.getTrack (t));
        seq.updateMatchedPairs();
        for (int i = 0; i < seq.getNumEvents(); ++i)
        {
            const auto& m = seq.getEventPointer (i)->message;
            if (! m.isNoteOn()) continue;
            double offTime = seq.getTimeOfMatchingKeyUp (i);
            if (offTime <= m.getTimeStamp()) offTime = m.getTimeStamp() + tpq / 4.0;
            raw.push_back ({ m.getTimeStamp() / tpq, (offTime - m.getTimeStamp()) / tpq,
                             m.getNoteNumber(), (int) m.getVelocity() });
        }
    }
    if (raw.empty()) return false;

    // start the import at its first bar
    double first = 1e9;
    for (auto& r : raw) first = std::min (first, r.startBeats);
    const double shift = std::floor (first / 4.0) * 4.0;
    for (auto& r : raw) r.startBeats -= shift;

    const int key = (int) apvts.getRawParameterValue ("key")->load();
    const int sc = (int) apvts.getRawParameterValue ("scale")->load();
    auto p = mbl::Generator::fromMidi (raw, key, sc);

    // match the Bars setting to the imported length
    if (auto* bp = apvts.getParameter ("bars"))
        bp->setValueNotifyingHost (bp->convertTo0to1 ((float) barsIndexFor (p.bars)));

    pushPattern (p, true);
    return true;
}

//==============================================================================
juce::AudioProcessorEditor* MyBassLineProcessor::createEditor()
{
    return new MyBassLineEditor (*this);
}

void MyBassLineProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    juce::ValueTree pat ("PATTERN");
    pat.setProperty ("bars", current.bars, nullptr);
    for (int i = 0; i < current.num; ++i)
    {
        const auto& n = current.notes[i];
        juce::ValueTree nv ("N");
        nv.setProperty ("s", n.step, nullptr);
        nv.setProperty ("l", n.len, nullptr);
        nv.setProperty ("p", n.semi, nullptr);
        nv.setProperty ("v", n.vel, nullptr);
        nv.setProperty ("k", n.locked, nullptr);
        pat.appendChild (nv, nullptr);
    }
    state.appendChild (pat, nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void MyBassLineProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;
    auto tree = juce::ValueTree::fromXml (*xml);
    auto pat = tree.getChildWithName ("PATTERN");
    if (pat.isValid()) tree.removeChild (pat, nullptr);
    apvts.replaceState (tree);
    lastScale = (int) apvts.getRawParameterValue ("scale")->load();

    if (pat.isValid())
    {
        mbl::Pattern p;
        p.bars = juce::jlimit (1, 16, (int) pat.getProperty ("bars", 4));
        for (int i = 0; i < pat.getNumChildren() && p.num < mbl::kMaxNotes; ++i)
        {
            auto nv = pat.getChild (i);
            mbl::Note n;
            n.step = nv.getProperty ("s");
            n.len = nv.getProperty ("l");
            n.semi = nv.getProperty ("p");
            n.vel = nv.getProperty ("v");
            n.locked = nv.getProperty ("k");
            p.add (n);
        }
        p.sortAndFix();
        history.clear();
        historyIndex = -1;
        pushPattern (p, true);
        syncBarsParam();
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new MyBassLineProcessor();
}
