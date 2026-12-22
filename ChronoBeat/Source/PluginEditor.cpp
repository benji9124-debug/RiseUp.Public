#include "PluginEditor.h"

namespace
{
const juce::Colour bg       { 0xff101216 };
const juce::Colour panel    { 0xff1a1e25 };
const juce::Colour plotBg   { 0xff14171d };
const juce::Colour btnOff   { 0xff2a2f3a };
const juce::Colour textDim  { 0xff8a93a3 };
const juce::Colour timeCol  { 0xff3ddc84 };
const juce::Colour volCol   { 0xffff9f43 };

juce::Colour targetColour (bool isTime) { return isTime ? timeCol : volCol; }

const float kSnapValues[] = { 0.0f, 1.0f / 16.0f, 1.0f / 8.0f, 1.0f / 6.0f, 0.25f, 1.0f / 3.0f, 0.5f, 1.0f };
const char* kSnapNames[] = { "Off", "1/16 beat", "1/8 beat", "1/6 beat", "1/4 beat", "1/3 beat", "1/2 beat", "1 beat" };
constexpr int kNumSnap = 8;
}

//==============================================================================
// Slot grid
juce::Rectangle<float> SlotGrid::cell (int i) const
{
    const float w = getWidth() / 6.0f, h = getHeight() / 6.0f;
    return { (i % 6) * w, (i / 6) * h, w, h };
}

int SlotGrid::slotAt (juce::Point<float> p) const
{
    for (int i = 0; i < cb::kNumSlots; ++i)
        if (cell (i).contains (p)) return i;
    return -1;
}

void SlotGrid::paint (juce::Graphics& g)
{
    const auto& eng = proc.getEngine();
    const int active = time ? eng.activeTimeSlot.load() : eng.activeVolSlot.load();
    const int pending = time ? eng.pendingTimeSlot.load() : eng.pendingVolSlot.load();
    const auto col = targetColour (time);

    for (int i = 0; i < cb::kNumSlots; ++i)
    {
        auto r = cell (i).reduced (3.0f);
        const bool editing = proc.editIsTime == time && proc.editSlot == i;
        g.setColour (i == active ? col : btnOff);
        g.fillRoundedRectangle (r, 5.0f);
        if (i == pending)
        {
            g.setColour (col);
            g.drawRoundedRectangle (r.reduced (1.0f), 5.0f, 2.0f);
        }
        if (editing)
        {
            g.setColour (juce::Colours::white);
            g.drawRoundedRectangle (r, 5.0f, 2.0f);
        }
        const auto& set = time ? proc.bank().timeSet[i] : proc.bank().volSet[i];
        g.setColour (i == active ? juce::Colours::black : juce::Colours::white.withAlpha (0.85f));
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (juce::String (i + 1), r, juce::Justification::centred);
        // little markers for slot options
        g.setFont (juce::FontOptions (9.0f));
        juce::String flags;
        if (set.link) flags << "L";
        if (set.keyHeld) flags << "K";
        if (set.oneShot) flags << "1";
        if (flags.isNotEmpty()) g.drawText (flags, r.reduced (3.0f, 1.0f), juce::Justification::bottomRight);
    }
}

void SlotGrid::mouseDown (const juce::MouseEvent& e)
{
    const int slot = slotAt (e.position);
    if (slot < 0) return;

    if (e.mods.isPopupMenu()) { showMenu (slot); return; }
    if (e.mods.isMiddleButtonDown()) { rename (slot); return; }

    if (e.mods.isCtrlDown() && proc.editIsTime == time)
    {
        proc.swapSlots (time, proc.editSlot, slot);
        proc.editSlot = slot;
    }
    else proc.selectSlot (time, slot);

    if (onChange) onChange();
    repaint();
}

void SlotGrid::rename (int slot)
{
    proc.editIsTime = time;
    proc.editSlot = slot;
    if (auto* ed = findParentComponentOfClass<ChronoBeatEditor>())
    {
        ed->refreshSlotControls();
        ed->startRename();
    }
}

void SlotGrid::showMenu (int slot)
{
    auto& set = time ? proc.bank().timeSet[slot] : proc.bank().volSet[slot];
    juce::PopupMenu m;
    m.addSectionHeader ("Slot " + juce::String (slot + 1) + ": " + juce::String (set.name));
    m.addItem (1, "Rename");
    m.addItem (2, "Move slot left", slot > 0);
    m.addItem (3, "Move slot right", slot < cb::kNumSlots - 1);
    m.addSeparator();
    m.addItem (4, "Copy");
    m.addItem (5, "Paste", proc.hasSlotClipboard());
    m.addItem (6, "Reset to factory");
    m.addItem (7, "Clear");
    m.addSeparator();
    m.addItem (8, "Link with " + juce::String (time ? "Volume" : "Time") + " slot " + juce::String (slot + 1), true, set.link);
    m.addItem (9, "Key-held", true, set.keyHeld);
    m.addItem (10, "One-shot", true, set.oneShot);

    juce::Component::SafePointer<SlotGrid> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe, slot] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& self = *safe.getComponent();
        auto& p = self.proc;
        const bool t = self.time;
        p.editIsTime = t;
        p.editSlot = slot;
        auto& s = p.editSettings();
        switch (r)
        {
            case 1: self.rename (slot); return;
            case 2: p.swapSlots (t, slot, slot - 1); p.editSlot = slot - 1; break;
            case 3: p.swapSlots (t, slot, slot + 1); p.editSlot = slot + 1; break;
            case 4: p.copySlot(); break;
            case 5: p.pasteSlot(); break;
            case 6: p.pushUndo(); p.resetSlotToFactory (t, slot); break;
            case 7: p.pushUndo(); p.editEnvelope().setFlat (1.0f); s.setName ("Empty"); p.bankChanged(); break;
            case 8: p.pushUndo(); s.link = ! s.link; p.bankChanged(); break;
            case 9: p.pushUndo(); s.keyHeld = ! s.keyHeld; p.bankChanged(); break;
            case 10: p.pushUndo(); s.oneShot = ! s.oneShot; p.bankChanged(); break;
            default: break;
        }
        if (self.onChange) self.onChange();
        self.repaint();
    });
}

