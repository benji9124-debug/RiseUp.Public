#include "PluginEditor.h"

namespace
{
const juce::Colour bg        { 0xff111318 };
const juce::Colour panel     { 0xff1b1f27 };
const juce::Colour gridDark  { 0xff151920 };
const juce::Colour accent    { 0xff3ee6a8 };
const juce::Colour textDim   { 0xff8a93a3 };
const juce::Colour btnOff    { 0xff2a2f3a };
constexpr int kGutter = 34;
}

//==============================================================================
// Pattern display
void PatternView::pitchRange (int& lo, int& hi) const
{
    const auto& p = proc.getPattern();
    lo = 0; hi = 12;
    for (int i = 0; i < p.num; ++i)
    {
        lo = juce::jmin (lo, p.notes[i].semi);
        hi = juce::jmax (hi, p.notes[i].semi);
    }
    lo -= 1; hi += 1;
    while (hi - lo < 14) { --lo; ++hi; }
}

juce::Rectangle<float> PatternView::noteRect (int i, int lo, int hi) const
{
    const auto& p = proc.getPattern();
    auto area = getLocalBounds().toFloat().withTrimmedLeft ((float) kGutter).reduced (2.0f);
    const float stepW = area.getWidth() / (float) p.lengthSteps();
    const float rowH = area.getHeight() / (float) (hi - lo + 1);
    const auto& n = p.notes[i];
    return { area.getX() + n.step * stepW + 1.0f, area.getY() + (hi - n.semi) * rowH + 1.0f,
             juce::jmax (3.0f, n.len * stepW - 2.0f), juce::jmax (3.0f, rowH - 2.0f) };
}

int PatternView::noteAt (juce::Point<float> pos) const
{
    int lo, hi;
    pitchRange (lo, hi);
    const auto& p = proc.getPattern();
    for (int i = 0; i < p.num; ++i)
        if (noteRect (i, lo, hi).expanded (2.0f).contains (pos)) return i;
    return -1;
}

void PatternView::paint (juce::Graphics& g)
{
    const auto& p = proc.getPattern();
    auto bounds = getLocalBounds().toFloat();
    g.setColour (gridDark);
    g.fillRoundedRectangle (bounds, 8.0f);

    int lo, hi;
    pitchRange (lo, hi);
    auto area = bounds.withTrimmedLeft ((float) kGutter).reduced (2.0f);
    const int L = p.lengthSteps();
    const float stepW = area.getWidth() / (float) L;
    const float rowH = area.getHeight() / (float) (hi - lo + 1);
    const int key = (int) proc.apvts.getRawParameterValue ("key")->load();
    const auto& sc = mbl::scaleDef ((int) proc.apvts.getRawParameterValue ("scale")->load());

    // rows: shade scale notes, mark roots
    for (int s = lo; s <= hi; ++s)
    {
        const float y = area.getY() + (hi - s) * rowH;
        const int pc = mbl::posMod (s, 12);
        bool inScale = false;
        for (int k = 0; k < sc.n; ++k) inScale |= (sc.semis[k] == pc);
        if (pc == 0)
        {
            g.setColour (accent.withAlpha (0.08f));
            g.fillRect (area.getX(), y, area.getWidth(), rowH);
            g.setColour (textDim);
            g.setFont (juce::FontOptions (11.0f));
            const int octaveNum = mbl::floorDiv (s, 12) + 2;
            g.drawText (juce::String (mbl::keyName (key)) + juce::String (octaveNum),
                        juce::Rectangle<float> (2.0f, y, (float) kGutter - 4.0f, rowH), juce::Justification::centredRight);
        }
        else if (inScale)
        {
            g.setColour (juce::Colours::white.withAlpha (0.025f));
            g.fillRect (area.getX(), y, area.getWidth(), rowH);
        }
    }

    // columns
    for (int s = 0; s <= L; ++s)
    {
        const float x = area.getX() + s * stepW;
        const float a = (s % 16 == 0) ? 0.35f : (s % 4 == 0) ? 0.16f : 0.05f;
        g.setColour (juce::Colours::white.withAlpha (a));
        g.drawVerticalLine ((int) x, area.getY(), area.getBottom());
    }

    // notes
    for (int i = 0; i < p.num; ++i)
    {
        auto r = noteRect (i, lo, hi);
        const auto& n = p.notes[i];
        auto c = n.locked ? juce::Colours::white : accent.withAlpha (0.55f + 0.45f * (n.vel / 127.0f));
        g.setColour (c);
        g.fillRoundedRectangle (r, 3.0f);
        if (i == hover)
        {
            g.setColour (juce::Colours::white);
            g.drawRoundedRectangle (r.expanded (1.0f), 3.0f, 1.5f);
        }
    }

    if (p.num == 0)
    {
        g.setColour (textDim);
        g.setFont (juce::FontOptions (16.0f));
        g.drawText ("Press ROLL to write a bassline", area, juce::Justification::centred);
    }

    // playhead
    const float ph = proc.playheadStep.load();
    if (ph >= 0.0f)
    {
        g.setColour (juce::Colours::white.withAlpha (0.8f));
        const float x = area.getX() + ph * stepW;
        g.fillRect (x - 1.0f, area.getY(), 2.0f, area.getHeight());
    }
}

