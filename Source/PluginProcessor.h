// VOX Effects (WOLLER) - plugin processor: holds the vocal, the settings and the generated result.
#pragma once
#include <JuceHeader.h>
#include "VoxEngine.h"

class VoxProcessor : public juce::AudioProcessor,
                     public juce::ChangeBroadcaster,
                     private juce::ValueTree::Listener,
                     private juce::Timer
{
public:
    VoxProcessor();
    ~VoxProcessor() override;

    // ---- AudioProcessor
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "VOX Effects"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    // ---- settings (keys like "shatter.amount" are stored as "shatter_amount")
    juce::ValueTree settings { "Settings" };
    static juce::Identifier idFor (const std::string& key);
    double getSetting (const std::string& key) const;
    void setSetting (const std::string& key, double v);
    vox::Settings currentSettings() const;
    void applySettings (const vox::Settings&);
    void resetAll();
    void resetEffectSettings (const std::string& id);   // one effect's settings back to default (doesn't switch it on/off)

    // ---- source vocal
    bool loadFile (const juce::File&, juce::String& error);
    bool hasSource() const { return sourceOrig.getNumSamples() > 0; }
    const vox::Audio& getSourceAudio() const { static const vox::Audio empty; return source ? *source : empty; }
    juce::String getSourceName() const { return sourceName; }
    double getRenderSampleRate() const { return renderSr; }
    float getUiScale() const { return uiScale; }
    void setUiScale (float s) { uiScale = s; }
    double getSourceSeconds() const { return sourceOrig.getNumSamples() / sourceOrigSr; }

    // ---- key: detected when a vocal loads; ORIGINAL KEY can be corrected, NEW KEY moves the vocal (saved with the set, not in recipes)
    const vox::KeyInfo& getDetectedKey() const { return detectedKey; }
    int getOriginalKeyOverride() const { return origKeyOverride; }   // -1 = automatic, 0-23 = key index
    void setOriginalKeyOverride (int idx);
    int getNewKey() const { return newKeyIdx; }                       // -1 = same as original, 0-23
    void setNewKey (int idx);
    void getOriginalKey (int& tonic, int& mode) const;                // what's in use (override or detected)
    int getTopShift() const;                                          // semitones for the NEW KEY move

    // ---- Trim IN / OUT markers dragged by hand (seconds into the source, -1 = automatic). Saved with the set, not in recipes.
    void setTrimPoint (bool out, double sec);
    void setTrimAuto (bool out);
    bool isTrimManual (bool out) const { return (out ? trimOutSec : trimInSec) >= 0.0; }

    // ---- jump the RESULT playback to a spot (starts playing if stopped)
    void seekPreview (double frac);

    // ---- highlight on the source (for Freeze Riser). Seconds into the source; saved with the set, not in recipes.
    void setSelection (double startSec, double endSec);
    void clearSelection();
    bool hasSelection() const { return selEnd > selStart && selStart >= 0.0; }
    double getSelectionStart() const { return selStart; }
    double getSelectionEnd() const { return selEnd; }

    // ---- result
    void generate (bool newVariation, bool synchronous = false);   // renders on a background thread
    bool isRendering() const { return rendering.load(); }
    std::shared_ptr<const vox::RenderResult> getResult() const { return result; }
    bool hasResult() const { return result != nullptr && result->ok; }
    double getBpm() const { return hostBpm.load(); }
    bool isBpmFromHost() const { return bpmFromHost.load(); }

    // ---- preview
    void setPreviewing (bool on);
    bool isPreviewing() const { return previewing.load(); }
    void setLooping (bool on) { looping = on; sendChangeMessage(); }
    // SOURCE play: the original sample, dry (just the highlight if there is one)
    void setPreviewingSource (bool on);
    bool isPreviewingSource() const { return previewingSource.load(); }
    double getSourcePreviewPosition() const;   // 0..1 of the source, or -1
    bool isLooping() const { return looping.load(); }
    int getPlayPosition() const { return playPos.load(); }
    double getPreviewPosition() const;   // 0..1, or -1 when stopped

    // ---- files
    juce::String makeFileName() const;
    juce::File writeRenderForDrag();               // persistent file Ableton can keep referencing
    juce::File saveToLibrary (juce::String& whereText);
    static juce::File woller();                    // ~/Music/WOLLER/VOX Effects

    // ---- recipes
    juce::StringArray getRecipeNames() const;      // built-ins first, then saved ones
    int numBuiltInRecipes() const;
    bool loadRecipe (const juce::String& name);
    bool saveRecipe (const juce::String& name);

private:
    void valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&) override;
    void timerCallback() override;
    void resampleSource();
    static vox::Settings builtInRecipe (int index);
    static juce::File uniqueFile (const juce::File& folder, const juce::String& name);
    bool writeWav (const juce::File&, const vox::RenderResult&) const;

    juce::AudioBuffer<float> sourceOrig;   // as loaded, at its own sample rate
    double sourceOrigSr = 44100.0;
    juce::String sourceName;
    std::shared_ptr<const vox::Audio> source;   // resampled to the host rate, stereo (shared with the render thread)
    double renderSr = 44100.0;
    uint32_t seed = 1;
    double selStart = -1.0, selEnd = -1.0;
    double trimInSec = -1.0, trimOutSec = -1.0;
    vox::KeyInfo detectedKey;
    int origKeyOverride = -1, newKeyIdx = -1;
    float uiScale = 0.8f;   // window size (80% fits a laptop screen); saved with the set
    bool wantResult = false;

    std::shared_ptr<const vox::RenderResult> result;   // message thread
    std::shared_ptr<const vox::RenderResult> playing;  // swapped under lock for the audio thread
    juce::SpinLock playLock;
    std::atomic<bool> previewing { false }, looping { false };
    std::shared_ptr<const vox::RenderResult> playingOld;   // the version being crossfaded out
    std::atomic<int> xfadeLeft { 0 };
    std::atomic<int> jumpFade { 0 };   // short fade-in after a jump, so it doesn't click
    std::atomic<bool> previewingSource { false };
    std::atomic<int> srcPos { 0 }, srcA { 0 }, srcB { 0 };
    std::shared_ptr<const vox::Audio> playingSource;   // swapped under playLock
    void updateSourceRange();
    int xfadeLen = 512;
    std::atomic<int> playPos { 0 };
    std::atomic<double> hostBpm { 120.0 };
    std::atomic<bool> bpmFromHost { false };
    double renderedBpm = 0.0;
    int dirtyTicks = -1;
    std::atomic<int> requestId { 0 };
    std::atomic<bool> rendering { false };
    void publish (std::shared_ptr<const vox::RenderResult>, int id);
    juce::ThreadPool renderPool { 1 };   // last member: destroyed first, so no job outlives the processor

    JUCE_DECLARE_WEAK_REFERENCEABLE (VoxProcessor)
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VoxProcessor)
};
