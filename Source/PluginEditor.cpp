#include "PluginEditor.h"

namespace
{
const juce::Colour bg       { 0xff14161b };
const juce::Colour panel    { 0xff1f232b };
const juce::Colour accent   { 0xffffc233 };
const juce::Colour textDim  { 0xff8a93a3 };
const juce::Colour btnOff   { 0xff2a2f3a };

const char* modeDescription (int m)
{
    static const char* d[riseup::NumModes] = {
        "Wider and airier: high-pass, stereo spread, reverb and echoes",
        "Shimmer bloom: big octave-up reverb swells in",
        "Swirl: flanger plus auto-pan that speeds up",
        "Disappear: the dry sound dissolves into a huge thin wash",
        "Pitch rise: up to +12 semitones",
        "Tunnel: resonant band-pass that climbs",
        "Classic riser: pitch up, thin out, echoes build",
        "Echoes pile up towards endless feedback",
        "Gate speeds up: 1/4, 1/8, 1/16, 1/32",
        "Lo-fi crush with a fast metallic flange",
        "Low-pass closes down with quarter-note pumping",
        "Everything at once"
    };
    return (m >= 0 && m < riseup::NumModes) ? d[m] : "";
}
} // namespace

//==============================================================================
void RiseUpEditor::KnobLook::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                               float sliderPos, float startAngle, float endAngle,
                                               juce::Slider&)
{
    auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (6.0f);
    const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
    bounds = bounds.withSizeKeepingCentre (size, size);
    const auto centre = bounds.getCentre();
    const float radius = size * 0.5f;
    const float angle = startAngle + sliderPos * (endAngle - startAngle);

    // track + value arc
    const float arcR = radius - 4.0f;
    juce::Path track, value;
    track.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
    value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, angle, true);
    g.setColour (btnOff);
    g.strokePath (track, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (accent);
    g.strokePath (value, juce::PathStrokeType (6.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // knob body
    const float bodyR = radius - 16.0f;
    juce::ColourGradient grad (juce::Colour (0xff3a404c), centre.x, centre.y - bodyR,
                               juce::Colour (0xff15181d), centre.x, centre.y + bodyR, false);
    g.setGradientFill (grad);
    g.fillEllipse (centre.x - bodyR, centre.y - bodyR, bodyR * 2.0f, bodyR * 2.0f);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawEllipse (centre.x - bodyR, centre.y - bodyR, bodyR * 2.0f, bodyR * 2.0f, 2.0f);

    // pointer
    juce::Path pointer;
    const float pLen = bodyR * 0.75f;
    pointer.addRoundedRectangle (-2.5f, -bodyR + 8.0f, 5.0f, pLen * 0.5f, 2.5f);
    g.setColour (juce::Colours::white.withAlpha (0.9f));
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
}

//==============================================================================
RiseUpEditor::RiseUpEditor (RiseUpProcessor& p)
    : AudioProcessorEditor (&p), proc (p)
{
    amountKnob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    amountKnob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    amountKnob.setLookAndFeel (&knobLook);
    amountKnob.setMouseDragSensitivity (300);
    addAndMakeVisible (amountKnob);
    amountAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "amount", amountKnob);

    outputKnob.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    outputKnob.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    outputKnob.setLookAndFeel (&knobLook);
    outputKnob.setDoubleClickReturnValue (true, 0.0);
    addAndMakeVisible (outputKnob);
    outputAttach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, "output", outputKnob);

    for (int i = 0; i < riseup::NumModes; ++i)
    {
        auto* b = modeButtons.add (new juce::TextButton (riseup::modeName (i)));
        b->setColour (juce::TextButton::buttonColourId, btnOff);
        b->setColour (juce::TextButton::buttonOnColourId, accent);
        b->setColour (juce::TextButton::textColourOffId, juce::Colours::white.withAlpha (0.85f));
        b->setColour (juce::TextButton::textColourOnId, juce::Colours::black);
        b->setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
        b->onClick = [this, i] { selectMode (i); };
        addAndMakeVisible (b);
    }

    percentLabel.setJustificationType (juce::Justification::centred);
    percentLabel.setFont (juce::FontOptions (26.0f, juce::Font::bold));
    percentLabel.setColour (juce::Label::textColourId, accent);
    addAndMakeVisible (percentLabel);

    descLabel.setJustificationType (juce::Justification::centred);
    descLabel.setFont (juce::FontOptions (14.0f));
    descLabel.setColour (juce::Label::textColourId, textDim);
    addAndMakeVisible (descLabel);

    outLabel.setJustificationType (juce::Justification::centred);
    outLabel.setFont (juce::FontOptions (12.0f));
    outLabel.setColour (juce::Label::textColourId, textDim);
    addAndMakeVisible (outLabel);

    setSize (780, 420);
    timerCallback();
    startTimerHz (30);
}