void PatternView::mouseDown (const juce::MouseEvent& e)
{
    const int i = noteAt (e.position);
    if (i >= 0) proc.toggleLock (i);
    repaint();
}

void PatternView::mouseMove (const juce::MouseEvent& e)
{
    const int i = noteAt (e.position);
    if (i != hover)
    {
        hover = i;
        setMouseCursor (i >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void PatternView::mouseExit (const juce::MouseEvent&)
{
    hover = -1;
    repaint();
}

//==============================================================================
void DragMidiBox::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    g.setColour (dragging ? accent.withAlpha (0.25f) : btnOff);
    g.fillRoundedRectangle (r, 8.0f);
    juce::Path border;
    border.addRoundedRectangle (r, 8.0f);
    juce::Path dashed;
    const float dashes[] = { 6.0f, 4.0f };
    juce::PathStrokeType (1.5f).createDashedStroke (dashed, border, dashes, 2);
    g.setColour (accent);
    g.fillPath (dashed);
    g.setFont (juce::FontOptions (15.0f, juce::Font::bold));
    g.drawText ("DRAG MIDI", r.removeFromTop (r.getHeight() * 0.6f), juce::Justification::centredBottom);
    g.setColour (textDim);
    g.setFont (juce::FontOptions (11.0f));
    g.drawText ("into FL Studio", r, juce::Justification::centredTop);
}

void DragMidiBox::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging || e.getDistanceFromDragStart() < 5) return;
    dragging = true;
    repaint();
    const auto file = proc.writeTempMidiFile();
    if (file.existsAsFile())
        juce::DragAndDropContainer::performExternalDragDropOfFiles (juce::StringArray (file.getFullPathName()), false, this);
}

//==============================================================================
MyBassLineEditor::Look::Look()
{
    setColour (juce::ComboBox::backgroundColourId, btnOff);
    setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::textColourId, juce::Colours::white);
    setColour (juce::ComboBox::arrowColourId, accent);
    setColour (juce::PopupMenu::backgroundColourId, panel);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.3f));
    setColour (juce::TextButton::buttonColourId, btnOff);
    setColour (juce::TextButton::buttonOnColourId, accent);
    setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    setColour (juce::ToggleButton::tickColourId, accent);
    setColour (juce::ToggleButton::textColourId, juce::Colours::white);
    setColour (juce::Label::textColourId, textDim);
}