//==============================================================================
// Envelope editor
juce::Rectangle<float> EnvelopeEditor::plot() const
{
    return getLocalBounds().toFloat().reduced (8.0f).withTrimmedLeft (30.0f).withTrimmedBottom (14.0f);
}
float EnvelopeEditor::toX (float beats) const { auto p = plot(); return p.getX() + beats / cb::kBarBeats * p.getWidth(); }
float EnvelopeEditor::toY (float v) const     { auto p = plot(); return p.getY() + (1.0f - v) * p.getHeight(); }
float EnvelopeEditor::fromX (float px) const  { auto p = plot(); return juce::jlimit (0.0f, cb::kBarBeats, (px - p.getX()) / p.getWidth() * cb::kBarBeats); }
float EnvelopeEditor::fromY (float py) const  { auto p = plot(); return juce::jlimit (0.0f, 1.0f, 1.0f - (py - p.getY()) / p.getHeight()); }

float EnvelopeEditor::snapX (float beats, bool noSnap) const
{
    if (snapBeats <= 0.0f || noSnap) return beats;
    return juce::jlimit (0.0f, cb::kBarBeats, std::round (beats / snapBeats) * snapBeats);
}

juce::Point<float> EnvelopeEditor::handlePos (int i) const
{
    const auto& env = proc.editEnvelope();
    const auto& a = env.pts[i - 1];
    const auto& b = env.pts[i];
    const float mx = 0.5f * (a.x + b.x);
    const float t = 0.5f;
    const float y = a.y + (b.y - a.y) * cb::shape (b.type, t, b.tension);
    return { toX (mx), toY (y) };
}

int EnvelopeEditor::pointAt (juce::Point<float> pos) const
{
    const auto& env = proc.editEnvelope();
    int best = -1;
    float bestD = 8.0f;
    for (int i = 0; i < env.num; ++i)
    {
        const float d = pos.getDistanceFrom ({ toX (env.pts[i].x), toY (env.pts[i].y) });
        if (d < bestD) { bestD = d; best = i; }
    }
    return best;
}

int EnvelopeEditor::handleAt (juce::Point<float> pos) const
{
    const auto& env = proc.editEnvelope();
    for (int i = 1; i < env.num; ++i)
    {
        const auto& b = env.pts[i];
        if (b.type == cb::Hold || env.pts[i].x - env.pts[i - 1].x < 1.0e-4f) continue;
        if (pos.getDistanceFrom (handlePos (i)) < 7.0f) return i;
    }
    return -1;
}

void EnvelopeEditor::paint (juce::Graphics& g)
{
    const bool isTime = proc.editIsTime;
    const auto col = targetColour (isTime);
    const auto& env = proc.editEnvelope();
    const auto p = plot();

    g.setColour (plotBg);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 8.0f);

    // vertical grid: snap lines, beats
    if (snapBeats > 0.0f)
    {
        g.setColour (juce::Colours::white.withAlpha (0.04f));
        for (float x = 0; x <= cb::kBarBeats + 1e-4f; x += snapBeats)
            g.drawVerticalLine ((int) toX (x), p.getY(), p.getBottom());
    }
    g.setFont (juce::FontOptions (10.0f));
    for (int b = 0; b <= 4; ++b)
    {
        g.setColour (juce::Colours::white.withAlpha (b == 0 || b == 4 ? 0.3f : 0.15f));
        g.drawVerticalLine ((int) toX ((float) b), p.getY(), p.getBottom());
        if (b < 4)
        {
            g.setColour (textDim);
            g.drawText ("beat " + juce::String (b + 1), juce::Rectangle<float> (toX ((float) b) + 3, p.getBottom() + 1, 60, 12),
                        juce::Justification::left);
        }
    }

    // horizontal grid + labels
    if (isTime)
    {
        for (int k = 0; k <= 8; ++k)
        {
            const float y = toY (1.0f - k / cb::kTimeRangeBeats);
            g.setColour (juce::Colours::white.withAlpha (k == 4 ? 0.18f : 0.08f));
            g.drawHorizontalLine ((int) y, p.getX(), p.getRight());
            g.setColour (textDim);
            g.drawText (k == 0 ? "now" : "-" + juce::String (k), juce::Rectangle<float> (2, y - 6, 34, 12), juce::Justification::left);
        }
        // freeze guides (offset grows 1 beat per beat = playback stopped)
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        for (int x0 = 1; x0 < 4; ++x0)
            g.drawLine (toX ((float) x0), toY (1.0f), toX (4.0f), toY (1.0f - (4.0f - x0) / cb::kTimeRangeBeats));
        // safety line: in the first bar of a song nothing older than "now minus elapsed" exists
        g.setColour (juce::Colours::black.withAlpha (0.55f));
        g.drawLine (toX (0.0f), toY (1.0f), toX (4.0f), toY (0.5f), 2.0f);
    }
    else
    {
        for (int k = 0; k <= 4; ++k)
        {
            const float y = toY (k / 4.0f);
            g.setColour (juce::Colours::white.withAlpha (0.08f));
            g.drawHorizontalLine ((int) y, p.getX(), p.getRight());
            g.setColour (textDim);
            g.drawText (juce::String (k * 25) + "%", juce::Rectangle<float> (2, y - 6, 34, 12), juce::Justification::left);
        }
    }

    // the curve
    juce::Path curve, fill;
    const int steps = juce::jmax (64, (int) p.getWidth());
    for (int s = 0; s <= steps; ++s)
    {
        const float x = cb::kBarBeats * s / (float) steps;
        const float y = toY (env.eval (juce::jmin (x, cb::kBarBeats - 1.0e-4f)));
        if (s == 0) { curve.startNewSubPath (toX (x), y); fill.startNewSubPath (toX (x), p.getBottom()); }
        else curve.lineTo (toX (x), y);
        fill.lineTo (toX (x), y);
    }
    fill.lineTo (p.getRight(), p.getBottom());
    fill.closeSubPath();
    g.setColour (col.withAlpha (0.12f));
    g.fillPath (fill);
    g.setColour (col);
    g.strokePath (curve, juce::PathStrokeType (2.0f));

    // tension handles
    for (int i = 1; i < env.num; ++i)
    {
        if (env.pts[i].type == cb::Hold || env.pts[i].x - env.pts[i - 1].x < 1.0e-4f) continue;
        const auto h = handlePos (i);
        g.setColour (i == hoverHandle ? juce::Colours::white : col.withAlpha (0.6f));
        g.drawEllipse (h.x - 4, h.y - 4, 8, 8, 1.5f);
    }
    // points
    for (int i = 0; i < env.num; ++i)
    {
        const float r = (i == hoverPoint || i == dragPoint) ? 6.0f : 4.5f;
        g.setColour (i == hoverPoint || i == dragPoint ? juce::Colours::white : col);
        g.fillEllipse (toX (env.pts[i].x) - r, toY (env.pts[i].y) - r, r * 2, r * 2);
    }

    // playback locator
    const auto& eng = proc.getEngine();
    const int activeSlot = isTime ? eng.activeTimeSlot.load() : eng.activeVolSlot.load();
    const float px = isTime ? eng.timeX.load() : eng.volX.load();
    if (activeSlot == proc.editSlot && px >= 0.0f)
    {
        g.setColour (col.withAlpha (0.9f));
        g.fillRect (toX (px) - 1.0f, p.getY(), 2.0f, p.getHeight());
    }

    if (freeze)
    {
        g.setColour (juce::Colours::white.withAlpha (0.35f));
        g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
        g.drawText ("FROZEN", p.reduced (8), juce::Justification::topRight);
    }
}

