// VOX Effects (WOLLER) - editor.
#include "PluginEditor.h"

using namespace colours;

static juce::Font boldFont (float size) { return juce::Font (juce::FontOptions (size, juce::Font::bold)); }

static juce::String noteName (int midi)
{
    static const char* n[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    return midi < 0 ? juce::String() : juce::String (n[midi % 12]) + juce::String (midi / 12 - 1);
}

static void glowRect (juce::Graphics& g, juce::Rectangle<float> r, float corner, juce::Colour c, float strength = 1.0f)
{
    for (int i = 4; i >= 1; --i)
    {
        g.setColour (c.withAlpha (0.07f * strength * (5 - i)));
        g.drawRoundedRectangle (r.expanded ((float) i * 1.5f), corner + (float) i, 2.0f);
    }
    g.setColour (c);
    g.drawRoundedRectangle (r, corner, 1.6f);
}

// ================================================================== LookAndFeel
VoxLookAndFeel::VoxLookAndFeel()
{
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::arrowColourId, red);
    setColour (juce::PopupMenu::backgroundColourId, panel2);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, redDim);
    setColour (juce::PopupMenu::highlightedTextColourId, juce::Colours::white);
    setColour (juce::Label::textColourId, text);
    setColour (juce::Slider::textBoxTextColourId, text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, redDim);
    setColour (juce::Label::outlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::outlineWhenEditingColourId, red);
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::AlertWindow::backgroundColourId, panel);
    setColour (juce::AlertWindow::textColourId, text);
    setColour (juce::AlertWindow::outlineColourId, red);
    setColour (juce::TextEditor::backgroundColourId, bg);
    setColour (juce::TextEditor::textColourId, text);
    setColour (juce::TextEditor::outlineColourId, line);
    setColour (juce::TextEditor::focusedOutlineColourId, red);
}

void VoxLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&)
{
    const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h).reduced (6.0f);
    const float rad = std::min (r.getWidth(), r.getHeight()) / 2.0f;
    const auto c = r.getCentre();
    const float ang = a0 + pos * (a1 - a0);
    juce::Path track, val;
    track.addCentredArc (c.x, c.y, rad - 2, rad - 2, 0, a0, a1, true);
    val.addCentredArc (c.x, c.y, rad - 2, rad - 2, 0, a0, ang, true);
    g.setColour (line);
    g.strokePath (track, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (red.withAlpha (0.25f));
    g.strokePath (val, juce::PathStrokeType (8.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (red);
    g.strokePath (val, juce::PathStrokeType (3.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    const float kr = rad - 9;
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2b2b33), c.x, c.y - kr, juce::Colour (0xff0b0b0e), c.x, c.y + kr, false));
    g.fillEllipse (c.x - kr, c.y - kr, kr * 2, kr * 2);
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.drawEllipse (c.x - kr, c.y - kr, kr * 2, kr * 2, 1.0f);
    g.setColour (red);
    g.drawLine (c.x + std::sin (ang) * kr * 0.35f, c.y - std::cos (ang) * kr * 0.35f, c.x + std::sin (ang) * kr * 0.9f, c.y - std::cos (ang) * kr * 0.9f, 2.5f);
}

void VoxLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&, bool over, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (3.0f);
    const bool on = b.getToggleState();
    const bool big = b.getProperties()["big"];
    g.setColour (on || big ? (down ? redDim : juce::Colour (0xff1c0a0e)) : (down ? panel2.brighter (0.1f) : panel2));
    g.fillRoundedRectangle (r, 6.0f);
    if (on || big) glowRect (g, r, 6.0f, red, over ? 1.4f : 1.0f);
    else
    {
        g.setColour (over ? red.withAlpha (0.7f) : line);
        g.drawRoundedRectangle (r, 6.0f, 1.2f);
    }
    if (! b.isEnabled()) { g.setColour (bg.withAlpha (0.6f)); g.fillRoundedRectangle (r, 6.0f); }
}

void VoxLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const bool big = b.getProperties()["big"];
    g.setFont (boldFont (big ? 18.0f : 13.5f));
    g.setColour (! b.isEnabled() ? textDim.withAlpha (0.5f) : (b.getToggleState() || big ? juce::Colours::white : text));
    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4), juce::Justification::centred, 1);
}

void VoxLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& cb)
{
    auto r = juce::Rectangle<float> (0, 0, (float) w, (float) h).reduced (2.0f);
    g.setColour (panel2);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (cb.isMouseOver (true) ? red : line);
    g.drawRoundedRectangle (r, 5.0f, 1.2f);
    juce::Path p;
    const float ax = (float) w - 16.0f, ay = (float) h * 0.5f;
    p.addTriangle (ax - 5, ay - 3, ax + 5, ay - 3, ax, ay + 4);
    g.setColour (red);
    g.fillPath (p);
}