void MyBassLineEditor::Look::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                               float sliderPos, float startAngle, float endAngle, juce::Slider&)
{
    auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (3.0f);
    const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
    bounds = bounds.withSizeKeepingCentre (size, size);
    const auto c = bounds.getCentre();
    const float r = size * 0.5f - 3.0f;
    const float angle = startAngle + sliderPos * (endAngle - startAngle);

    juce::Path track, value;
    track.addCentredArc (c.x, c.y, r, r, 0.0f, startAngle, endAngle, true);
    value.addCentredArc (c.x, c.y, r, r, 0.0f, startAngle, angle, true);
    g.setColour (btnOff);
    g.strokePath (track, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (accent);
    g.strokePath (value, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float br = r - 7.0f;
    g.setColour (juce::Colour (0xff2c323d));
    g.fillEllipse (c.x - br, c.y - br, br * 2.0f, br * 2.0f);
    juce::Path ptr;
    ptr.addRoundedRectangle (-1.5f, -br + 3.0f, 3.0f, br * 0.55f, 1.5f);
    g.setColour (juce::Colours::white);
    g.fillPath (ptr, juce::AffineTransform::rotation (angle).translated (c.x, c.y));
}

//==============================================================================
void MyBassLineEditor::setupKnob (Knob& k, const juce::String& id, const juce::String& text)
{
    k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k.slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    k.slider.setPopupDisplayEnabled (true, true, this);
    k.slider.setLookAndFeel (&look);
    addAndMakeVisible (k.slider);
    k.attach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, k.slider);
    k.label.setText (text, juce::dontSendNotification);
    k.label.setJustificationType (juce::Justification::centred);
    k.label.setFont (juce::FontOptions (12.0f));
    addAndMakeVisible (k.label);
}

void MyBassLineEditor::setupCombo (Combo& c, const juce::String& id, const juce::String& text)
{
    if (auto* p = dynamic_cast<juce::AudioParameterChoice*> (proc.apvts.getParameter (id)))
        c.box.addItemList (p->choices, 1);
    c.box.setLookAndFeel (&look);
    addAndMakeVisible (c.box);
    c.attach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, id, c.box);
    c.label.setText (text, juce::dontSendNotification);
    c.label.setFont (juce::FontOptions (12.0f));
    addAndMakeVisible (c.label);
}

MyBassLineEditor::MyBassLineEditor (MyBassLineProcessor& p)
    : AudioProcessorEditor (&p), proc (p), patternView (p), dragBox (p)
{
    setLookAndFeel (&look);

    setupCombo (style, "style", "STYLE");
    setupCombo (key, "key", "KEY");
    setupCombo (scale, "scale", "SCALE");
    setupCombo (bars, "bars", "BARS");
    setupCombo (sound, "sound", "SOUND");
    setupCombo (midiOct, "midiOct", "MIDI OCTAVE");

    setupKnob (density, "density", "Density");
    setupKnob (movement, "movement", "Movement");
    setupKnob (octaves, "octaves", "Octaves");
    setupKnob (length, "length", "Length");
    setupKnob (fills, "variation", "Fills");
    setupKnob (swing, "swing", "Swing");
    setupKnob (tone, "tone", "Tone");
    setupKnob (octave, "octave", "Octave");
    setupKnob (bassVol, "bassVol", "Bass");
    setupKnob (drumVol, "drumVol", "Drums");

    addAndMakeVisible (patternView);
    addAndMakeVisible (dragBox);

    drumsAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "drums", drumsToggle);
    addAndMakeVisible (drumsToggle);

    rollButton.setColour (juce::TextButton::buttonColourId, accent);
    rollButton.setColour (juce::TextButton::textColourOffId, juce::Colours::black);
    rollButton.onClick   = [this] { proc.roll(); };
    mutateButton.onClick = [this] { proc.mutate(); };
    backButton.onClick   = [this] { proc.goBack(); };
    fwdButton.onClick    = [this] { proc.goForward(); };
    unlockButton.onClick = [this] { proc.clearLocks(); };
    playButton.onClick   = [this] { proc.previewPlaying = ! proc.previewPlaying.load(); };

    rollButton.setTooltip ("Write a new bassline (white notes you clicked stay put)");
    mutateButton.setTooltip ("Make a variation of the current bassline");

    importButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Import a MIDI bassline",
            juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.mid;*.midi");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this] (const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (f.existsAsFile() && ! proc.importMidiFile (f))
                    infoLabel.setText ("Couldn't read notes from that MIDI file", juce::dontSendNotification);
            });
    };

    saveButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Save bassline as MIDI",
            juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("MyBassLine.mid"), "*.mid");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                  | juce::FileBrowserComponent::warnAboutOverwriting,
            [this] (const juce::FileChooser& fc)
            {
                auto f = fc.getResult();
                if (f == juce::File()) return;
                f = f.withFileExtension (".mid");
                infoLabel.setText (proc.writeMidiFile (f) ? "Saved " + f.getFileName() : "Couldn't save the file",
                                   juce::dontSendNotification);
            });
    };

    for (auto* b : { &rollButton, &mutateButton, &backButton, &fwdButton, &unlockButton, &playButton, &importButton, &saveButton })
        addAndMakeVisible (b);

    infoLabel.setJustificationType (juce::Justification::centredRight);
    infoLabel.setFont (juce::FontOptions (13.0f));
    addAndMakeVisible (infoLabel);

    setSize (1000, 600);
    startTimerHz (30);
}