void EnvelopeEditor::edited()
{
    proc.bankChanged();
    repaint();
    if (onEdit) onEdit();
}

void EnvelopeEditor::mouseDown (const juce::MouseEvent& e)
{
    if (freeze) return;
    auto& env = proc.editEnvelope();
    const int i = pointAt (e.position);
    const int h = i < 0 ? handleAt (e.position) : -1;

    auto addPointAt = [&]
    {
        proc.pushUndo();
        cb::Point np { snapX (fromX (e.position.x), e.mods.isAltDown()), fromY (e.position.y), 0.0f, cb::Single };
        if (np.x <= 0.0f) np.x = 0.001f;
        if (np.x >= cb::kBarBeats) np.x = cb::kBarBeats - 0.001f;
        if (env.addPoint (np))
        {
            for (int k = 0; k < env.num; ++k)
                if (env.pts[k].x == np.x && env.pts[k].y == np.y) { dragPoint = k; break; }
        }
        edited();
    };

    if (e.mods.isPopupMenu())
    {
        if (i >= 0) { showPointMenu (i); return; }
        if (h >= 0) { proc.pushUndo(); env.pts[h].tension = 0.0f; edited(); return; }
        addPointAt();
        return;
    }

    if (e.mods.isAltDown() && i >= 0)
    {
        proc.pushUndo();
        env.removePoint (i);
        edited();
        return;
    }
    if (i >= 0) { proc.pushUndo(); dragPoint = i; return; }
    if (h >= 0)
    {
        proc.pushUndo();
        dragHandle = h;
        dragStartTension = env.pts[h].tension;
        dragStartY = e.position.y;
        return;
    }
    if (drawMode)
    {
        proc.pushUndo();
        drawing = true;
        drawCells (e);
        return;
    }
    addPointAt();
}

void EnvelopeEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (freeze) return;
    auto& env = proc.editEnvelope();

    if (drawing) { drawCells (e); return; }

    if (dragPoint >= 0 && dragPoint < env.num)
    {
        auto& pt = env.pts[dragPoint];
        const bool first = dragPoint == 0, last = dragPoint == env.num - 1;
        float nx = snapX (fromX (e.position.x), e.mods.isAltDown());
        float ny = fromY (e.position.y);
        if (e.mods.isShiftDown()) ny = pt.y;   // Shift: no vertical movement
        if (e.mods.isCtrlDown()) nx = pt.x;    // Ctrl: no horizontal movement
        if (first) nx = 0.0f;
        if (last) nx = cb::kBarBeats;

        const float lo = dragPoint > 0 ? env.pts[dragPoint - 1].x : 0.0f;
        if (slideMode && ! first && ! last)
        {
            nx = juce::jmax (lo, nx);
            const float dx = nx - pt.x;
            for (int k = dragPoint + 1; k < env.num - 1; ++k)
                env.pts[k].x = juce::jlimit (nx, cb::kBarBeats, env.pts[k].x + dx);
        }
        else
        {
            const float hi = dragPoint < env.num - 1 ? env.pts[dragPoint + 1].x : cb::kBarBeats;
            nx = juce::jlimit (lo, hi, nx);
        }

        // pitch snap: make the slope from the previous point a whole number of semitones
        if (pitchSnap && proc.editIsTime && dragPoint > 0)
        {
            const auto& prev = env.pts[dragPoint - 1];
            const float dx = nx - prev.x;
            if (dx > 0.01f)
            {
                const float offPrev = (1.0f - prev.y) * cb::kTimeRangeBeats;
                const float offNew = (1.0f - ny) * cb::kTimeRangeBeats;
                float speed = 1.0f - (offNew - offPrev) / dx;
                const float sign = speed < 0 ? -1.0f : 1.0f;
                const float mag = std::fabs (speed);
                if (mag > 0.05f)
                {
                    const float semis = std::round (12.0f * std::log2 (mag));
                    speed = sign * std::pow (2.0f, semis / 12.0f);
                    const float off = offPrev + (1.0f - speed) * dx;
                    ny = juce::jlimit (0.0f, 1.0f, 1.0f - off / cb::kTimeRangeBeats);
                }
            }
        }

        pt.x = nx;
        pt.y = ny;
        edited();
        return;
    }

    if (dragHandle >= 0 && dragHandle < env.num)
    {
        const float sens = e.mods.isCtrlDown() ? 0.5f : 3.0f;
        const float dy = (dragStartY - e.position.y) / plot().getHeight() * sens;
        auto& b = env.pts[dragHandle];
        const auto& a = env.pts[dragHandle - 1];
        const float dir = b.y >= a.y ? -1.0f : 1.0f; // drag up = bulge up
        b.tension = juce::jlimit (-1.0f, 1.0f, dragStartTension + dy * dir);
        edited();
    }
}

void EnvelopeEditor::mouseUp (const juce::MouseEvent&)
{
    if (dragPoint >= 0 || drawing)
    {
        proc.editEnvelope().tidy();
        edited();
    }
    dragPoint = dragHandle = -1;
    drawing = false;
}

