// VoxTest: drives the real plugin processor + editor without a DAW.
// Usage: VoxTest <outFolder>     (set HOME to a scratch folder first; it writes into ~/Music)
#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"

static int fails = 0;
static void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl;
    if (! ok) ++fails;
}

static juce::File makeHelloWav (const juce::File& dir, double sr)
{
    const int pre = (int) (sr * 0.25), body = (int) (sr * 0.4), post = (int) (sr * 0.2);
    juce::AudioBuffer<float> b (1, pre + body + post);
    b.clear();
    juce::Random rnd (1);
    const double f0[4] = { 0, 180, 165, 150 }, F1[4] = { 0, 500, 350, 450 };
    double ph = 0;
    for (int i = 0; i < body; ++i)
    {
        const int part = std::min (3, i * 4 / body);
        float x = 0;
        if (part == 0) x = (rnd.nextFloat() * 2 - 1) * 0.3f;
        else
        {
            ph += f0[part] / sr;
            for (int h = 1; h < 25; ++h)
            {
                const double fh = h * f0[part];
                const double fm = std::exp (-std::pow ((fh - F1[part]) / 250.0, 2)) + 0.5 * std::exp (-std::pow ((fh - 2200.0) / 400.0, 2));
                x += (float) (fm * std::sin (2 * juce::MathConstants<double>::pi * h * ph) / h * 1.5);
            }
        }
        const double env = std::min (1.0, std::min (i, body - i) / (sr * 0.01));
        b.setSample (0, pre + i, (float) (x * env * 0.6));
    }
    auto f = dir.getChildFile ("hello.wav");
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (f.createOutputStream().release(), sr, 1, 24, {}, 0));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    return f;
}

static int fx (const std::string& id)
{
    for (int i = 0; i < (int) vox::effects().size(); ++i) if (vox::effects()[(size_t) i].id == id) return i;
    return 0;
}


static juce::File makeMelodyWav (const juce::File& dir, double sr)   // an E minor line, sung-ish
{
    const std::vector<std::pair<int, double>> line = { { 52, 0.5 }, { 55, 0.25 }, { 57, 0.25 }, { 59, 0.5 }, { 62, 0.25 }, { 59, 0.25 }, { 55, 0.25 }, { 57, 0.25 }, { 52, 0.75 }, { 54, 0.25 }, { 55, 0.25 }, { 52, 0.5 } };
    int total = (int) (sr * 0.3);
    for (auto& nl : line) total += (int) (nl.second * sr);
    juce::AudioBuffer<float> b (1, total);
    b.clear();
    int pos = (int) (sr * 0.1);
    for (auto& nl : line)
    {
        const double f0 = 440.0 * std::pow (2.0, (nl.first - 69) / 12.0);
        const int len = (int) (nl.second * sr), gap = (int) (sr * 0.02);
        double ph = 0;
        for (int i = 0; i < len - gap; ++i)
        {
            ph += f0 / sr;
            double x = 0;
            for (int h = 1; h * f0 < 5000.0; ++h)
            {
                const double fh = h * f0;
                const double fm = std::exp (-std::pow ((fh - 600.0) / 300.0, 2)) + 0.6 * std::exp (-std::pow ((fh - 1100.0) / 350.0, 2));
                x += fm * std::sin (2 * juce::MathConstants<double>::pi * h * ph) / std::sqrt ((double) h);
            }
            const double env = std::min (1.0, std::min (i, len - gap - i) / (sr * 0.01));
            b.setSample (0, pos + i, (float) (x * env * 0.25));
        }
        pos += len;
    }
    auto f = dir.getChildFile ("male_line_Em.wav");
    f.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (f.createOutputStream().release(), sr, 1, 24, {}, 0));
    w->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
    return f;
}

static void pump (int ms) { juce::MessageManager::getInstance()->runDispatchLoopUntil (ms); }
static void settle (VoxProcessor& p) { pump (300); for (int i = 0; i < 2000 && p.isRendering(); ++i) pump (20); pump (50); }