MyBassLineEditor::~MyBassLineEditor()
{
    stopTimer();
    for (auto* k : { &density, &movement, &octaves, &length, &fills, &swing, &tone, &octave, &bassVol, &drumVol })
        k->slider.setLookAndFeel (nullptr);
    for (auto* c : { &style, &key, &scale, &bars, &sound, &midiOct })
        c->box.setLookAndFeel (nullptr);
    setLookAndFeel (nullptr);
}

void MyBassLineEditor::timerCallback()
{
    const int v = proc.patternVersion.load();
    const bool versionChanged = v != shownVersion;
    if (versionChanged)
    {
        shownVersion = v;
        const int locked = proc.getPattern().numLocked();
        unlockButton.setButtonText (locked > 0 ? "UNLOCK (" + juce::String (locked) + ")" : "UNLOCK");
        unlockButton.setEnabled (locked > 0);
        infoLabel.setText (proc.describePattern() + "   |   roll " + juce::String (proc.getHistoryIndex() + 1)
                               + " of " + juce::String (proc.getHistorySize()),
                           juce::dontSendNotification);
    }
    backButton.setEnabled (proc.canGoBack());
    fwdButton.setEnabled (proc.canGoForward());
    playButton.setButtonText (proc.previewPlaying.load() ? "STOP" : "PLAY");
    playButton.setToggleState (proc.previewPlaying.load(), juce::dontSendNotification);
    patternView.repaint();
}

void MyBassLineEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    auto r = getLocalBounds().reduced (14);
    auto header = r.removeFromTop (40);
    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (26.0f, juce::Font::bold));
    g.drawText ("MyBassLine", header.removeFromLeft (220), juce::Justification::centredLeft);

    // bottom panels
    auto bottom = getLocalBounds().reduced (14).removeFromBottom (150);
    g.setColour (panel);
    auto genP = bottom.removeFromLeft (bottom.getWidth() * 47 / 100);
    g.fillRoundedRectangle (genP.toFloat(), 10.0f);
    bottom.removeFromLeft (10);
    auto midiP = bottom.removeFromRight (190);
    bottom.removeFromRight (10);
    g.fillRoundedRectangle (bottom.toFloat(), 10.0f);
    g.fillRoundedRectangle (midiP.toFloat(), 10.0f);

    g.setColour (textDim);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    g.drawText ("GENERATE", genP.reduced (12, 6).removeFromTop (14), juce::Justification::left);
    g.drawText ("PREVIEW SOUND", bottom.reduced (12, 6).removeFromTop (14), juce::Justification::left);
    g.drawText ("MIDI", midiP.reduced (12, 6).removeFromTop (14), juce::Justification::left);
}