void EnvelopeEditor::mouseMove (const juce::MouseEvent& e)
{
    const int i = pointAt (e.position);
    const int h = i < 0 ? handleAt (e.position) : -1;
    if (i != hoverPoint || h != hoverHandle)
    {
        hoverPoint = i;
        hoverHandle = h;
        setMouseCursor (i >= 0 || h >= 0 ? juce::MouseCursor::PointingHandCursor
                                         : (freeze ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor));
        repaint();
    }
}

void EnvelopeEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (freeze) return;
    const int h = handleAt (e.position);
    if (h >= 0)
    {
        proc.pushUndo();
        proc.editEnvelope().pts[h].tension = 0.0f;
        edited();
    }
}

void EnvelopeEditor::drawCells (const juce::MouseEvent& e)
{
    auto& env = proc.editEnvelope();
    const float cellW = snapBeats > 0.0f ? snapBeats : 0.25f;
    const float x = juce::jlimit (0.0f, cb::kBarBeats - 1.0e-4f, fromX (e.position.x));
    const float c0 = std::floor (x / cellW) * cellW;
    const float c1 = juce::jmin (cb::kBarBeats, c0 + cellW);
    const float y = fromY (e.position.y);
    const bool pulse = e.mods.isShiftDown();
    const float rest = proc.editIsTime ? 1.0f : 0.0f;
    const float afterValue = env.eval (juce::jmin (c1, cb::kBarBeats - 1.0e-4f));

    cb::Envelope out;
    out.num = 0;
    bool hasC1 = false;
    for (int i = 0; i < env.num; ++i)
    {
        const auto& pt = env.pts[i];
        if (pt.x >= c0 && pt.x < c1 - 1.0e-5f) continue;
        if (std::fabs (pt.x - c1) < 1.0e-5f) hasC1 = true;
        out.pts[out.num++] = pt;
    }
    auto add = [&] (float px, float py) { if (out.num < cb::kMaxPoints) out.pts[out.num++] = { px, py, 0.0f, cb::Hold }; };
    add (c0, y);
    if (pulse) add (c0 + cellW * 0.5f, rest);
    if (c1 >= cb::kBarBeats - 1.0e-5f)
    {
        // last cell: make the end point hold this value
        for (int i = 0; i < out.num; ++i)
            if (out.pts[i].x >= cb::kBarBeats - 1.0e-5f) { out.pts[i].type = cb::Hold; out.pts[i].y = pulse ? rest : y; }
    }
    else if (! hasC1) add (c1, afterValue);

    if (out.num >= 2)
    {
        out.tidy();
        env = out;
        edited();
    }
}

void EnvelopeEditor::showPointMenu (int i)
{
    auto& env = proc.editEnvelope();
    juce::PopupMenu m;
    m.addSectionHeader ("Curve into this point");
    for (int c = 0; c < cb::NumCurves; ++c)
        m.addItem (100 + c, cb::curveName (c), i > 0, env.pts[i].type == c);
    m.addSeparator();
    m.addItem (2, "Reset tension", i > 0);
    m.addItem (1, "Delete point", i > 0 && i < env.num - 1);

    juce::Component::SafePointer<EnvelopeEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [safe, i] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& p = safe->proc;
        auto& e = p.editEnvelope();
        if (i >= e.num) return;
        p.pushUndo();
        if (r == 1) e.removePoint (i);
        else if (r == 2) e.pts[i].tension = 0.0f;
        else if (r >= 100) e.pts[i].type = r - 100;
        safe->edited();
    });
}

//==============================================================================
ChronoBeatEditor::Look::Look()
{
    setColour (juce::ComboBox::backgroundColourId, btnOff);
    setColour (juce::ComboBox::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::textColourId, juce::Colours::white);
    setColour (juce::ComboBox::arrowColourId, textDim);
    setColour (juce::PopupMenu::backgroundColourId, panel);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, timeCol.withAlpha (0.3f));
    setColour (juce::TextButton::buttonColourId, btnOff);
    setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffe8e8e8));
    setColour (juce::TextButton::textColourOffId, juce::Colours::white);
    setColour (juce::TextButton::textColourOnId, juce::Colours::black);
    setColour (juce::ToggleButton::tickColourId, timeCol);
    setColour (juce::ToggleButton::textColourId, juce::Colours::white);
    setColour (juce::Label::textColourId, textDim);
    setColour (juce::TextEditor::backgroundColourId, btnOff);
    setColour (juce::TextEditor::textColourId, juce::Colours::white);
}