RiseUpEditor::~RiseUpEditor()
{
    stopTimer();
    amountKnob.setLookAndFeel (nullptr);
    outputKnob.setLookAndFeel (nullptr);
}

void RiseUpEditor::selectMode (int index)
{
    if (auto* param = proc.apvts.getParameter ("mode"))
    {
        param->beginChangeGesture();
        param->setValueNotifyingHost (param->convertTo0to1 ((float) index));
        param->endChangeGesture();
    }
    timerCallback();
}

void RiseUpEditor::timerCallback()
{
    const int mode = (int) proc.apvts.getRawParameterValue ("mode")->load();
    if (mode != shownMode)
    {
        shownMode = mode;
        for (int i = 0; i < modeButtons.size(); ++i)
            modeButtons[i]->setToggleState (i == mode, juce::dontSendNotification);
        descLabel.setText (modeDescription (mode), juce::dontSendNotification);
    }

    const float amount = proc.apvts.getRawParameterValue ("amount")->load();
    percentLabel.setText (juce::String (juce::roundToInt (amount * 100.0f)) + "%", juce::dontSendNotification);

    const float outDb = proc.apvts.getRawParameterValue ("output")->load();
    outLabel.setText ("OUT " + juce::String (outDb, 1) + " dB", juce::dontSendNotification);
}

void RiseUpEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);

    auto area = getLocalBounds().reduced (16);
    auto header = area.removeFromTop (44);

    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (28.0f, juce::Font::bold));
    g.drawText ("RISEUP", header.removeFromLeft (200), juce::Justification::centredLeft);

    g.setColour (textDim);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText ("BUILD-UP PROCESSOR", header, juce::Justification::centredRight);

    g.setColour (panel);
    g.fillRoundedRectangle (area.toFloat(), 12.0f);
}

void RiseUpEditor::resized()
{
    auto area = getLocalBounds().reduced (16);
    area.removeFromTop (44);
    area.reduce (18, 14);

    descLabel.setBounds (area.removeFromBottom (24));
    area.removeFromBottom (6);

    const int sideW = 250;
    auto left = area.removeFromLeft (sideW);
    auto right = area.removeFromRight (sideW);
    auto centre = area;

    // centre: big knob, percentage under it
    auto pctArea = centre.removeFromBottom (36);
    percentLabel.setBounds (pctArea);
    const int knobSize = juce::jmin (centre.getWidth(), centre.getHeight());
    amountKnob.setBounds (centre.withSizeKeepingCentre (knobSize, knobSize));

    // output trim, bottom-right corner of the right column
    auto outArea = right.removeFromBottom (86);
    outLabel.setBounds (outArea.removeFromBottom (18));
    outputKnob.setBounds (outArea.withSizeKeepingCentre (68, 68));

    auto layoutButtons = [this] (juce::Rectangle<int> r, int firstIndex)
    {
        const int rows = 3, cols = 2, gap = 10;
        r = r.withSizeKeepingCentre (r.getWidth(), juce::jmin (r.getHeight(), rows * 44 + (rows - 1) * gap));
        const int bw = (r.getWidth() - gap) / cols;
        const int bh = (r.getHeight() - (rows - 1) * gap) / rows;
        for (int i = 0; i < 6; ++i)
        {
            const int row = i / cols, col = i % cols;
            modeButtons[firstIndex + i]->setBounds (r.getX() + col * (bw + gap),
                                                    r.getY() + row * (bh + gap), bw, bh);
        }
    };

    layoutButtons (left, 0);
    layoutButtons (right, 6);
}
