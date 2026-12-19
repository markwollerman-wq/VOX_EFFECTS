// VOX Effects (WOLLER) - editor: black with neon red.
#pragma once
#include <JuceHeader.h>
#include "PluginProcessor.h"

namespace colours
{
const juce::Colour bg (0xff060607), panel (0xff0f0f12), panel2 (0xff16161b), line (0xff2a2a31),
                   red (0xffff1f3d), redDim (0xff7a1020), text (0xffe9e9ee), textDim (0xff8d8d97);
}

class VoxLookAndFeel : public juce::LookAndFeel_V4
{
public:
    VoxLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float a0, float a1, juce::Slider&) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return juce::Font (juce::FontOptions (14.0f, juce::Font::bold)); }
    juce::Font getTextButtonFont (juce::TextButton&, int) override { return juce::Font (juce::FontOptions (14.0f, juce::Font::bold)); }
};

// Waveform display used for both the source and the result.
class WaveView : public juce::Component
{
public:
    const vox::Audio* audio = nullptr;
    double sampleRate = 44100.0, bpm = 120.0;
    int shadeStart = -1, shadeEnd = -1;   // source: trimmed parts greyed out
    int markerSample = -1;                // result: red line where the vocal hits
    double playhead = -1.0;
    bool showBars = false, dropHover = false;
    juce::String emptyText, title, info;   // info: shown top-right
    std::function<void (const juce::MouseEvent&)> onDrag;
    // highlight (source view, for Freeze Riser): fractions 0..1 of the display, -1 = none
    double selA = -1.0, selB = -1.0;
    bool selectable = false;
    juce::String hint;   // small text bottom-right
    std::function<void (double, double)> onSelectionChanged;
    std::function<void()> onSelectionCleared;
    // Trim IN / OUT markers (source view): drawn at shadeStart / shadeEnd, handles along the bottom edge
    bool trimMarkers = false, trimManualIn = false, trimManualOut = false;
    std::function<void (bool out, double frac)> onTrimMoved;
    std::function<void (bool out)> onTrimRemoved, onTrimAuto;
    // result view: a click (no drag) jumps the playback there
    std::function<void (double frac)> onClickAt;
    int trimHit (juce::Point<float> p) const;   // -1 none, 0 IN, 1 OUT
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    juce::Rectangle<float> waveArea() const { return getLocalBounds().toFloat().reduced (10.0f, 18.0f).withTrimmedTop (4.0f); }
    double fracAt (float x) const { const auto wr = waveArea(); return juce::jlimit (0.0, 1.0, (double) ((x - wr.getX()) / wr.getWidth())); }
private:
    int dragMode = 0;   // 1 = start edge, 2 = end edge, 3 = new highlight
    double anchor = 0.0;
};

// Small circular-arrow button: puts one setting back to its default. Only shown when the setting was changed.
class ResetButton : public juce::Component
{
public:
    std::function<void()> onClick;
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent& e) override { if (getLocalBounds().contains (e.getPosition()) && onClick) onClick(); }
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
};

class EffectTile : public juce::Component
{
public:
    juce::String name;
    bool on = false, selected = false, dim = false;   // dim: not used while Freeze Riser is on
    std::function<void()> onToggle, onSelect;
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;
    juce::Rectangle<int> ledArea() const { return getLocalBounds().removeFromLeft (34); }
};

class DragHandle : public juce::Component
{
public:
    bool enabled = false;
    std::function<void()> onStartDrag;
    void paint (juce::Graphics&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override { started = false; }
private:
    bool started = false;
};

// The whole interface, laid out at 1000 x 972. VoxEditorWrapper (below) scales it to fit the screen.
class VoxEditor : public juce::Component,
                  public juce::FileDragAndDropTarget,
                  public juce::DragAndDropContainer,
                  private juce::ChangeListener,
                  private juce::ValueTree::Listener,
                  private juce::Timer
{
public:
    explicit VoxEditor (VoxProcessor&);
    ~VoxEditor() override;
    void paint (juce::Graphics&) override;
    void resized() override;

    bool isInterestedInFileDrag (const juce::StringArray&) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray&, int, int) override;

    void selectEffect (int index);   // public for the screenshot tool
    void refreshAll();
    std::function<void (float)> onScaleRequest;   // the size menu asks the window to resize
    void showScale (float s);
    static constexpr int designW = 1000, designH = 972;

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void timerCallback() override;
    void buildSettingsPanel();
    void refreshTiles();
    void refreshLength();
    void refreshRecipes();
    void setStatus (const juce::String&, bool error = false);
    void updateBpm();
    void loadFile (const juce::File&);

    VoxProcessor& proc;
    VoxLookAndFeel lnf;

    juce::Label bpmLabel, sourceInfo, summary, status, settingsTitle;
    juce::ComboBox recipes, sizeBox;
    juce::TextButton saveRecipeBtn { "SAVE RECIPE" }, browseBtn { "BROWSE" };
    juce::OwnedArray<juce::TextButton> lengthBtns;
    WaveView sourceView, resultView;
    juce::OwnedArray<EffectTile> tiles;
    int selected = 15;   // Shatter

    struct ParamCtl
    {
        std::string key;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::ComboBox> combo;
        std::unique_ptr<juce::Label> label;
        std::unique_ptr<ResetButton> reset;
        double def = 0.0;
    };
    juce::TextButton resetFxBtn { "RESET" };
    std::vector<std::unique_ptr<ParamCtl>> paramCtls;
    juce::Rectangle<int> settingsArea, sourceArea;

    juce::TextButton generateBtn { "GENERATE" }, resetBtn { "RESET ALL" }, previewBtn { "PREVIEW" }, saveBtn { "SAVE" };
    juce::Label keyLabel, noteLabel, origKeyLabel, origKeyStatus, newKeyLabel;
    juce::ComboBox origKeyBox, newKeyBox;
    juce::String keyMenuSignature;
    void refreshKeyMenus();
    juce::Slider keySlider { juce::Slider::IncDecButtons, juce::Slider::TextBoxLeft };
    juce::TextButton naturalBtn { "NATURAL VOICE" }, loopBtn { "LOOP" }, ottBtn { "OTT" }, sourcePlayBtn { "PLAY SOURCE" };
    juce::Slider ottDepth { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxRight };
    bool lastRendering = false;
    void updateResultInfo();
    void updateSettingsTitle();
    DragHandle dragHandle;
    std::unique_ptr<juce::FileChooser> chooser;
    bool updatingUi = false, statusIsError = false;
    juce::uint32 statusTime = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoxEditor)
};

// The plugin window: holds the interface and scales it (size menu 60-100%, or drag the corner).
class VoxEditorWrapper : public juce::AudioProcessorEditor
{
public:
    explicit VoxEditorWrapper (VoxProcessor& p);
    void resized() override;
    void paint (juce::Graphics& g) override { g.fillAll (juce::Colour (0xff060607)); }
    VoxEditor& getContent() { return content; }
    void setScale (float s);
private:
    VoxProcessor& proc;
    VoxEditor content;
    bool ready = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoxEditorWrapper)
};