void ChronoBeatEditor::Look::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                               float start, float end, juce::Slider& s)
{
    auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (4.0f);
    const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
    bounds = bounds.withSizeKeepingCentre (size, size);
    const auto c = bounds.getCentre();
    const float r = size * 0.5f;
    const bool clock = s.getProperties().contains ("clock");
    const auto col = s.getProperties().contains ("vol") ? volCol : timeCol;

    if (clock)
    {
        // scratching clock: a dial you drag up/down to offset time
        g.setColour (juce::Colour (0xff22262e));
        g.fillEllipse (bounds);
        g.setColour (juce::Colours::white.withAlpha (0.25f));
        for (int k = 0; k < 8; ++k)
        {
            const float a = k / 8.0f * juce::MathConstants<float>::twoPi;
            g.drawLine (c.x + std::sin (a) * r * 0.78f, c.y - std::cos (a) * r * 0.78f,
                        c.x + std::sin (a) * r * 0.92f, c.y - std::cos (a) * r * 0.92f, 2.0f);
        }
        const float a = pos * juce::MathConstants<float>::twoPi;
        g.setColour (col);
        g.drawLine (c.x, c.y, c.x + std::sin (a) * r * 0.75f, c.y - std::cos (a) * r * 0.75f, 3.0f);
        g.fillEllipse (c.x - 4, c.y - 4, 8, 8);
        return;
    }

    const float angle = start + pos * (end - start);
    juce::Path track, value;
    track.addCentredArc (c.x, c.y, r - 3, r - 3, 0.0f, start, end, true);
    value.addCentredArc (c.x, c.y, r - 3, r - 3, 0.0f, start, angle, true);
    g.setColour (btnOff);
    g.strokePath (track, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (col);
    g.strokePath (value, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const float br = r - 10.0f;
    g.setColour (juce::Colour (0xff2c323d));
    g.fillEllipse (c.x - br, c.y - br, br * 2, br * 2);
    juce::Path ptr;
    ptr.addRoundedRectangle (-1.5f, -br + 3.0f, 3.0f, br * 0.55f, 1.5f);
    g.setColour (juce::Colours::white);
    g.fillPath (ptr, juce::AffineTransform::rotation (angle).translated (c.x, c.y));
}

//==============================================================================
void ChronoBeatEditor::setupKnob (Knob& k, const juce::String& id, const juce::String& text)
{
    k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k.slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    k.slider.setPopupDisplayEnabled (true, true, this);
    addAndMakeVisible (k.slider);
    k.attach = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, k.slider);
    k.label.setText (text, juce::dontSendNotification);
    k.label.setJustificationType (juce::Justification::centred);
    k.label.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    addAndMakeVisible (k.label);
}

ChronoBeatEditor::ChronoBeatEditor (ChronoBeatProcessor& p)
    : AudioProcessorEditor (&p), proc (p), timeGrid (p, true), volGrid (p, false), envEditor (p)
{
    setLookAndFeel (&look);

    addAndMakeVisible (timeGrid);
    addAndMakeVisible (volGrid);
    addAndMakeVisible (envEditor);
    timeGrid.onChange = [this] { refreshSlotControls(); envEditor.repaint(); };
    volGrid.onChange = [this] { refreshSlotControls(); envEditor.repaint(); };
    envEditor.onEdit = [this] { timeGrid.repaint(); volGrid.repaint(); undoButton.setEnabled (proc.canUndo()); };

    // edit target
    for (auto* b : { &timeTarget, &volTarget }) { b->setClickingTogglesState (false); addAndMakeVisible (b); }
    timeTarget.onClick = [this]
    {
        proc.editIsTime = true;
        proc.editSlot = (int) proc.apvts.getRawParameterValue ("timeSlot")->load() - 1;
        refreshSlotControls(); envEditor.repaint(); timeGrid.repaint(); volGrid.repaint();
    };
    volTarget.onClick = [this]
    {
        proc.editIsTime = false;
        proc.editSlot = (int) proc.apvts.getRawParameterValue ("volSlot")->load() - 1;
        refreshSlotControls(); envEditor.repaint(); timeGrid.repaint(); volGrid.repaint();
    };

    // slot name (double-click to rename)
    slotName.setEditable (false, true, false);
    slotName.setFont (juce::FontOptions (16.0f, juce::Font::bold));
    slotName.setColour (juce::Label::textColourId, juce::Colours::white);
    slotName.setTooltip ("Double-click to rename this slot");
    slotName.onTextChange = [this]
    {
        proc.pushUndo();
        proc.editSettings().setName (slotName.getText().substring (0, 30).toRawUTF8());
        proc.bankChanged();
    };
    addAndMakeVisible (slotName);

    // editing tools
    for (int i = 0; i < kNumSnap; ++i) snapBox.addItem (kSnapNames[i], i + 1);
    snapBox.setSelectedId (5, juce::dontSendNotification);
    snapBox.onChange = [this] { envEditor.snapBeats = kSnapValues[juce::jlimit (0, kNumSnap - 1, snapBox.getSelectedId() - 1)]; envEditor.repaint(); };
    snapLabel.setText ("Snap", juce::dontSendNotification);
    addAndMakeVisible (snapBox);
    addAndMakeVisible (snapLabel);

    for (auto* b : { &drawButton, &slideButton, &freezeButton, &pitchButton })
    {
        b->setClickingTogglesState (true);
        addAndMakeVisible (b);
    }
    drawButton.setTooltip ("Drag across the editor to draw steps at the snap size (hold Shift for pulses)");
    slideButton.setTooltip ("Moving a point also moves every point after it");
    freezeButton.setTooltip ("Lock the envelope so clicks don't change it");
    pitchButton.setTooltip ("Time envelopes: snap slopes to whole semitones");
    drawButton.onClick = [this] { envEditor.drawMode = drawButton.getToggleState(); };
    slideButton.onClick = [this] { envEditor.slideMode = slideButton.getToggleState(); };
    freezeButton.onClick = [this] { envEditor.freeze = freezeButton.getToggleState(); envEditor.repaint(); };
    pitchButton.onClick = [this] { envEditor.pitchSnap = pitchButton.getToggleState(); };

    toolsButton.onClick = [this] { showToolsMenu(); };
    undoButton.onClick = [this] { proc.undo(); refreshSlotControls(); repaint(); envEditor.repaint(); };
    optionsButton.onClick = [this] { showOptionsMenu(); };
    compactButton.onClick = [this] { proc.compact = ! proc.compact; applyCompact(); };
    for (auto* b : { &toolsButton, &undoButton, &optionsButton, &compactButton }) addAndMakeVisible (b);

    // per-slot options
    for (int i = 0; i < cb::kNumSync; ++i)
    {
        trigSyncBox.addItem (cb::syncName (i), i + 1);
        posSyncBox.addItem (cb::syncName (i), i + 1);
    }
    trigLabel.setText ("Trigger sync", juce::dontSendNotification);
    posLabel.setText ("Position sync", juce::dontSendNotification);
    trigSyncBox.onChange = [this] { proc.pushUndo(); proc.editSettings().triggerSync = trigSyncBox.getSelectedId() - 1; proc.bankChanged(); };
    posSyncBox.onChange = [this] { proc.pushUndo(); proc.editSettings().positionSync = posSyncBox.getSelectedId() - 1; proc.bankChanged(); };
    linkToggle.onClick = [this] { proc.pushUndo(); proc.editSettings().link = linkToggle.getToggleState(); proc.bankChanged(); timeGrid.repaint(); volGrid.repaint(); };
    heldToggle.onClick = [this] { proc.pushUndo(); proc.editSettings().keyHeld = heldToggle.getToggleState(); proc.bankChanged(); timeGrid.repaint(); volGrid.repaint(); };
    oneShotToggle.onClick = [this] { proc.pushUndo(); proc.editSettings().oneShot = oneShotToggle.getToggleState(); proc.bankChanged(); timeGrid.repaint(); volGrid.repaint(); };
    linkToggle.setTooltip ("Selecting this slot also selects the slot with the same number in the other bank");
    heldToggle.setTooltip ("When triggered by MIDI, plays only while the key is held");
    oneShotToggle.setTooltip ("Plays one bar, then goes back to slot 1");
    for (juce::Component* c : { (juce::Component*) &trigSyncBox, (juce::Component*) &posSyncBox, (juce::Component*) &trigLabel,
                                (juce::Component*) &posLabel, (juce::Component*) &linkToggle, (juce::Component*) &heldToggle,
                                (juce::Component*) &oneShotToggle })
        addAndMakeVisible (c);

    // knobs
    setupKnob (timeMix, "timeMix", "TIME");
    setupKnob (volMix, "volMix", "VOLUME");
    setupKnob (attack, "attack", "ATT");
    setupKnob (release, "release", "REL");
    setupKnob (tension, "tension", "TNS");
    setupKnob (scratch, "scratch", "TIME OFFSET");
    for (auto* k : { &volMix, &attack, &release, &tension }) k->slider.getProperties().set ("vol", true);
    scratch.slider.getProperties().set ("clock", true);
    scratch.slider.setRotaryParameters (0.0f, juce::MathConstants<float>::twoPi, true);
    scratch.slider.setDoubleClickReturnValue (true, 0.0);
    scratch.slider.setMouseDragSensitivity (400);
    scratch.slider.setTooltip ("Drag up/down to scratch (offset playback back in time). Double-click to reset.");

    // hold
    holdButton.setClickingTogglesState (true);
    holdButton.setColour (juce::TextButton::buttonOnColourId, timeCol);
    holdAttach = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, "hold", holdButton);
    holdModeBox.addItemList ({ "Last bar", "Next bar" }, 1);
    holdModeAttach = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "holdMode", holdModeBox);
    holdButton.setTooltip ("Repeats a bar while on: the last bar, or the next bar that plays");
    addAndMakeVisible (holdButton);
    addAndMakeVisible (holdModeBox);

    refreshSlotControls();
    applyCompact();
    startTimerHz (30);
}