static void snapshot (VoxProcessor& p, int selectIdx, const juce::File& out)
{
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    auto* wr = dynamic_cast<VoxEditorWrapper*> (ed.get());
    auto* ve = &wr->getContent();
    ve->selectEffect (selectIdx);
    ve->refreshAll();
    auto img = ve->createComponentSnapshot (ve->getLocalBounds(), true, 1.0f);   // full-size picture of the interface
    out.deleteFile();
    juce::FileOutputStream os (out);
    juce::PNGImageFormat().writeImageToStream (img, os);
    std::cout << "  wrote " << out.getFullPathName() << std::endl;
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    juce::File outDir (argc > 1 ? juce::File::getCurrentWorkingDirectory().getChildFile (argv[1]) : juce::File::getCurrentWorkingDirectory());
    outDir.createDirectory();
    const double sr = 48000.0;
    auto hello = makeHelloWav (outDir, sr);

    VoxProcessor p;
    p.setPlayConfigDetails (2, 2, sr, 512);
    p.prepareToPlay (sr, 512);
    pump (100);

    // fake Ableton playhead at 150 BPM
    struct PH : juce::AudioPlayHead
    {
        juce::Optional<PositionInfo> getPosition() const override { PositionInfo i; i.setBpm (150.0); return i; }
    } ph;
    p.setPlayHead (&ph);
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    buf.clear();
    p.processBlock (buf, midi);
    check (std::abs (p.getBpm() - 150.0) < 1e-6, "reads 150 BPM from the host");

    std::cout << "Load + generate" << std::endl;
    juce::String err;
    check (p.loadFile (hello, err), "loads hello.wav " + err);
    check (p.isRendering(), "renders in the background");
    settle (p);
    check (p.hasResult(), "generates on load");
    const double spb = sr * 60.0 / 150.0;
    const int trimOnlyLen = p.getResult()->audio.size();
    check (trimOnlyLen >= p.getResult()->trimEnd - p.getResult()->trimStart - 1 && std::fmod (trimOnlyLen, spb / 4) < 2, "trim only: never cut, rounded up to a 1/16 (" + juce::String (trimOnlyLen / spb, 3) + " beats)");

    p.setSetting ("chop.on", 1);
    p.setSetting ("length", 3);   // 2 bars
    p.setSetting ("shatter.on", 1);
    p.setSetting ("leadin.on", 1);
    settle (p);   // auto-update after settings change
    auto r = p.getResult();
    check (std::abs (r->audio.size() - spb * 12) < 2, "chop 2 bars + 1-bar lead in = 3 bars (" + juce::String (r->audio.size() / spb / 4, 3) + " bars)");
    check (r->vocalStart == (int) std::round (spb * 4), "vocal lands on bar 2");
    check (juce::String (r->summary).contains ("4 slices x 8 = 2 bars"), "summary: " + juce::String (r->summary));
    check (p.makeFileName() == "hello_VOX_chop16-shatter-leadin_vocal-at-bar2", "file name " + p.makeFileName());

    std::cout << "Preview playback" << std::endl;
    p.setPreviewing (true);
    int blocks = 0;
    double maxErr = 0;
    int pos = 0;
    while (p.isPreviewing() && blocks < 10000)
    {
        buf.clear();
        p.processBlock (buf, midi);
        for (int i = 0; i < 512 && pos + i < r->audio.size(); ++i)
            maxErr = std::max (maxErr, (double) std::abs (buf.getSample (0, i) - r->audio.ch[0][(size_t) (pos + i)]));
        pos += 512;
        ++blocks;
    }
    check (! p.isPreviewing() && maxErr < 1e-6, "preview plays the result exactly once (" + juce::String (blocks) + " blocks)");

    std::cout << "Files" << std::endl;
    auto drag = p.writeRenderForDrag();
    check (drag.existsAsFile() && drag.getParentDirectory().getFileName() == "Renders", "drag file " + drag.getFullPathName());
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> rd (fm.createReaderFor (drag));
        check (rd && rd->lengthInSamples == r->audio.size() && rd->numChannels == 2 && rd->sampleRate == sr, "drag file is stereo, 48 kHz, exact length");
    }
    juce::String where;
    auto saved = p.saveToLibrary (where);
    check (saved.existsAsFile(), "Save -> " + where + " (" + saved.getFileName() + ")");
    auto saved2 = p.saveToLibrary (where);
    check (saved2.existsAsFile() && saved2 != saved, "second save doesn't overwrite: " + saved2.getFileName());

    std::cout << "Recipes" << std::endl;
    check (p.saveRecipe ("Crystal Test"), "save recipe");
    check (p.getRecipeNames().contains ("Crystal Test") && p.getRecipeNames()[0] == "Crystal Riser", "recipe list: " + p.getRecipeNames().joinIntoString (", "));
    p.resetAll();
    settle (p);
    check (p.getSetting ("shatter.on") < 0.5 && p.getSetting ("trim.on") < 0.5 && p.hasSource(), "Reset All turns everything off, vocal stays loaded");
    check (p.loadRecipe ("Crystal Test") && p.getSetting ("shatter.on") > 0.5 && p.getSetting ("length") == 3, "load saved recipe");
    for (auto n : { "Crystal Riser", "Glitch Hello", "Backwards Ghost", "Tape Drop", "Ableton Chain" })
    {
        p.loadRecipe (n);
        p.generate (true);
        settle (p);
        auto rr = p.getResult();
        check (rr->ok && rr->audio.peak() > 0.05f && rr->audio.peak() <= 1.0f, juce::String (n) + ": " + rr->summary + " [" + rr->tag + "]");
        auto f = outDir.getChildFile (juce::String (n).replaceCharacter (' ', '_') + ".wav");
        juce::File (p.writeRenderForDrag()).copyFileTo (f);
    }

    std::cout << "Ableton state save / reopen" << std::endl;
    p.loadRecipe ("Crystal Test");
    settle (p);
    auto before = p.getResult();
    juce::MemoryBlock state;
    p.getStateInformation (state);
    VoxProcessor p2;
    p2.setPlayConfigDetails (2, 2, sr, 512);
    p2.prepareToPlay (sr, 512);
    p2.setPlayHead (&ph);
    buf.clear();
    p2.processBlock (buf, midi);
    p2.setStateInformation (state.getData(), (int) state.getSize());
    settle (p2);
    auto after = p2.getResult();
    bool same = after && after->audio.size() == before->audio.size();
    if (same)
        for (int i = 0; i < before->audio.size(); ++i)
            if (std::abs (before->audio.ch[0][(size_t) i] - after->audio.ch[0][(size_t) i]) > 1e-4f) { same = false; break; }
    check (same, "reopened set gives the identical result (state " + juce::String (state.getSize() / 1024) + " KB)");
    check (p2.getSourceName() == "hello" && p2.getSetting ("leadin.on") > 0.5, "vocal name + settings restored");

    std::cout << "Sample-rate change" << std::endl;
    p2.prepareToPlay (44100.0, 512);
    settle (p2);
    check (p2.getResult() && std::abs (p2.getResult()->sampleRate - 44100.0) < 1, "re-renders at 44.1 kHz");

    std::cout << "v1.2: Key, Speed, Stretch, Telephone, Tail Out" << std::endl;
    p.resetAll();
    p.setSetting ("trim.on", 1);
    p.setSetting ("key", 5);
    settle (p);
    check (p.getResult()->keyShift == 5 && p.getResult()->detectedMidi >= 0, "key +5 applied, detected note " + juce::String (p.getResult()->detectedMidi));
    check (p.makeFileName().contains ("key+5"), "file name has the key: " + p.makeFileName());
    check (p.saveRecipe ("Key Test"), "recipe with key");
    p.setSetting ("key", 0);
    p.loadRecipe ("Key Test");
    check (p.getSetting ("key") == 5.0, "recipe restores key");
    p.setSetting ("tailout.on", 1);
    settle (p);
    check (std::abs (p.getResult()->audio.size() - (trimOnlyLen + spb * 4)) < 3, "vocal + 1 bar tail (" + juce::String (p.getResult()->audio.size() / spb, 3) + " beats)");
    // many quick changes: only the last one wins, nothing stale
    for (int k = -6; k <= 6; ++k) p.setSetting ("key", k);
    settle (p);
    check (p.getResult()->keyShift == 6 && ! p.isRendering(), "rapid knob changes settle on the last value");
    p.resetAll();
    settle (p);

    std::cout << "v1.5: LOOP, OTT, Lead Out" << std::endl;
    {
        p.resetAll();
        p.setSetting ("trim.on", 1);
        p.setSetting ("chop.on", 1);
        p.setSetting ("length", 2);   // 1 bar
        settle (p);
        const int len1 = p.getResult()->audio.size();
        p.setLooping (true);
        p.setPreviewing (true);
        juce::AudioBuffer<float> b2 (2, 512);
        int played = 0;
        while (played < len1 + 4096) { b2.clear(); p.processBlock (b2, midi); played += 512; }
        check (p.isPreviewing() && p.getPlayPosition() < len1 && p.getPlayPosition() == (played % len1), "LOOP keeps playing and wraps to the start");
        // change a setting while looping: new render swaps in, playback continues from the same spot
        for (int k = 0; k < 20; ++k) { b2.clear(); p.processBlock (b2, midi); }
        p.setSetting ("shatter.on", 1);
        for (int i = 0; i < 2000 && p.isRendering(); ++i) { juce::MessageManager::getInstance()->runDispatchLoopUntil (5); }
        settle (p);
        const int before = p.getPlayPosition();
        b2.clear(); p.processBlock (b2, midi);
        float pk2 = 0; for (int i = 0; i < 512; ++i) pk2 = std::max (pk2, std::abs (b2.getSample (0, i)));
        check (p.isPreviewing() && p.getPlayPosition() == (before + 512) % p.getResult()->audio.size() && before > 0, "live change while looping: no restart, keeps its place");
        check (pk2 <= 1.0f, "crossfade output in range");
        p.setLooping (false);
        while (p.isPreviewing()) { b2.clear(); p.processBlock (b2, midi); }
        check (! p.isPreviewing(), "LOOP off: stops at the end like Preview");

        p.setSetting ("ott", 1);
        settle (p);
        check (p.makeFileName().contains ("ott") && p.getSetting ("ott.depth") == 100.0, "OTT on, depth 100% by default: " + p.makeFileName());
        check (p.saveRecipe ("OTT Test"), "recipe with OTT");
        p.resetAll();
        check (p.getSetting ("ott") == 0.0, "Reset All turns OTT off");
        p.loadRecipe ("OTT Test");
        check (p.getSetting ("ott") == 1.0, "recipe restores OTT");
        p.setSetting ("leadout.on", 1);
        settle (p);
        check (p.makeFileName().contains ("leadout"), "lead out in the plugin: " + p.makeFileName());
    }

    std::cout << "v1.6: Freeze Riser + highlight" << std::endl;
    {
        p.resetAll();
        p.setSetting ("trim.on", 1);
        p.setSetting ("freezeriser.on", 1);
        p.setSetting ("freezeriser.phrase", 0);
        settle (p);
        check (p.getResult()->riserText.size() > 0 && ! p.getResult()->riserUsedSelection && std::abs (p.getResult()->audio.size() - spb * 32) < 2, "freeze riser 8 bars from the whole vocal: " + juce::String (p.getResult()->riserText));
        p.setSelection (0.45, 0.65);   // the "lo" of "hello"
        settle (p);
        check (p.hasSelection() && p.getResult()->riserUsedSelection, "highlight is used");
        check (p.makeFileName().contains ("freezeriser"), "file name: " + p.makeFileName());
        juce::MemoryBlock st;
        p.getStateInformation (st);
        VoxProcessor p3;
        p3.setPlayConfigDetails (2, 2, sr, 512);
        p3.prepareToPlay (sr, 512);
        p3.setPlayHead (&ph);
        buf.clear();
        p3.processBlock (buf, midi);
        p3.setStateInformation (st.getData(), (int) st.getSize());
        settle (p3);
        check (p3.hasSelection() && std::abs (p3.getSelectionStart() - 0.45) < 1e-6 && p3.getResult()->riserUsedSelection, "highlight saved with the set");
        check (p.saveRecipe ("Riser Test"), "save riser recipe");
        auto xml = juce::XmlDocument::parse (VoxProcessor::woller().getChildFile ("Recipes").getChildFile ("Riser Test.voxrecipe"));
        check (xml != nullptr && ! xml->hasAttribute ("sel_start") && ! xml->toString().contains ("selStart"), "highlight is NOT stored in recipes");
        p.setSetting ("freezeriser.ending", 2);
        settle (p);
        check (std::abs (p.getResult()->audio.size() - spb * 33) < 2, "Cut + Splash adds one beat");
        p.clearSelection();
        settle (p);
        check (! p.hasSelection() && ! p.getResult()->riserUsedSelection, "clearing the highlight goes back to the whole vocal");
        // SOURCE play: just the highlight, dry, looping
        p.setSelection (0.45, 0.65);
        p.setSetting ("freezeriser.ending", 0);
        p.setSetting ("freezeriser.phrase", 1);
        p.setSetting ("shatter.on", 1);
        settle (p);
        p.setPreviewing (true);
        p.setLooping (true);
        p.setPreviewingSource (true);
        check (p.isPreviewingSource() && ! p.isPreviewing(), "PLAY SOURCE stops the result preview");
        const auto& srcA = p.getSourceAudio();
        const int a0 = (int) std::round (0.45 * sr), b0 = (int) std::round (0.65 * sr);
        juce::AudioBuffer<float> b3 (2, 512);
        double maxErr = 0;
        int pos = a0, blocks = 0;
        while (blocks < 200)
        {
            b3.clear();
            p.processBlock (b3, midi);
            for (int i = 0; i < 512; ++i)
            {
                if (pos >= b0) pos = a0;
                const int edge = 96;
                const float g = (float) std::min ({ 1.0, (double) (pos - a0) / edge, (double) (b0 - 1 - pos) / edge });
                maxErr = std::max (maxErr, (double) std::abs (b3.getSample (0, i) - srcA.ch[0][(size_t) pos] * std::max (0.0f, g)));
                ++pos;
            }
            ++blocks;
        }
        check (p.isPreviewingSource() && maxErr < 1e-6, "PLAY SOURCE loops just the highlight, dry (no Shatter), exact samples");
        p.setLooping (false);
        for (int i = 0; i < 100 && p.isPreviewingSource(); ++i) { b3.clear(); p.processBlock (b3, midi); }
        check (! p.isPreviewingSource(), "with LOOP off it stops at the end of the highlight");
        p.setPreviewingSource (true);
        p.setPreviewing (true);
        check (p.isPreviewing() && ! p.isPreviewingSource(), "PREVIEW stops PLAY SOURCE");
        p.setPreviewing (false);
        p.setSetting ("shatter.on", 0);
        settle (p);
        check (p.getResult()->riserBuildStart > 0, "phrase on: build starts after the phrase: " + juce::String (p.getResult()->riserText));
        p.setPreviewingSource (true);
        for (int i = 0; i < 5; ++i) { b3.clear(); p.processBlock (b3, midi); }
        snapshot (p, fx ("freezeriser"), outDir.getChildFile ("screenshot_freezeriser.png"));
        p.setPreviewingSource (false);
        p.resetAll();
        p.clearSelection();
        settle (p);
    }

    std::cout << "v1.6.2: window size" << std::endl;
    {
        VoxProcessor pz;
        std::unique_ptr<juce::AudioProcessorEditor> ed (pz.createEditor());
        check (ed->getWidth() == 800 && ed->getHeight() == 778, "opens at 80%: " + juce::String (ed->getWidth()) + " x " + juce::String (ed->getHeight()));
        auto* wr = dynamic_cast<VoxEditorWrapper*> (ed.get());
        wr->setScale (0.6f);
        check (ed->getHeight() == 583 && std::abs (pz.getUiScale() - 0.6f) < 0.01f, "size menu 60%: " + juce::String (ed->getWidth()) + " x " + juce::String (ed->getHeight()));
        // the bottom row (Preview / Loop / Save / Drag) must be inside the window at every size
        for (float sc : { 0.6f, 0.7f, 0.8f, 0.9f, 1.0f })
        {
            wr->setScale (sc);
            auto& c = wr->getContent();
            float bx = 0.0f, by = (float) VoxEditor::designH;
            c.getTransform().transformPoint (bx, by);
            check (by <= (float) ed->getHeight() + 0.5f, "bottom row visible at " + juce::String (juce::roundToInt (sc * 100)) + "%");
        }
        juce::MemoryBlock stz;
        wr->setScale (0.7f);
        pz.getStateInformation (stz);
        VoxProcessor pz2;
        pz2.setStateInformation (stz.getData(), (int) stz.getSize());
        pump (200);
        std::unique_ptr<juce::AudioProcessorEditor> ed2 (pz2.createEditor());
        check (ed2->getWidth() == 700, "window size remembered with the set (" + juce::String (ed2->getWidth()) + ")");
        wr->setScale (0.8f);
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        juce::FileOutputStream os (outDir.getChildFile ("screenshot_80pct.png"));
        juce::PNGImageFormat().writeImageToStream (img, os);
    }

    std::cout << "v1.6.3: Airline PA + chime" << std::endl;
    {
        p.resetAll();
        p.setSetting ("trim.on", 1);
        p.setSetting ("telephone.on", 1);
        p.setSetting ("telephone.type", 4);
        p.setSetting ("telephone.chime", 2);
        settle (p);
        check (p.getResult()->vocalStart > 0 && p.makeFileName().contains ("airline-pa"), "Airline PA with chimes: " + p.makeFileName() + " / " + juce::String (p.getResult()->summary));
        snapshot (p, fx ("telephone"), outDir.getChildFile ("screenshot_airline.png"));
        p.resetAll();
        settle (p);
    }

    std::cout << "v1.6.4: click to jump, trim markers" << std::endl;
    {
        p.resetAll();
        p.setSetting ("trim.on", 1);
        p.setSetting ("chop.on", 1);
        p.setSetting ("length", 3);   // 2 bars
        settle (p);
        const int len = p.getResult()->audio.size();
        // click at 75% while stopped: starts playing from exactly there
        p.setLooping (true);
        p.seekPreview (0.75);
        check (p.isPreviewing() && std::abs (p.getPlayPosition() - (int) std::round (0.75 * len)) <= 1, "click to jump starts playback at the clicked spot");
        juce::AudioBuffer<float> b4 (2, 512);
        int played = 0;
        const int toEnd = len - p.getPlayPosition();
        while (played < toEnd + 1024) { b4.clear(); p.processBlock (b4, midi); played += 512; }
        check (p.isPreviewing() && p.getPlayPosition() < 2048, "after the jump it loops back to the start (pos " + juce::String (p.getPlayPosition()) + ")");
        // first samples after a jump fade in (no click)
        p.seekPreview (0.5);
        b4.clear(); p.processBlock (b4, midi);
        const int at = (int) std::round (0.5 * len);
        check (std::abs (b4.getSample (0, 0)) <= std::abs (p.getResult()->audio.ch[0][(size_t) at]) * 0.01f + 1e-6f, "jump fades in");
        p.setPreviewing (false);
        p.setLooping (false);

        // trim markers
        const int autoEnd = p.getResult()->trimEnd;
        p.setTrimPoint (true, 0.5);
        settle (p);
        check (p.isTrimManual (true) && ! p.isTrimManual (false) && std::abs (p.getResult()->trimEnd - (int) std::round (0.5 * sr)) <= 1, "drag OUT to 0.5 s");
        p.setTrimPoint (true, p.getSourceSeconds());
        settle (p);
        check (p.getResult()->trimEnd == p.getSourceAudio().size(), "double-click OUT: no trim at the end");
        juce::MemoryBlock st4;
        p.getStateInformation (st4);
        VoxProcessor p4;
        p4.setPlayConfigDetails (2, 2, sr, 512);
        p4.prepareToPlay (sr, 512);
        p4.setPlayHead (&ph);
        buf.clear();
        p4.processBlock (buf, midi);
        p4.setStateInformation (st4.getData(), (int) st4.getSize());
        settle (p4);
        check (p4.isTrimManual (true) && p4.getResult()->trimEnd == p4.getSourceAudio().size(), "trim markers saved with the set");
        p.setTrimAuto (true);
        settle (p);
        check (! p.isTrimManual (true) && p.getResult()->trimEnd == autoEnd, "Option-click: back to automatic");
        p.setTrimPoint (false, 0.3);
        juce::String err4;
        p.loadFile (hello, err4);
        settle (p);
        check (! p.isTrimManual (false) && ! p.isTrimManual (true), "a new vocal starts with automatic trim");
        p.setTrimPoint (true, 0.55);
        settle (p);
        snapshot (p, fx ("trim"), outDir.getChildFile ("screenshot_trimmarkers.png"));
        p.setTrimAuto (true);
        p.resetAll();
        settle (p);
    }

    std::cout << "v1.6.5: key detection, NEW KEY, Formant voice types" << std::endl;
    {
        auto mel = makeMelodyWav (outDir, sr);
        juce::String e5;
        p.resetAll();
        p.setSetting ("trim.on", 1);
        check (p.loadFile (mel, e5), "load E minor line");
        settle (p);
        const auto& dk = p.getDetectedKey();
        check (dk.tonic == 4 && dk.mode == 1 && dk.status >= 2, "detected key: " + juce::String (vox::keyName (dk.tonic, dk.mode)) + (dk.status == 3 ? " (likely)" : " (unclear)"));
        check (p.getTopShift() == 0 && p.getResult()->keyShift == 0, "NEW KEY untouched: nothing changes");
        p.setNewKey (12 + 9);   // A minor
        settle (p);
        check (p.getTopShift() == 5 && p.getResult()->keyShift == 5, "NEW KEY A minor: +5");
        check (p.makeFileName().contains ("key+5"), "file name: " + p.makeFileName());
        p.setOriginalKeyOverride (7);   // say it's really G major (relative of E minor): A minor -> C major, G -> C = +5
        settle (p);
        check (p.getTopShift() == 5, "corrected ORIGINAL KEY G major -> A minor (= C major) still +5");
        p.setOriginalKeyOverride (-1);
        p.setSetting ("formant.on", 1);
        p.setSetting ("formant.type", 1);   // Male to Female
        settle (p);
        check (p.getResult()->formantOctave == 0 && p.makeFileName().contains ("to-female"), "E3 male + 5 = A3 -> female without an extra octave: " + p.makeFileName());
        juce::MemoryBlock st5;
        p.getStateInformation (st5);
        VoxProcessor p5;
        p5.setPlayConfigDetails (2, 2, sr, 512);
        p5.prepareToPlay (sr, 512);
        p5.setPlayHead (&ph);
        buf.clear();
        p5.processBlock (buf, midi);
        p5.setStateInformation (st5.getData(), (int) st5.getSize());
        settle (p5);
        check (p5.getNewKey() == 21 && p5.getTopShift() == 5 && p5.getResult()->keyShift == 5, "NEW KEY saved with the set");
        snapshot (p, fx ("formant"), outDir.getChildFile ("screenshot_key_gender.png"));
        check (p.saveRecipe ("Gender Test"), "recipe");
        auto rx = juce::XmlDocument::parse (VoxProcessor::woller().getChildFile ("Recipes").getChildFile ("Gender Test.voxrecipe"));
        check (rx != nullptr && ! rx->toString().contains ("newKey") && rx->toString().contains ("formant_type"), "recipe keeps the voice type, not the song key");
        p.loadFile (hello, e5);
        settle (p);
        check (p.getNewKey() == -1 && p.getOriginalKeyOverride() == -1, "a new vocal starts with its own key");
        p.resetAll();
        settle (p);
    }

    std::cout << "v1.6.6: reset buttons" << std::endl;
    {
        p.resetAll();
        p.setSetting ("formant.on", 1);
        p.setSetting ("formant.type", 9);
        p.setSetting ("formant.strength", 40);
        p.setSetting ("shatter.amount", 10);
        p.resetEffectSettings ("formant");
        check (p.getSetting ("formant.type") == 0 && p.getSetting ("formant.strength") == 70 && p.getSetting ("formant.on") == 1 && p.getSetting ("shatter.amount") == 10,
               "RESET puts one effect's settings back, keeps it switched on, leaves other effects alone");
        p.setSetting ("formant.strength", 40);
        p.setSetting ("formant.type", 1);
        settle (p);
        snapshot (p, fx ("formant"), outDir.getChildFile ("screenshot_reset.png"));
        p.resetAll();
        settle (p);
    }

    std::cout << "Screenshots" << std::endl;
    p.loadRecipe ("Crystal Riser");
    p.setSetting ("key", 3);
    p.setSetting ("tailout.on", 1);
    p.setSetting ("chop.on", 1);
    p.setSetting ("length", 2);
    p.generate (false);
    settle (p);
    snapshot (p, fx ("shatter"), outDir.getChildFile ("screenshot.png"));
    snapshot (p, fx ("leadin"), outDir.getChildFile ("screenshot_leadin.png"));
    snapshot (p, fx ("tailout"), outDir.getChildFile ("screenshot_tailout.png"));
    p.setSetting ("prestutter.on", 1);
    p.setSetting ("prestutter.variance", 6);
    settle (p);
    check (p.getResult()->vocalStart > 0 && p.makeFileName().contains ("prestutter6"), "pre stutter in the plugin: " + p.makeFileName());
    snapshot (p, fx ("prestutter"), outDir.getChildFile ("screenshot_prestutter.png"));
    p.resetAll();
    p.loadRecipe ("Ableton Chain");
    settle (p);
    check (p.makeFileName().contains ("overdrive-delay-autopan"), "Ableton Chain recipe: " + p.makeFileName());
    snapshot (p, fx ("overdrive"), outDir.getChildFile ("screenshot_overdrive.png"));
    p.setSetting ("leadout.on", 1);
    p.setSetting ("ott", 1);
    p.setLooping (true);
    settle (p);
    snapshot (p, fx ("leadout"), outDir.getChildFile ("screenshot_leadout.png"));
    p.setLooping (false);
    snapshot (p, fx ("delay"), outDir.getChildFile ("screenshot_delay.png"));
    snapshot (p, fx ("autopan"), outDir.getChildFile ("screenshot_autopan.png"));
    p.setSetting ("trim.sens", -10);
    p.generate (false);
    settle (p);
    snapshot (p, fx ("trim"), outDir.getChildFile ("screenshot_trim.png"));
    VoxProcessor empty;
    snapshot (empty, 1, outDir.getChildFile ("screenshot_empty.png"));

    std::cout << (fails ? juce::String (fails) + " CHECKS FAILED" : juce::String ("ALL CHECKS PASSED")) << std::endl;
    return fails ? 1 : 0;
}