// ================================================================== WaveView
void WaveView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (bg);
    g.fillRoundedRectangle (r, 8.0f);
    if (dropHover) glowRect (g, r.reduced (1.0f), 8.0f, red, 1.5f);
    else { g.setColour (line); g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f); }

    if (title.isNotEmpty())
    {
        g.setFont (boldFont (11.0f));
        g.setColour (red);
        g.drawText (title, r.reduced (10, 6).toNearestInt(), juce::Justification::topLeft);
    }
    if (info.isNotEmpty())
    {
        g.setFont (boldFont (12.5f));
        g.setColour (text);
        g.drawText (info, r.reduced (10, 5).toNearestInt(), juce::Justification::topRight);
    }
    if (audio == nullptr || audio->size() == 0)
    {
        g.setFont (boldFont (16.0f));
        g.setColour (dropHover ? red : textDim);
        g.drawFittedText (emptyText, getLocalBounds().reduced (20), juce::Justification::centred, 2);
        return;
    }
    auto wr = r.reduced (10.0f, 18.0f).withTrimmedTop (4.0f);
    const int n = audio->size();
    const float mid = wr.getCentreY(), hh = wr.getHeight() * 0.5f;

    if (showBars && bpm > 0)
    {
        const double spb = sampleRate * 60.0 / bpm;
        for (int b = 0; b * spb < n; ++b)
        {
            const float x = wr.getX() + (float) (b * spb / n) * wr.getWidth();
            g.setColour (b % 4 == 0 ? line.brighter (0.3f) : line.withAlpha (0.5f));
            g.drawVerticalLine ((int) x, wr.getY(), wr.getBottom());
            if (b % 4 == 0)
            {
                g.setFont (boldFont (10.0f));
                g.setColour (textDim);
                g.drawText (juce::String (b / 4 + 1), (int) x + 3, (int) wr.getBottom() - 12, 30, 12, juce::Justification::left);
            }
        }
    }
    const int W = (int) wr.getWidth();
    juce::Path wave;
    for (int px = 0; px < W; ++px)
    {
        const int s0 = (int) ((juce::int64) px * n / W), s1 = std::max (s0 + 1, (int) ((juce::int64) (px + 1) * n / W));
        float mx = 0.0f;
        for (int i = s0; i < s1 && i < n; ++i) mx = std::max ({ mx, std::abs (audio->ch[0][(size_t) i]), std::abs (audio->ch[1][(size_t) i]) });
        const float x = wr.getX() + (float) px;
        const bool greyed = shadeStart >= 0 && (s0 < shadeStart || s0 >= shadeEnd);
        g.setColour (greyed ? textDim.withAlpha (0.35f) : red);
        g.drawVerticalLine ((int) x, mid - mx * hh, mid + mx * hh + 1.0f);
    }
    if (shadeStart >= 0)
    {
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        const float x0 = wr.getX() + wr.getWidth() * (float) shadeStart / n, x1 = wr.getX() + wr.getWidth() * (float) shadeEnd / n;
        g.fillRect (juce::Rectangle<float> (wr.getX(), wr.getY(), x0 - wr.getX(), wr.getHeight()));
        g.fillRect (juce::Rectangle<float> (x1, wr.getY(), wr.getRight() - x1, wr.getHeight()));
        if (trimMarkers)
        {
            for (int side = 0; side < 2; ++side)
            {
                const float x = side == 0 ? x0 : x1;
                const bool manual = side == 0 ? trimManualIn : trimManualOut;
                const auto col = manual ? juce::Colours::white : textDim;
                g.setColour (col.withAlpha (0.9f));
                g.fillRect (x - 0.75f, r.getY() + 3, 1.5f, r.getHeight() - 6);
                const juce::Rectangle<float> flag = side == 0 ? juce::Rectangle<float> (x, r.getBottom() - 17, 26, 14) : juce::Rectangle<float> (x - 30, r.getBottom() - 17, 30, 14);
                g.fillRoundedRectangle (flag, 3.0f);
                g.setColour (bg);
                g.setFont (boldFont (9.5f));
                g.drawText (side == 0 ? "IN" : "OUT", flag.toNearestInt(), juce::Justification::centred);
            }
        }
    }
    if (markerSample > 0)
    {
        const float x = wr.getX() + wr.getWidth() * (float) markerSample / n;
        g.setColour (red.withAlpha (0.3f));
        g.fillRect (x - 3.0f, r.getY() + 4, 6.0f, r.getHeight() - 8);
        g.setColour (juce::Colours::white);
        g.fillRect (x - 1.0f, r.getY() + 4, 2.0f, r.getHeight() - 8);
        g.setFont (boldFont (10.0f));
        g.drawText ("VOCAL", (int) x + 4, (int) r.getY() + 4, 60, 12, juce::Justification::left);
    }
    if (selA >= 0.0 && selB > selA)
    {
        const float x0 = wr.getX() + wr.getWidth() * (float) selA, x1 = wr.getX() + wr.getWidth() * (float) selB;
        g.setColour (red.withAlpha (0.16f));
        g.fillRect (juce::Rectangle<float> (x0, r.getY() + 3, x1 - x0, r.getHeight() - 6));
        g.setColour (red);
        g.fillRect (x0 - 1.0f, r.getY() + 3, 2.0f, r.getHeight() - 6);
        g.fillRect (x1 - 1.0f, r.getY() + 3, 2.0f, r.getHeight() - 6);
        g.fillRoundedRectangle (x0 - 5.0f, r.getY() + 3, 10.0f, 14.0f, 3.0f);
        g.fillRoundedRectangle (x1 - 5.0f, r.getY() + 3, 10.0f, 14.0f, 3.0f);
        g.setFont (boldFont (10.0f));
        g.setColour (juce::Colours::white);
        g.drawText ("HIGHLIGHT", (int) x0 + 8, (int) r.getY() + 4, 80, 12, juce::Justification::left);
    }
    if (hint.isNotEmpty())
    {
        g.setFont (boldFont (11.0f));
        g.setColour (textDim);
        g.drawText (hint, r.reduced (10, 4).toNearestInt(), juce::Justification::topRight);
    }
    if (playhead >= 0.0)
    {
        g.setColour (juce::Colours::white.withAlpha (0.8f));
        g.drawVerticalLine ((int) (wr.getX() + wr.getWidth() * (float) playhead), r.getY() + 3, r.getBottom() - 3);
    }
}

// ================================================================== EffectTile
int WaveView::trimHit (juce::Point<float> p) const
{
    if (! trimMarkers || shadeStart < 0 || audio == nullptr || audio->size() == 0) return -1;
    if (p.y < (float) getHeight() - 26.0f) return -1;   // handles live along the bottom edge
    const auto wr = waveArea();
    const float xIn = wr.getX() + wr.getWidth() * (float) shadeStart / audio->size();
    const float xOut = wr.getX() + wr.getWidth() * (float) shadeEnd / audio->size();
    const float dIn = std::min (std::abs (p.x - xIn), std::abs (p.x - (xIn + 13.0f)));
    const float dOut = std::min (std::abs (p.x - xOut), std::abs (p.x - (xOut - 15.0f)));
    if (dIn < 14.0f && dIn <= dOut) return 0;
    if (dOut < 16.0f) return 1;
    return -1;
}

void WaveView::mouseDown (const juce::MouseEvent& e)
{
    dragMode = 0;
    if (audio == nullptr || audio->size() == 0) return;
    const int th = trimHit (e.position);
    if (th >= 0)
    {
        if (e.mods.isAltDown()) { if (onTrimAuto) onTrimAuto (th == 1); return; }   // Option-click: back to automatic
        dragMode = th == 0 ? 4 : 5;
        return;
    }
    if (! selectable) return;
    const auto wr = waveArea();
    auto xOf = [&] (double f) { return wr.getX() + wr.getWidth() * (float) f; };
    const float x = e.position.x;
    if (selA >= 0.0 && std::abs (x - xOf (selA)) < 7.0f) dragMode = 1;
    else if (selA >= 0.0 && std::abs (x - xOf (selB)) < 7.0f) dragMode = 2;
    else { dragMode = 3; anchor = fracAt (x); }
}

void WaveView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragMode == 0) { if (onDrag) onDrag (e); return; }
    const double f = fracAt (e.position.x);
    if (dragMode == 4 || dragMode == 5)
    {
        const int n = audio->size(), gap = std::max (16, n / 100);
        const int smp = juce::roundToInt (f * n);
        if (dragMode == 4) shadeStart = juce::jlimit (0, shadeEnd - gap, smp);
        else shadeEnd = juce::jlimit (shadeStart + gap, n, smp);
        repaint();
        return;
    }
    if (dragMode == 1) selA = std::min (f, selB - 0.002);
    else if (dragMode == 2) selB = std::max (f, selA + 0.002);
    else
    {
        if (e.getDistanceFromDragStart() < 3) return;
        selA = std::min (anchor, f);
        selB = std::max (anchor, f);
    }
    repaint();
}

void WaveView::mouseUp (const juce::MouseEvent& e)
{
    if ((dragMode == 4 || dragMode == 5) && e.getDistanceFromDragStart() >= 2 && onTrimMoved && audio != nullptr)
    {
        onTrimMoved (dragMode == 5, (double) (dragMode == 5 ? shadeEnd : shadeStart) / audio->size());
        dragMode = 0;
        return;
    }
    if (dragMode == 0 && ! selectable && onClickAt && e.getDistanceFromDragStart() < 4 && audio != nullptr && audio->size() > 0)
    {
        onClickAt (fracAt (e.position.x));   // result: click to jump
        return;
    }
    const bool moved = dragMode == 1 || dragMode == 2 || (dragMode == 3 && e.getDistanceFromDragStart() >= 3);
    if (moved && selA >= 0.0 && selB > selA && onSelectionChanged) onSelectionChanged (selA, selB);
    dragMode = 0;
}

void WaveView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int th = trimHit (e.position);
    if (th >= 0) { if (onTrimRemoved) onTrimRemoved (th == 1); return; }   // double-click a marker: no trim on that side
    if (! selectable || selA < 0.0) return;
    selA = selB = -1.0;
    repaint();
    if (onSelectionCleared) onSelectionCleared();
}