ChronoBeatEditor::~ChronoBeatEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void ChronoBeatEditor::startRename()
{
    slotName.showEditor();
}

void ChronoBeatEditor::refreshSlotControls()
{
    const auto& s = proc.editSettings();
    const auto col = targetColour (proc.editIsTime);
    timeTarget.setToggleState (proc.editIsTime, juce::dontSendNotification);
    volTarget.setToggleState (! proc.editIsTime, juce::dontSendNotification);
    timeTarget.setColour (juce::TextButton::buttonOnColourId, timeCol);
    volTarget.setColour (juce::TextButton::buttonOnColourId, volCol);
    if (! slotName.isBeingEdited())
        slotName.setText (juce::String (proc.editIsTime ? "Time " : "Volume ") + juce::String (proc.editSlot + 1) + ":  "
                              + juce::String (s.name), juce::dontSendNotification);
    slotName.setColour (juce::Label::textColourId, col);
    linkToggle.setToggleState (s.link, juce::dontSendNotification);
    heldToggle.setToggleState (s.keyHeld, juce::dontSendNotification);
    oneShotToggle.setToggleState (s.oneShot, juce::dontSendNotification);
    trigSyncBox.setSelectedId (s.triggerSync + 1, juce::dontSendNotification);
    posSyncBox.setSelectedId (s.positionSync + 1, juce::dontSendNotification);
    undoButton.setEnabled (proc.canUndo());
}

void ChronoBeatEditor::timerCallback()
{
    timeGrid.repaint();
    volGrid.repaint();
    envEditor.repaint();
    refreshSlotControls();
}

//==============================================================================
void ChronoBeatEditor::createSequence (float div)
{
    proc.pushUndo();
    auto& env = proc.editEnvelope();
    cb::presets::Builder b (env);
    if (proc.editIsTime)
    {
        b.p (0, cb::presets::off (0));
        for (int beat = 0; beat < 4; ++beat)
            for (float x = (float) beat; x < beat + 1.0f - 1.0e-4f; x += div)
                b.jump (x, cb::presets::off (x - beat));
        b.p (4, cb::presets::off (1.0f - div));
    }
    else
    {
        b.p (0, 1);
        cb::presets::gate (b, 0, 4, div, 0.5f);
        b.p (4, 0);
    }
    b.done();
    proc.editSettings().setName ("Sequence");
    proc.bankChanged();
}

void ChronoBeatEditor::analyzeAudioFile()
{
    chooser = std::make_unique<juce::FileChooser> ("Analyze an audio file",
        juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.wav;*.aif;*.aiff;*.flac;*.ogg");
    juce::Component::SafePointer<ChronoBeatEditor> safe (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe] (const juce::FileChooser& fc)
        {
            if (safe == nullptr) return;
            const auto file = fc.getResult();
            if (! file.existsAsFile()) return;
            juce::AudioFormatManager fm;
            fm.registerBasicFormats();
            std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
            if (reader == nullptr) return;
            const auto len = (int) juce::jmin<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 60.0));
            if (len < 64) return;
            juce::AudioBuffer<float> buf ((int) juce::jmin (2u, reader->numChannels), len);
            reader->read (&buf, 0, len, 0, true, buf.getNumChannels() > 1);

            constexpr int kWin = 64;
            float rms[kWin];
            float peak = 0.0f;
            for (int w = 0; w < kWin; ++w)
            {
                const int a = w * len / kWin, b = (w + 1) * len / kWin;
                double sum = 0;
                for (int c = 0; c < buf.getNumChannels(); ++c)
                    for (int i = a; i < b; ++i) sum += buf.getSample (c, i) * buf.getSample (c, i);
                rms[w] = (float) std::sqrt (sum / juce::jmax (1, (b - a) * buf.getNumChannels()));
                peak = juce::jmax (peak, rms[w]);
            }
            auto& p = safe->proc;
            p.pushUndo();
            auto& env = p.editEnvelope();
            env.num = 0;
            for (int w = 0; w <= kWin; ++w)
            {
                const float v = peak > 0 ? rms[juce::jmin (w, kWin - 1)] / peak : 1.0f;
                env.pts[env.num++] = { w * cb::kBarBeats / kWin, p.editIsTime ? 1.0f - (1.0f - v) * 0.25f : v, 0.0f, cb::Single };
            }
            env.tidy();
            p.editSettings().setName (file.getFileNameWithoutExtension().substring (0, 30).toRawUTF8());
            p.bankChanged();
            safe->refreshSlotControls();
        });
}