void MyBassLineEditor::resized()
{
    auto r = getLocalBounds().reduced (14);
    auto header = r.removeFromTop (40);
    header.removeFromLeft (220);
    infoLabel.setBounds (header);

    r.removeFromTop (6);
    auto comboRow = r.removeFromTop (46);
    auto placeCombo = [] (Combo& c, juce::Rectangle<int> area)
    {
        c.label.setBounds (area.removeFromTop (16));
        c.box.setBounds (area.reduced (0, 2));
    };
    const int cw = 170;
    placeCombo (style, comboRow.removeFromLeft (cw)); comboRow.removeFromLeft (10);
    placeCombo (key, comboRow.removeFromLeft (80));   comboRow.removeFromLeft (10);
    placeCombo (scale, comboRow.removeFromLeft (cw)); comboRow.removeFromLeft (10);
    placeCombo (bars, comboRow.removeFromLeft (100));

    auto bottom = r.removeFromBottom (150);
    r.removeFromBottom (10);

    auto buttons = r.removeFromBottom (44);
    r.removeFromBottom (10);
    patternView.setBounds (r);

    rollButton.setBounds (buttons.removeFromLeft (200)); buttons.removeFromLeft (10);
    mutateButton.setBounds (buttons.removeFromLeft (110)); buttons.removeFromLeft (10);
    backButton.setBounds (buttons.removeFromLeft (44)); buttons.removeFromLeft (6);
    fwdButton.setBounds (buttons.removeFromLeft (44)); buttons.removeFromLeft (10);
    unlockButton.setBounds (buttons.removeFromLeft (120));
    playButton.setBounds (buttons.removeFromRight (110));

    // generate panel
    auto genP = bottom.removeFromLeft (bottom.getWidth() * 47 / 100).reduced (10, 6);
    genP.removeFromTop (16);
    {
        Knob* ks[] = { &density, &movement, &octaves, &length, &fills, &swing };
        const int w = genP.getWidth() / 6;
        for (auto* k : ks)
        {
            auto a = genP.removeFromLeft (w);
            k->label.setBounds (a.removeFromBottom (18));
            k->slider.setBounds (a.reduced (4));
        }
    }
    bottom.removeFromLeft (10);

    // midi panel
    auto midiP = bottom.removeFromRight (190).reduced (10, 6);
    bottom.removeFromRight (10);
    midiP.removeFromTop (16);
    dragBox.setBounds (midiP.removeFromTop (52));
    midiP.removeFromTop (6);
    auto midiButtons = midiP.removeFromTop (26);
    importButton.setBounds (midiButtons.removeFromLeft (midiButtons.getWidth() / 2 - 3));
    midiButtons.removeFromLeft (6);
    saveButton.setBounds (midiButtons);
    midiP.removeFromTop (4);
    midiOct.label.setBounds (midiP.removeFromLeft (80));
    midiOct.box.setBounds (midiP.reduced (0, 2));

    // sound panel
    auto snd = bottom.reduced (10, 6);
    snd.removeFromTop (16);
    auto left = snd.removeFromLeft (110);
    sound.label.setBounds (left.removeFromTop (16));
    sound.box.setBounds (left.removeFromTop (28));
    left.removeFromTop (10);
    drumsToggle.setBounds (left.removeFromTop (26));
    {
        Knob* ks[] = { &tone, &octave, &bassVol, &drumVol };
        const int w = snd.getWidth() / 4;
        for (auto* k : ks)
        {
            auto a = snd.removeFromLeft (w);
            k->label.setBounds (a.removeFromBottom (18));
            k->slider.setBounds (a.reduced (4));
        }
    }
}