void ResetButton::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (1.5f);
    const auto col = isMouseOver() ? juce::Colours::white : red;
    juce::Path arc;
    const auto c = r.getCentre();
    const float rad = std::min (r.getWidth(), r.getHeight()) * 0.38f;
    arc.addCentredArc (c.x, c.y, rad, rad, 0.0f, -2.4f, 2.0f, true);
    g.setColour (col);
    g.strokePath (arc, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    // arrowhead at the start of the arc
    const float ax = c.x + rad * std::sin (-2.4f), ay = c.y - rad * std::cos (-2.4f);
    juce::Path head;
    head.addTriangle (ax - 3.5f, ay - 1.0f, ax + 2.0f, ay - 3.0f, ax + 0.5f, ay + 3.0f);
    g.fillPath (head);
}

void EffectTile::paint (juce::Graphics& g)
{
    if (dim) g.beginTransparencyLayer (0.3f);
    auto r = getLocalBounds().toFloat().reduced (2.0f);
    g.setColour (on ? juce::Colour (0xff1a080c) : panel2);
    g.fillRoundedRectangle (r, 6.0f);
    if (selected) glowRect (g, r, 6.0f, on ? red : juce::Colours::white.withAlpha (0.7f), 0.8f);
    else { g.setColour (on ? redDim : line); g.drawRoundedRectangle (r, 6.0f, 1.2f); }
    const auto led = ledArea().toFloat().withSizeKeepingCentre (14, 14);
    if (on)
    {
        for (int i = 3; i >= 1; --i) { g.setColour (red.withAlpha (0.15f * (4 - i))); g.fillEllipse (led.expanded ((float) i * 2.5f)); }
        g.setColour (red);
        g.fillEllipse (led);
        g.setColour (juce::Colours::white.withAlpha (0.7f));
        g.fillEllipse (led.reduced (4.5f).translated (-1, -1));
    }
    else
    {
        g.setColour (bg);
        g.fillEllipse (led);
        g.setColour (textDim.withAlpha (0.6f));
        g.drawEllipse (led, 1.2f);
    }
    g.setFont (boldFont (13.5f));
    g.setColour (on ? juce::Colours::white : textDim);
    g.drawFittedText (name, getLocalBounds().withTrimmedLeft (34).withTrimmedRight (4), juce::Justification::centredLeft, 1, 0.75f);
    if (dim) g.endTransparencyLayer();
}

void EffectTile::mouseUp (const juce::MouseEvent& e)
{
    if (! getLocalBounds().contains (e.getPosition())) return;
    if (ledArea().contains (e.getPosition()))
    {
        if (onToggle) onToggle();
        if (onSelect) onSelect();
    }
    else if (onSelect) onSelect();
}

// ================================================================== DragHandle
void DragHandle::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat().reduced (3.0f);
    g.setColour (enabled ? juce::Colour (0xff1c0a0e) : panel2);
    g.fillRoundedRectangle (r, 6.0f);
    if (enabled) glowRect (g, r, 6.0f, red, isMouseOver() ? 1.5f : 1.0f);
    else { g.setColour (line); g.drawRoundedRectangle (r, 6.0f, 1.2f); }
    // grip dots
    g.setColour (enabled ? red : textDim);
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 2; ++j) g.fillEllipse (r.getX() + 12 + j * 6.0f, r.getCentreY() - 7 + i * 6.0f, 3.0f, 3.0f);
    g.setFont (boldFont (13.5f));
    g.setColour (enabled ? juce::Colours::white : textDim);
    g.drawText ("DRAG TO ABLETON  =>", r.withTrimmedLeft (30).toNearestInt(), juce::Justification::centred);
}

void DragHandle::mouseDrag (const juce::MouseEvent& e)
{
    if (! enabled || started || e.getDistanceFromDragStart() < 6) return;
    started = true;
    if (onStartDrag) onStartDrag();
}