void ChronoBeatEditor::showToolsMenu()
{
    juce::PopupMenu scale, seq, m;
    scale.addItem (11, "50%");
    scale.addItem (12, "75%");
    scale.addItem (13, "125%");
    scale.addItem (14, "150%");
    seq.addItem (21, "1/4 beat (16ths)");
    seq.addItem (22, "1/2 beat (8ths)");
    seq.addItem (24, "1/3 beat (8th triplets)");
    seq.addItem (23, "1/8 beat (32nds)");
    seq.addItem (25, "1 beat");

    m.addItem (1, "Flip vertically");
    m.addSubMenu ("Scale levels", scale);
    m.addItem (2, "Normalize levels");
    m.addItem (3, "Decimate points");
    m.addItem (4, "Smooth up abrupt changes");
    m.addItem (5, "Turn all points smooth");
    m.addSubMenu ("Create sequence", seq);
    m.addItem (6, "Analyze audio file...");
    m.addSeparator();
    m.addItem (7, "Copy slot");
    m.addItem (8, "Paste slot", proc.hasSlotClipboard());
    m.addItem (9, "Reset slot to factory");
    m.addItem (10, "Clear slot");

    juce::Component::SafePointer<ChronoBeatEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&toolsButton), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& p = safe->proc;
        auto& env = p.editEnvelope();
        const bool isTime = p.editIsTime;
        auto level = [isTime] (float y) { return isTime ? 1.0f - y : y; };       // 0 = "rest" position
        auto unlevel = [isTime] (float v) { return cb::clamp01 (isTime ? 1.0f - v : v); };

        switch (r)
        {
            case 1: p.pushUndo(); for (int i = 0; i < env.num; ++i) env.pts[i].y = 1.0f - env.pts[i].y; break;
            case 11: case 12: case 13: case 14:
            {
                const float f = r == 11 ? 0.5f : r == 12 ? 0.75f : r == 13 ? 1.25f : 1.5f;
                p.pushUndo();
                for (int i = 0; i < env.num; ++i) env.pts[i].y = unlevel (level (env.pts[i].y) * f);
                break;
            }
            case 2:
            {
                float mx = 0.0f;
                for (int i = 0; i < env.num; ++i) mx = juce::jmax (mx, level (env.pts[i].y));
                if (mx > 1.0e-4f)
                {
                    p.pushUndo();
                    for (int i = 0; i < env.num; ++i) env.pts[i].y = unlevel (level (env.pts[i].y) / mx);
                }
                break;
            }
            case 3:
            {
                p.pushUndo();
                cb::Envelope out; out.num = 0;
                for (int i = 0; i < env.num; ++i)
                    if (i == 0 || i == env.num - 1 || (i % 2) == 0) out.pts[out.num++] = env.pts[i];
                out.tidy();
                env = out;
                break;
            }
            case 4:
                p.pushUndo();
                for (int i = 1; i < env.num; ++i)
                {
                    if (env.pts[i].type == cb::Hold) { env.pts[i].type = cb::Single; env.pts[i].tension = 0.0f; }
                    if (env.pts[i].x - env.pts[i - 1].x < 1.0e-4f && i < env.num - 1)
                        env.pts[i].x = juce::jmin (env.pts[i + 1].x, env.pts[i - 1].x + 1.0f / 32.0f);
                }
                env.tidy();
                break;
            case 5: p.pushUndo(); for (int i = 0; i < env.num; ++i) { env.pts[i].type = cb::Single; env.pts[i].tension = 0.0f; } break;
            case 21: safe->createSequence (0.25f); break;
            case 22: safe->createSequence (0.5f); break;
            case 23: safe->createSequence (0.125f); break;
            case 24: safe->createSequence (1.0f / 3.0f); break;
            case 25: safe->createSequence (1.0f); break;
            case 6: safe->analyzeAudioFile(); return;
            case 7: p.copySlot(); break;
            case 8: p.pasteSlot(); break;
            case 9: p.pushUndo(); p.resetSlotToFactory (isTime, p.editSlot); break;
            case 10: p.pushUndo(); env.setFlat (1.0f); p.editSettings().setName ("Empty"); break;
            default: break;
        }
        p.bankChanged();
        safe->refreshSlotControls();
        safe->repaint();
    });
}

void ChronoBeatEditor::showOptionsMenu()
{
    auto isOn = [this] (const char* id) { return proc.apvts.getRawParameterValue (id)->load() > 0.5f; };
    juce::PopupMenu m;
    m.addItem (1, "Trigger slots from MIDI notes", true, isOn ("midiTrig"));
    m.addItem (2, "Click reduction", true, isOn ("clickRed"));
    m.addItem (3, "Remove DC offset", true, isOn ("dc"));
    m.addItem (4, "HQ resampling", true, isOn ("hq"));
    m.addSeparator();
    m.addItem (5, "Compact mode", true, proc.compact);
    m.addSeparator();
    m.addItem (6, "Save state file...");
    m.addItem (7, "Load state file...");
    m.addItem (8, "Copy state");
    m.addItem (9, "Paste state");
    m.addSeparator();
    m.addItem (10, "Reset all slots to factory");

    juce::Component::SafePointer<ChronoBeatEditor> safe (this);
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&optionsButton), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& p = safe->proc;
        auto toggle = [&p] (const char* id)
        {
            if (auto* prm = p.apvts.getParameter (id))
            {
                prm->beginChangeGesture();
                prm->setValueNotifyingHost (prm->getValue() > 0.5f ? 0.0f : 1.0f);
                prm->endChangeGesture();
            }
        };
        switch (r)
        {
            case 1: toggle ("midiTrig"); break;
            case 2: toggle ("clickRed"); break;
            case 3: toggle ("dc"); break;
            case 4: toggle ("hq"); break;
            case 5: p.compact = ! p.compact; safe->applyCompact(); break;
            case 6:
                safe->chooser = std::make_unique<juce::FileChooser> ("Save ChronoBeat state",
                    juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("ChronoBeat state.cbstate"), "*.cbstate");
                safe->chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                                | juce::FileBrowserComponent::warnAboutOverwriting,
                    [safe] (const juce::FileChooser& fc)
                    {
                        if (safe == nullptr) return;
                        auto f = fc.getResult();
                        if (f != juce::File()) f.withFileExtension (".cbstate").replaceWithText (safe->proc.stateAsXmlText());
                    });
                break;
            case 7:
                safe->chooser = std::make_unique<juce::FileChooser> ("Load ChronoBeat state",
                    juce::File::getSpecialLocation (juce::File::userDocumentsDirectory), "*.cbstate");
                safe->chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                    [safe] (const juce::FileChooser& fc)
                    {
                        if (safe == nullptr) return;
                        const auto f = fc.getResult();
                        if (f.existsAsFile() && safe->proc.loadStateFromXmlText (f.loadFileAsString()))
                        {
                            safe->applyCompact();
                            safe->refreshSlotControls();
                            safe->repaint();
                        }
                    });
                break;
            case 8: juce::SystemClipboard::copyTextToClipboard (p.stateAsXmlText()); break;
            case 9:
                if (p.loadStateFromXmlText (juce::SystemClipboard::getTextFromClipboard()))
                    safe->applyCompact();
                break;
            case 10: p.resetAllToFactory(); break;
            default: break;
        }
        safe->refreshSlotControls();
        safe->repaint();
    });
}