// ================================================================== Editor
VoxEditor::VoxEditor (VoxProcessor& p) : proc (p)
{
    setLookAndFeel (&lnf);

    bpmLabel.setFont (boldFont (14.0f));
    bpmLabel.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (bpmLabel);

    recipes.setTextWhenNothingSelected ("RECIPES");
    recipes.onChange = [this] {
        if (updatingUi) return;
        const auto name = recipes.getText();
        if (name.isNotEmpty() && proc.loadRecipe (name)) setStatus ("Loaded recipe: " + name + (proc.hasSource() ? "" : ". Drop a vocal in to hear it."));
    };
    addAndMakeVisible (recipes);

    saveRecipeBtn.onClick = [this] {
        auto* w = new juce::AlertWindow ("Save recipe", "Saves which effects are on and all their settings (no audio).", juce::MessageBoxIconType::NoIcon, this);
        w->addTextEditor ("name", "My Recipe", "Name:");
        w->addButton ("SAVE", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton ("CANCEL", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->setLookAndFeel (&lnf);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int res) {
            if (res == 1)
            {
                const auto name = w->getTextEditorContents ("name").trim();
                if (proc.saveRecipe (name)) { refreshRecipes(); setStatus ("Saved recipe: " + name); }
                else setStatus ("Couldn't save that recipe. Try a different name.", true);
            }
        }), true);
    };
    addAndMakeVisible (saveRecipeBtn);

    // source
    sourceView.emptyText = "DROP VOCAL HERE\n(from Ableton or Finder)";
    sourceView.title = "SOURCE";
    sourceView.selectable = true;
    sourceView.onSelectionChanged = [this] (double a, double b) {
        const double dur = proc.getSourceSeconds();
        proc.setSelection (a * dur, b * dur);
        setStatus ("Highlighted " + juce::String ((b - a) * dur, 2) + " s for FREEZE RISER. Double-click to clear.");
    };
    sourceView.onSelectionCleared = [this] { proc.clearSelection(); setStatus ("Highlight cleared: FREEZE RISER uses the whole vocal."); };
    sourceView.onTrimMoved = [this] (bool out, double f) {
        const double sec = f * proc.getSourceSeconds();
        proc.setTrimPoint (out, sec);
        setStatus (juce::String (out ? "Trim OUT" : "Trim IN") + " set at " + juce::String (sec, 2) + " s. Double-click it to remove the trim, Option-click for automatic.");
    };
    sourceView.onTrimRemoved = [this] (bool out) {
        proc.setTrimPoint (out, out ? proc.getSourceSeconds() : 0.0);
        setStatus (out ? "No trim at the end: the whole tail is kept. Option-click OUT for automatic." : "No trim at the start. Option-click IN for automatic.");
    };
    sourceView.onTrimAuto = [this] (bool out) {
        proc.setTrimAuto (out);
        setStatus (juce::String (out ? "Trim OUT" : "Trim IN") + " is automatic again.");
    };
    addAndMakeVisible (sourceView);
    browseBtn.onClick = [this] {
        chooser = std::make_unique<juce::FileChooser> ("Choose a vocal", juce::File(), "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc) {
            if (fc.getResult().existsAsFile()) loadFile (fc.getResult());
        });
    };
    addAndMakeVisible (browseBtn);
    sourcePlayBtn.onClick = [this] {
        if (! proc.hasSource()) { setStatus ("Drop a vocal in first.", true); return; }
        proc.setPreviewingSource (! proc.isPreviewingSource());
        if (proc.isPreviewingSource()) setStatus (proc.hasSelection() ? "Playing the highlight, dry." : "Playing the original vocal, dry.");
    };
    addAndMakeVisible (sourcePlayBtn);
    for (auto* l : { &origKeyLabel, &newKeyLabel })
    {
        l->setFont (boldFont (11.0f));
        l->setColour (juce::Label::textColourId, red);
        l->setJustificationType (juce::Justification::centredRight);
        addAndMakeVisible (l);
    }
    origKeyLabel.setText ("ORIGINAL KEY", juce::dontSendNotification);
    newKeyLabel.setText ("NEW KEY", juce::dontSendNotification);
    origKeyStatus.setFont (boldFont (11.0f));
    origKeyStatus.setColour (juce::Label::textColourId, textDim);
    addAndMakeVisible (origKeyStatus);
    origKeyBox.onChange = [this] {
        if (updatingUi) return;
        proc.setOriginalKeyOverride (origKeyBox.getSelectedId() <= 1 ? -1 : origKeyBox.getSelectedId() - 2);
    };
    newKeyBox.onChange = [this] {
        if (updatingUi) return;
        const int idx = newKeyBox.getSelectedId() <= 1 ? -1 : newKeyBox.getSelectedId() - 2;
        proc.setNewKey (idx);
        if (idx >= 0) setStatus ("Moving the vocal to " + newKeyBox.getText() + ". The bottom KEY adds on top (leave it at 0 normally).");
    };
    addAndMakeVisible (origKeyBox);
    addAndMakeVisible (newKeyBox);
    sourceInfo.setFont (boldFont (13.0f));
    sourceInfo.setColour (juce::Label::textColourId, textDim);
    sourceInfo.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (sourceInfo);

    // length
    for (int i = 0; i < (int) vox::lengthChoices().size(); ++i)
    {
        auto* b = lengthBtns.add (new juce::TextButton (juce::String (vox::lengthChoices()[(size_t) i]).toUpperCase()));
        b->onClick = [this, i] { proc.setSetting ("length", i); };
        addAndMakeVisible (b);
    }

    // effect tiles
    for (int i = 0; i < (int) vox::effects().size(); ++i)
    {
        auto* t = tiles.add (new EffectTile());
        const auto& e = vox::effects()[(size_t) i];
        t->name = e.name;
        t->onToggle = [this, id = e.id] { proc.setSetting (id + ".on", proc.getSetting (id + ".on") > 0.5 ? 0.0 : 1.0); };
        t->onSelect = [this, i] { selectEffect (i); };
        addAndMakeVisible (t);
    }

    resetFxBtn.onClick = [this] {
        const auto& e = vox::effects()[(size_t) selected];
        proc.resetEffectSettings (e.id);
        setStatus (juce::String (e.name) + " settings are back to default.");
    };
    addAndMakeVisible (resetFxBtn);
    settingsTitle.setFont (boldFont (13.0f));
    settingsTitle.setColour (juce::Label::textColourId, red);
    addAndMakeVisible (settingsTitle);

    keyLabel.setText ("KEY", juce::dontSendNotification);
    keyLabel.setFont (boldFont (11.5f));
    keyLabel.setColour (juce::Label::textColourId, red);
    addAndMakeVisible (keyLabel);
    keySlider.setRange (-12.0, 12.0, 1.0);
    keySlider.setIncDecButtonsMode (juce::Slider::incDecButtonsNotDraggable);
    keySlider.setTextBoxStyle (juce::Slider::TextBoxLeft, false, 64, 32);
    keySlider.setColour (juce::Slider::textBoxOutlineColourId, line);
    keySlider.setDoubleClickReturnValue (true, 0.0);
    keySlider.textFromValueFunction = [] (double v) { const int k = (int) std::lround (v); return (k > 0 ? "+" : "") + juce::String (k) + " st"; };
    keySlider.valueFromTextFunction = [] (const juce::String& t) { return (double) t.retainCharacters ("-0123456789").getIntValue(); };
    keySlider.setValue (proc.getSetting ("key"), juce::dontSendNotification);
    keySlider.onValueChange = [this] { if (! updatingUi) proc.setSetting ("key", keySlider.getValue()); };
    addAndMakeVisible (keySlider);
    naturalBtn.setClickingTogglesState (true);
    naturalBtn.onClick = [this] { if (! updatingUi) proc.setSetting ("key.natural", naturalBtn.getToggleState() ? 1.0 : 0.0); };
    addAndMakeVisible (naturalBtn);
    noteLabel.setFont (boldFont (13.0f));
    noteLabel.setColour (juce::Label::textColourId, textDim);
    noteLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (noteLabel);

    ottBtn.setClickingTogglesState (true);
    ottBtn.onClick = [this] { if (! updatingUi) proc.setSetting ("ott", ottBtn.getToggleState() ? 1.0 : 0.0); };
    addAndMakeVisible (ottBtn);
    ottDepth.setRange (0.0, 100.0, 1.0);
    ottDepth.setTextValueSuffix (" %");
    ottDepth.setTextBoxStyle (juce::Slider::TextBoxRight, false, 52, 20);
    ottDepth.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    ottDepth.setDoubleClickReturnValue (true, 100.0);
    ottDepth.setTooltip ("OTT depth");
    ottDepth.onValueChange = [this] { if (! updatingUi) proc.setSetting ("ott.depth", ottDepth.getValue()); };
    addAndMakeVisible (ottDepth);
    loopBtn.setClickingTogglesState (true);
    loopBtn.onClick = [this] { proc.setLooping (loopBtn.getToggleState()); };
    addAndMakeVisible (loopBtn);

    generateBtn.getProperties().set ("big", true);
    generateBtn.onClick = [this] {
        if (! proc.hasSource()) { setStatus ("Drop a vocal in first.", true); return; }
        proc.generate (true);
        setStatus ("Generated. Press PREVIEW to hear it.");
    };
    addAndMakeVisible (generateBtn);
    resetBtn.onClick = [this] { proc.resetAll(); setStatus ("Reset: every effect is off and every setting is back to default."); };
    addAndMakeVisible (resetBtn);

    summary.setFont (boldFont (14.0f));
    summary.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (summary);

    resultView.title = "RESULT";
    resultView.emptyText = "Your generated vocal shows up here";
    resultView.showBars = true;
    resultView.onClickAt = [this] (double f) { proc.seekPreview (f); };
    addAndMakeVisible (resultView);

    previewBtn.setClickingTogglesState (false);
    previewBtn.onClick = [this] { proc.setPreviewing (! proc.isPreviewing()); };
    addAndMakeVisible (previewBtn);
    saveBtn.onClick = [this] {
        juce::String where;
        auto f = proc.saveToLibrary (where);
        if (f.existsAsFile()) setStatus ("Saved " + f.getFileName() + " to " + where);
        else setStatus ("Nothing to save yet. Press GENERATE first.", true);
    };
    addAndMakeVisible (saveBtn);
    dragHandle.onStartDrag = [this] {
        auto f = proc.writeRenderForDrag();
        if (! f.existsAsFile()) { setStatus ("Couldn't write the file to drag.", true); return; }
        setStatus ("Dragging " + f.getFileName());
        juce::DragAndDropContainer::performExternalDragDropOfFiles ({ f.getFullPathName() }, false, &dragHandle);
    };
    resultView.onDrag = [this] (const juce::MouseEvent& e) {
        if (dragHandle.enabled && e.getDistanceFromDragStart() > 8 && ! e.mods.isPopupMenu())
        {
            static juce::uint32 last = 0;
            if (juce::Time::getMillisecondCounter() - last < 1500) return;
            last = juce::Time::getMillisecondCounter();
            dragHandle.onStartDrag();
        }
    };
    addAndMakeVisible (dragHandle);

    status.setFont (boldFont (13.0f));
    status.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (status);

    proc.addChangeListener (this);
    proc.settings.addListener (this);
    sizeBox.setTextWhenNothingSelected ("SIZE");
    for (int pct : { 60, 70, 80, 90, 100 }) sizeBox.addItem ("SIZE " + juce::String (pct) + "%", pct);
    sizeBox.onChange = [this] { if (! updatingUi && sizeBox.getSelectedId() > 0 && onScaleRequest) onScaleRequest (sizeBox.getSelectedId() / 100.0f); };
    addAndMakeVisible (sizeBox);
    setSize (designW, designH);   // last, once every control exists
    refreshRecipes();
    refreshAll();
    for (int i = 0; i < (int) vox::effects().size(); ++i)
        if (vox::effects()[(size_t) i].id == "shatter") selected = i;
    selectEffect (selected);
    startTimerHz (30);
}

VoxEditor::~VoxEditor()
{
    proc.removeChangeListener (this);
    proc.settings.removeListener (this);
    setLookAndFeel (nullptr);
}

void VoxEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    // header
    auto top = getLocalBounds().removeFromTop (60).toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff140508), 0, 0, bg, 0, top.getBottom(), false));
    g.fillRect (top);
    g.setColour (red.withAlpha (0.6f));
    g.drawHorizontalLine (60, 0, (float) getWidth());
    g.setFont (boldFont (12.0f));
    g.setColour (red);
    g.drawText ("WOLLER", 22, 10, 70, 14, juce::Justification::left);
#ifndef VOX_VERSION
 #define VOX_VERSION "dev"
#endif
    g.setFont (boldFont (11.0f));
    g.setColour (textDim);
    g.drawText ("v" VOX_VERSION, 80, 10, 80, 14, juce::Justification::left);
    const juce::String title ("VOX EFFECTS");
    g.setFont (juce::Font (juce::FontOptions (28.0f, juce::Font::bold)).withExtraKerningFactor (0.08f));
    for (int i = 3; i >= 1; --i)
    {
        g.setColour (red.withAlpha (0.12f));
        g.drawText (title, 22 - i, 22 - i, 400, 34 + 2 * i, juce::Justification::left);
        g.drawText (title, 22 + i, 22 + i, 400, 34, juce::Justification::left);
    }
    g.setColour (red);
    g.drawText (title, 22, 22, 400, 34, juce::Justification::left);

    // panels
    auto panelAt = [&] (juce::Rectangle<int> r, const juce::String& label) {
        g.setColour (panel);
        g.fillRoundedRectangle (r.toFloat(), 10.0f);
        g.setColour (line);
        g.drawRoundedRectangle (r.toFloat(), 10.0f, 1.0f);
        if (label.isNotEmpty())
        {
            g.setFont (boldFont (11.5f));
            g.setColour (red);
            g.drawText (label, r.getX() + 14, r.getY() + 8, r.getWidth() - 28, 14, juce::Justification::left);
        }
    };
    panelAt ({ 14, 266, getWidth() - 28, 52 }, {});
    panelAt ({ 14, 326, getWidth() - 28, 250 }, "EFFECTS   (click the light to switch on, click the name for settings)");
    panelAt (settingsArea.expanded (0, 0), {});
    g.setFont (boldFont (11.5f));
    g.setColour (red);
    g.drawText ("LENGTH", 28, 266, 80, 52, juce::Justification::centredLeft);
}

void VoxEditor::resized()
{
    const int W = getWidth();
    recipes.setBounds (W - 470, 14, 200, 32);
    sizeBox.setBounds (W - 590, 14, 110, 32);
    saveRecipeBtn.setBounds (W - 264, 12, 130, 36);
    bpmLabel.setBounds (W - 130, 14, 112, 32);

    sourceArea = { 14, 72, W - 28, 186 };
    sourceView.setBounds (sourceArea.getX(), sourceArea.getY(), sourceArea.getWidth(), 150);
    browseBtn.setBounds (sourceArea.getRight() - 110, sourceArea.getY() + 152, 110, 34);
    sourcePlayBtn.setBounds (sourceArea.getRight() - 110 - 8 - 150, sourceArea.getY() + 152, 150, 34);
    {
        auto row = juce::Rectangle<int> (sourceArea.getX() + 6, sourceArea.getY() + 152, sourcePlayBtn.getX() - 8 - (sourceArea.getX() + 6), 34);
        sourceInfo.setBounds (row.removeFromLeft (150));
        origKeyLabel.setBounds (row.removeFromLeft (92));
        row.removeFromLeft (6);
        origKeyBox.setBounds (row.removeFromLeft (132).reduced (0, 2));
        origKeyStatus.setBounds (row.removeFromLeft (70).withTrimmedLeft (6));
        newKeyLabel.setBounds (row.removeFromLeft (60));
        row.removeFromLeft (6);
        newKeyBox.setBounds (row.reduced (0, 2));
    }

    auto lr = juce::Rectangle<int> (100, 272, W - 128, 40);
    const int lw = lr.getWidth() / std::max (1, lengthBtns.size());
    for (auto* b : lengthBtns) b->setBounds (lr.removeFromLeft (lw));

    auto grid = juce::Rectangle<int> (24, 352, W - 48, 216);
    const int cols = 6, rows = 4, tw = grid.getWidth() / cols, th = grid.getHeight() / rows;
    for (int i = 0; i < tiles.size(); ++i)
        tiles[i]->setBounds (grid.getX() + (i % cols) * tw, grid.getY() + (i / cols) * th, tw - 6, th - 4);

    settingsArea = { 14, 584, W - 28, 140 };
    settingsTitle.setBounds (settingsArea.getX() + 14, settingsArea.getY() + 4, settingsArea.getWidth() - 120, 20);
    resetFxBtn.setBounds (settingsArea.getRight() - 96, settingsArea.getY() + 2, 84, 24);
    buildSettingsPanel();

    auto gen = juce::Rectangle<int> (14, 732, W - 28, 44);
    resetBtn.setBounds (gen.removeFromRight (110));
    generateBtn.setBounds (gen.removeFromRight (180));
    gen.removeFromRight (8);
    ottDepth.setBounds (gen.removeFromRight (100).reduced (0, 2));
    ottBtn.setBounds (gen.removeFromRight (70));
    keyLabel.setBounds (gen.removeFromLeft (40).withTrimmedLeft (6));
    keySlider.setBounds (gen.removeFromLeft (140).reduced (0, 4));
    gen.removeFromLeft (6);
    naturalBtn.setBounds (gen.removeFromLeft (130));
    noteLabel.setBounds (gen.reduced (10, 0));
    summary.setVisible (false);

    // result
    const int ry = 782;
    resultView.setBounds (14, ry, W - 28, 130);
    auto row = juce::Rectangle<int> (14, ry + 136, W - 28, 44);
    previewBtn.setBounds (row.removeFromLeft (130));
    loopBtn.setBounds (row.removeFromLeft (90));
    saveBtn.setBounds (row.removeFromLeft (110));
    dragHandle.setBounds (row.removeFromRight (260));
    status.setBounds (row.reduced (10, 0));
}

void VoxEditor::selectEffect (int index)
{
    selected = juce::jlimit (0, tiles.size() - 1, index);
    buildSettingsPanel();
    refreshTiles();
}