void ChronoBeatEditor::applyCompact()
{
    const bool show = ! proc.compact;
    for (juce::Component* c : { (juce::Component*) &envEditor, (juce::Component*) &timeTarget, (juce::Component*) &volTarget,
                                (juce::Component*) &slotName, (juce::Component*) &snapBox, (juce::Component*) &snapLabel,
                                (juce::Component*) &drawButton, (juce::Component*) &slideButton, (juce::Component*) &freezeButton,
                                (juce::Component*) &pitchButton, (juce::Component*) &toolsButton, (juce::Component*) &undoButton,
                                (juce::Component*) &trigSyncBox, (juce::Component*) &posSyncBox, (juce::Component*) &trigLabel,
                                (juce::Component*) &posLabel, (juce::Component*) &linkToggle, (juce::Component*) &heldToggle,
                                (juce::Component*) &oneShotToggle })
        c->setVisible (show);
    compactButton.setButtonText (proc.compact ? "EXPAND" : "COMPACT");
    setSize (proc.compact ? 580 : 1200, 610);
    resized();
    repaint();
}

//==============================================================================
void ChronoBeatEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    auto header = getLocalBounds().reduced (14, 8).removeFromTop (34);
    g.setColour (juce::Colours::white);
    g.setFont (juce::FontOptions (24.0f, juce::Font::bold));
    g.drawText ("ChronoBeat", header, juce::Justification::centredLeft);

    g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
    g.setColour (timeCol);
    g.drawText ("TIME SLOTS", timeGrid.getBounds().translated (0, -18).withHeight (16), juce::Justification::left);
    g.setColour (volCol);
    g.drawText ("VOLUME SLOTS", volGrid.getBounds().translated (0, -18).withHeight (16), juce::Justification::left);

    // right panel background
    g.setColour (panel);
    auto right = getLocalBounds().reduced (14, 8);
    right.removeFromTop (42);
    g.fillRoundedRectangle (right.removeFromRight (230).toFloat(), 10.0f);
}

void ChronoBeatEditor::resized()
{
    auto r = getLocalBounds().reduced (14, 8);
    auto header = r.removeFromTop (34);
    optionsButton.setBounds (header.removeFromRight (90).reduced (0, 3));
    header.removeFromRight (8);
    compactButton.setBounds (header.removeFromRight (90).reduced (0, 3));
    r.removeFromTop (8);

    // left: slot grids
    auto left = r.removeFromLeft (270);
    left.removeFromTop (18);
    timeGrid.setBounds (left.removeFromTop (258));
    left.removeFromTop (24);
    volGrid.setBounds (left.removeFromTop (258));
    r.removeFromLeft (14);

    // right: knobs, scratch clock, hold
    auto right = r.removeFromRight (230).reduced (12, 10);
    r.removeFromRight (14);
    auto knobRow = [&right] (std::initializer_list<Knob*> ks)
    {
        auto row = right.removeFromTop (100);
        const int w = row.getWidth() / (int) ks.size();
        for (auto* k : ks)
        {
            auto a = row.removeFromLeft (w);
            k->label.setBounds (a.removeFromBottom (16));
            k->slider.setBounds (a.reduced (6));
        }
    };
    knobRow ({ &timeMix, &volMix });
    knobRow ({ &attack, &release });
    knobRow ({ &tension });
    {
        auto row = right.removeFromTop (130);
        scratch.label.setBounds (row.removeFromBottom (16));
        scratch.slider.setBounds (row.withSizeKeepingCentre (110, 110));
    }
    right.removeFromTop (10);
    holdButton.setBounds (right.removeFromTop (40));
    right.removeFromTop (6);
    holdModeBox.setBounds (right.removeFromTop (26));

    if (proc.compact) return;

    // centre: editor
    auto c = r;
    auto row1 = c.removeFromTop (30);
    timeTarget.setBounds (row1.removeFromLeft (80)); row1.removeFromLeft (4);
    volTarget.setBounds (row1.removeFromLeft (80)); row1.removeFromLeft (12);
    undoButton.setBounds (row1.removeFromRight (70)); row1.removeFromRight (6);
    toolsButton.setBounds (row1.removeFromRight (80)); row1.removeFromRight (6);
    slotName.setBounds (row1);
    c.removeFromTop (6);

    auto row2 = c.removeFromTop (28);
    snapLabel.setBounds (row2.removeFromLeft (40));
    snapBox.setBounds (row2.removeFromLeft (110)); row2.removeFromLeft (10);
    drawButton.setBounds (row2.removeFromLeft (70)); row2.removeFromLeft (6);
    slideButton.setBounds (row2.removeFromLeft (70)); row2.removeFromLeft (6);
    freezeButton.setBounds (row2.removeFromLeft (76)); row2.removeFromLeft (6);
    pitchButton.setBounds (row2.removeFromLeft (100));
    c.removeFromTop (8);

    auto bottom = c.removeFromBottom (30);
    c.removeFromBottom (8);
    envEditor.setBounds (c);

    linkToggle.setBounds (bottom.removeFromLeft (64));
    heldToggle.setBounds (bottom.removeFromLeft (90));
    oneShotToggle.setBounds (bottom.removeFromLeft (90));
    bottom.removeFromLeft (8);
    trigLabel.setBounds (bottom.removeFromLeft (84));
    trigSyncBox.setBounds (bottom.removeFromLeft (96).reduced (0, 2));
    bottom.removeFromLeft (8);
    posLabel.setBounds (bottom.removeFromLeft (90));
    posSyncBox.setBounds (bottom.removeFromLeft (96).reduced (0, 2));
}