void VoxEditor::buildSettingsPanel()
{
    for (auto& pc : paramCtls)
    {
        if (pc->slider) removeChildComponent (pc->slider.get());
        if (pc->combo) removeChildComponent (pc->combo.get());
        if (pc->label) removeChildComponent (pc->label.get());
        if (pc->reset) removeChildComponent (pc->reset.get());
    }
    paramCtls.clear();
    const auto& e = vox::effects()[(size_t) selected];
    updateSettingsTitle();
    if (settingsArea.isEmpty()) return;

    auto area = settingsArea.reduced (14, 0).withTrimmedTop (22).withTrimmedBottom (6);
    const int nP = (int) e.params.size();
    const bool twoRows = nP > 10;   // e.g. Freeze Riser, Delay: two rows of controls
    const int perRow = twoRows ? (nP + 1) / 2 : nP;
    const int slotW = std::min (170, area.getWidth() / std::max (1, perRow));
    const int rowH = twoRows ? area.getHeight() / 2 : area.getHeight();
    int x = area.getX(), idx = 0;
    for (auto& pd : e.params)
    {
        if (twoRows && idx == perRow) x = area.getX();
        const int rowY = area.getY() + (twoRows && idx >= perRow ? rowH : 0);
        ++idx;
        auto pc = std::make_unique<ParamCtl>();
        pc->key = pd.key;
        pc->label = std::make_unique<juce::Label>();
        pc->label->setText (juce::String (pd.label).toUpperCase(), juce::dontSendNotification);
        pc->label->setFont (boldFont (11.5f));
        pc->label->setColour (juce::Label::textColourId, textDim);
        pc->label->setJustificationType (juce::Justification::centred);
        if (pd.type == vox::ParamType::Knob)
        {
            pc->slider = std::make_unique<juce::Slider> (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
            auto* s = pc->slider.get();
            s->setRange (pd.minV, pd.maxV, pd.step > 0.0 ? pd.step : ((pd.maxV - pd.minV) > 30 ? 1.0 : 0.5));
            if (pd.suffix == " Hz")   // frequency knobs: musical feel, shown as Hz / kHz like Ableton
            {
                s->setSkewFactorFromMidPoint (1000.0);
                s->setTextValueSuffix ({});
                s->textFromValueFunction = [] (double v) { return v >= 1000.0 ? juce::String (v / 1000.0, 2) + " kHz" : juce::String ((int) std::lround (v)) + " Hz"; };
                s->valueFromTextFunction = [] (const juce::String& t) { const double v = t.retainCharacters ("0123456789.").getDoubleValue(); return t.containsIgnoreCase ("k") ? v * 1000.0 : v; };
            }
            if (pd.key == "pitch.semis" || pd.key == "pitch.step" || pd.key == "formant.amount" || pd.key == "prestutter.variance" || pd.key == "prestutter.rise" || pd.key == "key")
                s->setRange (pd.minV, pd.maxV, 1.0);
            s->setTextValueSuffix (pd.suffix);
            s->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 16);
            s->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            s->setDoubleClickReturnValue (true, pd.def);
            s->setValue (proc.getSetting (pd.key), juce::dontSendNotification);
            s->onValueChange = [this, s, key = pd.key] { if (! updatingUi) proc.setSetting (key, s->getValue()); };
            if (twoRows)
            {
                s->setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 18);
                s->setBounds (x, rowY + 14, slotW - 8, rowH - 16);
                pc->label->setBounds (x, rowY, slotW - 8, 14);
            }
            else
            {
                s->setBounds (x, rowY - 4, slotW - 16, 66);
                pc->label->setBounds (x, rowY + 62, slotW - 16, 18);
            }
            addAndMakeVisible (s);
        }
        else
        {
            pc->combo = std::make_unique<juce::ComboBox>();
            auto* c = pc->combo.get();
            for (size_t i = 0; i < pd.choices.size(); ++i) c->addItem (pd.choices[i], (int) i + 1);
            c->setSelectedId ((int) proc.getSetting (pd.key) + 1, juce::dontSendNotification);
            c->onChange = [this, c, key = pd.key] { if (! updatingUi) proc.setSetting (key, c->getSelectedId() - 1); };
            if (twoRows)
            {
                c->setBounds (x, rowY + 16, slotW - 12, std::min (30, rowH - 20));
                pc->label->setBounds (x, rowY, slotW - 12, 14);
            }
            else
            {
                c->setBounds (x, rowY + 18, slotW - 16, 32);
                pc->label->setBounds (x, rowY + 60, slotW - 16, 18);
            }
            addAndMakeVisible (c);
        }
        addAndMakeVisible (pc->label.get());
        pc->def = pd.def;
        pc->reset = std::make_unique<ResetButton>();
        pc->reset->onClick = [this, key = pd.key, def = pd.def] { proc.setSetting (key, def); };
        {
            // just to the right of the label's text
            const auto lb = pc->label->getBounds();
            const float tw = juce::GlyphArrangement::getStringWidth (pc->label->getFont(), pc->label->getText());
            const int rx = juce::jmin (lb.getRight() - 14, juce::roundToInt (lb.getCentreX() + tw * 0.5f + 4.0f));
            pc->reset->setBounds (rx, lb.getY() + (lb.getHeight() - 14) / 2, 14, 14);
        }
        pc->reset->setVisible (std::abs (proc.getSetting (pd.key) - pd.def) > 1e-6);
        addChildComponent (pc->reset.get());
        paramCtls.push_back (std::move (pc));
        x += slotW;
    }
    // a short hint for the selected effect
    static const std::map<std::string, juce::String> hints = {
        { "trim", "Drag the IN / OUT markers on the source to set your own points." },
        { "chop", "Equal time slices, each repeated to fill the LENGTH." },
        { "shuffle", "Mixes up the slice order. GENERATE gives a new order each time." },
        { "stretch", "Fit to Length fills the LENGTH exactly. Runs before Chop." },
        { "halfdbl", "Half doubles the length. Double/Triple/Quad repeat the pattern 2/3/4x." },
        { "telephone", "Phone, radio or PA speaker. Airline PA / Terminal can add the chime." },
        { "tailout", "Echo or reverb ringing out after the vocal." },
        { "freezeriser", "Highlight a section on the SOURCE waveform, then build a riser from it." },
        { "leadout", "Swell/roll out of the last sound. The file ends on a bar line." },
        { "overdrive", "Like Ableton's Overdrive: band-pass into warm drive." },
        { "delay", "Like Ableton's Delay. Echoes ring out past the end." },
        { "autopan", "Like Auto Pan Legacy. Phase 0 = volume pulse, 180 = L/R pan." },
        { "reverse", "Each slice backwards, or the whole result." },
        { "freeze", "Holds one tiny moment of the vocal as a long drone." },
        { "pitch", "Step makes each repeat climb (needs CHOP)." },
        { "formant", "Pick a voice (gender, child, demon...). Manual uses Shift. Never changes the key." },
        { "harmony", "Adds pitched layers for a thicker, choir-like sound." },
        { "stutter", "Quick retriggers. Ramp adds a roll into the end." },
        { "gate", "Rhythmic volume chops, locked to the beat." },
        { "robot", "Metallic, vocoder-like tone. Tone sets the robot's note." },
        { "shatter", "Distortion + bitcrush + megaphone + huge space." },
        { "prestutter", "Stutters the first piece of the word before it plays." },
        { "leadin", "Swell/roll into the vocal. The vocal lands on a bar line." },
        { "tapestop", "Slows down and drops in pitch at the end." } };
    if (! twoRows && x < settingsArea.getRight() - 200)
    {
        auto pc = std::make_unique<ParamCtl>();
        pc->label = std::make_unique<juce::Label>();
        pc->label->setText (hints.at (e.id), juce::dontSendNotification);
        pc->label->setFont (juce::Font (juce::FontOptions (13.5f)));
        pc->label->setColour (juce::Label::textColourId, textDim);
        pc->label->setJustificationType (juce::Justification::centredLeft);
        pc->label->setBounds (x + 10, area.getY(), settingsArea.getRight() - x - 30, area.getHeight());
        pc->label->setMinimumHorizontalScale (1.0f);
        addAndMakeVisible (pc->label.get());
        paramCtls.push_back (std::move (pc));
    }
}

void VoxEditor::refreshTiles()
{
    const bool riserOn = proc.getSetting ("freezeriser.on") > 0.5;
    for (int i = 0; i < tiles.size(); ++i)
    {
        const auto& id = vox::effects()[(size_t) i].id;
        tiles[i]->dim = riserOn && (id == "stretch" || id == "chop" || id == "shuffle" || id == "halfdbl");
        tiles[i]->on = proc.getSetting (vox::effects()[(size_t) i].id + ".on") > 0.5;
        tiles[i]->selected = i == selected;
        tiles[i]->repaint();
    }
}

void VoxEditor::refreshLength()
{
    const int li = (int) proc.getSetting ("length");
    const bool riserOn = proc.getSetting ("freezeriser.on") > 0.5;   // Freeze Riser has its own Riser Length
    for (int i = 0; i < lengthBtns.size(); ++i)
    {
        lengthBtns[i]->setToggleState (i == li, juce::dontSendNotification);
        lengthBtns[i]->setEnabled (! riserOn);
    }
}

void VoxEditor::refreshRecipes()
{
    const juce::ScopedValueSetter<bool> sv (updatingUi, true);
    recipes.clear (juce::dontSendNotification);
    const auto names = proc.getRecipeNames();
    recipes.addSectionHeading ("STARTER");
    for (int i = 0; i < names.size(); ++i)
    {
        if (i == proc.numBuiltInRecipes()) recipes.addSectionHeading ("MY RECIPES");
        recipes.addItem (names[i], i + 1);
    }
}

void VoxEditor::refreshAll()
{
    const juce::ScopedValueSetter<bool> sv (updatingUi, true);
    refreshTiles();
    refreshLength();
    for (auto& pc : paramCtls)
    {
        if (pc->slider) pc->slider->setValue (proc.getSetting (pc->key), juce::dontSendNotification);
        if (pc->combo) pc->combo->setSelectedId ((int) proc.getSetting (pc->key) + 1, juce::dontSendNotification);
        if (pc->reset) pc->reset->setVisible (std::abs (proc.getSetting (pc->key) - pc->def) > 1e-6);   // shows only when changed
    }

    const auto res = proc.getResult();
    sourceView.audio = proc.hasSource() ? &proc.getSourceAudio() : nullptr;
    {
        const double dur = std::max (1e-6, proc.getSourceSeconds());
        sourceView.selA = proc.hasSelection() ? proc.getSelectionStart() / dur : -1.0;
        sourceView.selB = proc.hasSelection() ? proc.getSelectionEnd() / dur : -1.0;
        const bool riserOn = proc.getSetting ("freezeriser.on") > 0.5;
        sourceView.hint = ! (riserOn && proc.hasSource()) ? juce::String()
                        : (proc.hasSelection() ? "double-click to clear the highlight" : "drag across the waveform to highlight what FREEZE RISER uses");
    }
    sourceView.sampleRate = proc.getRenderSampleRate();
    if (res && proc.hasSource())
    {
        const bool trimShown = proc.getSetting ("trim.on") > 0.5 || proc.getSetting ("leadin.on") > 0.5;
        sourceView.shadeStart = trimShown ? res->trimStart : -1;
        sourceView.shadeEnd = trimShown ? res->trimEnd : -1;
        sourceView.trimMarkers = proc.getSetting ("trim.on") > 0.5;
        sourceView.trimManualIn = proc.isTrimManual (false);
        sourceView.trimManualOut = proc.isTrimManual (true);
        const double spb = res->sampleRate * 60.0 / res->bpm;
        const double beats = (res->trimEnd - res->trimStart) / spb;
        sourceInfo.setText (proc.getSourceName() + "  |  " + juce::String (beats, 2) + " beats", juce::dontSendNotification);
    }
    else
    {
        sourceView.shadeStart = sourceView.shadeEnd = -1;
        sourceInfo.setText (proc.hasSource() ? proc.getSourceName() : "WAV, AIFF, FLAC, MP3, OGG", juce::dontSendNotification);
    }

    resultView.audio = res ? &res->audio : nullptr;
    resultView.sampleRate = res ? res->sampleRate : 44100.0;
    resultView.bpm = res ? res->bpm : 120.0;
    resultView.markerSample = res && res->leadBars > 0 ? res->vocalStart : -1;
    updateSettingsTitle();
    refreshKeyMenus();
    keySlider.setValue (proc.getSetting ("key"), juce::dontSendNotification);
    naturalBtn.setToggleState (proc.getSetting ("key.natural") > 0.5, juce::dontSendNotification);
    ottBtn.setToggleState (proc.getSetting ("ott") > 0.5, juce::dontSendNotification);
    ottDepth.setValue (proc.getSetting ("ott.depth"), juce::dontSendNotification);
    ottDepth.setAlpha (proc.getSetting ("ott") > 0.5 ? 1.0f : 0.45f);
    loopBtn.setToggleState (proc.isLooping(), juce::dontSendNotification);
    if (res && proc.hasSource())
    {
        if (res->detectedMidi >= 0)
        {
            const int moved = res->keyShift + res->formantOctave;
            noteLabel.setText ("NOTE  " + noteName (res->detectedMidi) + (moved != 0 ? "  ->  " + noteName (res->detectedMidi + moved) : juce::String()), juce::dontSendNotification);
        }
        else
            noteLabel.setText ("NOTE  no clear pitch", juce::dontSendNotification);
    }
    else
        noteLabel.setText ({}, juce::dontSendNotification);
    updateResultInfo();
    summary.setText (res ? juce::String (res->summary) : juce::String(), juce::dontSendNotification);
    summary.setColour (juce::Label::textColourId, text);
    dragHandle.enabled = proc.hasResult();
    previewBtn.setEnabled (proc.hasResult());
    saveBtn.setEnabled (proc.hasResult());
    previewBtn.setButtonText (proc.isPreviewing() ? "STOP" : "PREVIEW");
    previewBtn.setToggleState (proc.isPreviewing(), juce::dontSendNotification);
    sourceView.repaint();
    resultView.repaint();
    dragHandle.repaint();
    updateBpm();
}

void VoxEditor::updateSettingsTitle()
{
    const auto& e = vox::effects()[(size_t) selected];
    juce::String t = juce::String (e.name) + " SETTINGS";
    if (e.id == "prestutter")   // live preview of the pattern
        t << "      " << juce::String::fromUTF8 (vox::preStutterText ((int) std::lround (proc.getSetting ("prestutter.variance")),
                                                                      proc.getSetting ("prestutter.gap") > 0.5).c_str());
    if (e.id == "freezeriser")   // live readout of the stages
    {
        const auto res = proc.getResult();
        if (proc.getSetting ("freezeriser.on") > 0.5 && res && ! res->riserText.empty())
            t << "      " << juce::String::fromUTF8 (res->riserText.c_str()) << (res->riserUsedSelection ? "   (highlight)" : "   (whole vocal)");
        else
            t << "      switch it on to see the stages";
    }
    settingsTitle.setText (t, juce::dontSendNotification);
}

void VoxEditor::updateResultInfo()
{
    const auto res = proc.getResult();
    lastRendering = proc.isRendering();
    resultView.info = lastRendering ? juce::String ("RENDERING...") : (res ? juce::String (res->summary) : juce::String());
    resultView.repaint();
}

void VoxEditor::updateBpm()
{
    const auto bpm = proc.getBpm();
    const bool whole = std::abs (bpm - std::round (bpm)) < 0.05;
    bpmLabel.setText (juce::String (bpm, whole ? 0 : 1) + " BPM" + (proc.isBpmFromHost() ? "" : " (default)"), juce::dontSendNotification);
    bpmLabel.setColour (juce::Label::textColourId, proc.isBpmFromHost() ? text : textDim);
}

void VoxEditor::setStatus (const juce::String& s, bool error)
{
    status.setText (s, juce::dontSendNotification);
    status.setColour (juce::Label::textColourId, error ? red : textDim);
    statusIsError = error;
    statusTime = juce::Time::getMillisecondCounter();
}

void VoxEditor::loadFile (const juce::File& f)
{
    juce::String err;
    if (proc.loadFile (f, err)) setStatus ("Loaded " + f.getFileName() + ". Switch effects on, then PREVIEW.");
    else setStatus (err, true);
}

bool VoxEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg")) return true;
    return false;
}
void VoxEditor::fileDragEnter (const juce::StringArray&, int, int) { sourceView.dropHover = true; sourceView.repaint(); }
void VoxEditor::fileDragExit (const juce::StringArray&) { sourceView.dropHover = false; sourceView.repaint(); }
void VoxEditor::filesDropped (const juce::StringArray& files, int, int)
{
    sourceView.dropHover = false;
    for (auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;mp3;ogg")) { loadFile (juce::File (f)); break; }
}

void VoxEditor::changeListenerCallback (juce::ChangeBroadcaster*) { refreshAll(); }
void VoxEditor::valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) { refreshAll(); }

void VoxEditor::timerCallback()
{
    updateBpm();
    {
        const bool sp = proc.isPreviewingSource();
        if (sourcePlayBtn.getToggleState() != sp)
        {
            sourcePlayBtn.setToggleState (sp, juce::dontSendNotification);
            sourcePlayBtn.setButtonText (sp ? "STOP" : "PLAY SOURCE");
        }
        const double sph = proc.getSourcePreviewPosition();
        if (sph != sourceView.playhead) { sourceView.playhead = sph; sourceView.repaint(); }
    }
    if (proc.isRendering() != lastRendering) updateResultInfo();
    const double ph = proc.getPreviewPosition();
    if (ph != resultView.playhead) { resultView.playhead = ph; resultView.repaint(); }
    const bool prev = proc.isPreviewing();
    if (previewBtn.getToggleState() != prev)
    {
        previewBtn.setButtonText (prev ? "STOP" : "PREVIEW");
        previewBtn.setToggleState (prev, juce::dontSendNotification);
    }
    if (! statusIsError && statusTime != 0 && juce::Time::getMillisecondCounter() - statusTime > 8000) { status.setText ({}, juce::dontSendNotification); statusTime = 0; }
}

void VoxEditor::showScale (float s)
{
    const juce::ScopedValueSetter<bool> sv (updatingUi, true);
    const int pct = juce::roundToInt (s * 100.0f);
    if (pct % 10 == 0 && pct >= 60 && pct <= 100) sizeBox.setSelectedId (pct, juce::dontSendNotification);
    else sizeBox.setText ("SIZE " + juce::String (pct) + "%", juce::dontSendNotification);
}

// ================================================================== window wrapper (scaling)
VoxEditorWrapper::VoxEditorWrapper (VoxProcessor& p) : AudioProcessorEditor (p), proc (p), content (p)
{
    const float initial = proc.getUiScale();   // read first: setting the limits below briefly resizes the window
    addAndMakeVisible (content);
    content.onScaleRequest = [this] (float s) { setScale (s); };
    setResizable (true, true);
    setResizeLimits (VoxEditor::designW * 50 / 100, VoxEditor::designH * 50 / 100, VoxEditor::designW * 120 / 100, VoxEditor::designH * 120 / 100);
    if (auto* c = getConstrainer()) c->setFixedAspectRatio ((double) VoxEditor::designW / VoxEditor::designH);
    ready = true;
    setScale (initial);
}

void VoxEditorWrapper::setScale (float s)
{
    s = juce::jlimit (0.5f, 1.2f, s);
    setSize (juce::roundToInt (VoxEditor::designW * s), juce::roundToInt (VoxEditor::designH * s));
}

void VoxEditorWrapper::resized()
{
    const float s = (float) getWidth() / (float) VoxEditor::designW;
    content.setTransform (juce::AffineTransform::scale (s));
    if (ready) proc.setUiScale (s);
    content.showScale (s);
}

void VoxEditor::refreshKeyMenus()
{
    const juce::ScopedValueSetter<bool> sv (updatingUi, true);
    const auto& dk = proc.getDetectedKey();
    int tonic, mode;
    proc.getOriginalKey (tonic, mode);
    const juce::String autoText = ! proc.hasSource() ? juce::String ("Auto")
                                : dk.tonic < 0 ? juce::String ("Auto: ?")
                                : "Auto: " + juce::String (vox::keyName (dk.tonic, dk.mode)) + (dk.status == 1 ? " (1 note)" : "");
    const juce::String sig = autoText + "|" + juce::String (tonic) + "|" + juce::String (mode);
    if (sig != keyMenuSignature)   // only rebuild when something changed, so an open menu isn't disturbed
    {
        keyMenuSignature = sig;
        origKeyBox.clear (juce::dontSendNotification);
        origKeyBox.addItem (autoText, 1);
        origKeyBox.addSectionHeading ("MAJOR");
        for (int k = 0; k < 12; ++k) origKeyBox.addItem (vox::keyName (k, 0), k + 2);
        origKeyBox.addSectionHeading ("MINOR");
        for (int k = 0; k < 12; ++k) origKeyBox.addItem (vox::keyName (k, 1), k + 14);
        newKeyBox.clear (juce::dontSendNotification);
        newKeyBox.addItem ("Same key", 1);
        for (int idx = 0; idx < 24; ++idx)
        {
            if (idx == 0) newKeyBox.addSectionHeading ("MAJOR");
            if (idx == 12) newKeyBox.addSectionHeading ("MINOR");
            juce::String label = vox::keyName (idx % 12, idx / 12);
            if (tonic >= 0)
            {
                int eff = -1;
                const int sh = vox::keyShiftSemis (tonic, mode, idx, &eff);
                if (mode >= 0 && idx / 12 != mode) label << " / " << vox::keyName (eff, mode);   // relative major/minor, same notes
                label << "  (" << (sh > 0 ? "+" : "") << sh << ")";
            }
            newKeyBox.addItem (label, idx + 2);
        }
    }
    origKeyBox.setSelectedId (proc.getOriginalKeyOverride() < 0 ? 1 : proc.getOriginalKeyOverride() + 2, juce::dontSendNotification);
    newKeyBox.setSelectedId (proc.getNewKey() < 0 ? 1 : proc.getNewKey() + 2, juce::dontSendNotification);
    newKeyBox.setEnabled (proc.hasSource() && tonic >= 0);
    origKeyBox.setEnabled (proc.hasSource());
    origKeyStatus.setText (! proc.hasSource() ? juce::String()
                           : proc.getOriginalKeyOverride() >= 0 ? juce::String ("set by you")
                           : dk.status == 3 ? juce::String ("likely")
                           : dk.status == 2 ? "unclear" + (dk.altTonic >= 0 ? " (or " + juce::String (vox::keyName (dk.altTonic, dk.altMode)) + ")" : juce::String())
                           : dk.status == 1 ? juce::String ("few notes") : juce::String ("no pitch"),
                           juce::dontSendNotification);
}
