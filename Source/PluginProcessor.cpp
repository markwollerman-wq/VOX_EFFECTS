// VOX Effects (WOLLER) - plugin processor.
#include "PluginProcessor.h"
#include "PluginEditor.h"

VoxProcessor::VoxProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    applySettings (vox::Settings::defaults());
    settings.addListener (this);
    startTimer (100);
}

VoxProcessor::~VoxProcessor()
{
    renderPool.removeAllJobs (true, 20000);
    stopTimer();
    settings.removeListener (this);
}

bool VoxProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    const auto out = l.getMainOutputChannelSet();
    return (out == juce::AudioChannelSet::stereo() || out == juce::AudioChannelSet::mono())
           && l.getMainInputChannelSet() == out;
}

// ------------------------------------------------------------------ settings
juce::Identifier VoxProcessor::idFor (const std::string& key)
{
    return juce::Identifier (juce::String (key).replaceCharacter ('.', '_'));
}

double VoxProcessor::getSetting (const std::string& key) const
{
    return (double) settings.getProperty (idFor (key), vox::Settings().get (key));
}

void VoxProcessor::setSetting (const std::string& key, double v)
{
    settings.setProperty (idFor (key), v, nullptr);
}

vox::Settings VoxProcessor::currentSettings() const
{
    vox::Settings s = vox::Settings::defaults();
    for (auto& kv : s.v)
        kv.second = (double) settings.getProperty (idFor (kv.first), kv.second);
    if (const int ts = getTopShift(); ts != 0) s.set ("keyshift.top", ts);   // NEW KEY move (not in recipes)
    if (trimInSec >= 0.0) s.set ("trim.in", trimInSec);     // hand-placed trim markers (not in recipes either)
    if (trimOutSec >= 0.0) s.set ("trim.out", trimOutSec);
    if (hasSelection())   // the highlight travels with the render, but isn't part of the settings tree (so not in recipes)
    {
        s.set ("sel.start", selStart);
        s.set ("sel.end", selEnd);
    }
    return s;
}

void VoxProcessor::setOriginalKeyOverride (int idx)
{
    origKeyOverride = juce::jlimit (-1, 23, idx);
    if (wantResult) dirtyTicks = 2;
    sendChangeMessage();
}

void VoxProcessor::setNewKey (int idx)
{
    newKeyIdx = juce::jlimit (-1, 23, idx);
    if (wantResult) dirtyTicks = 2;
    sendChangeMessage();
}

void VoxProcessor::getOriginalKey (int& tonic, int& mode) const
{
    if (origKeyOverride >= 0) { tonic = origKeyOverride % 12; mode = origKeyOverride / 12; return; }
    tonic = detectedKey.tonic;
    mode = detectedKey.mode;
}

int VoxProcessor::getTopShift() const
{
    int tonic, mode;
    getOriginalKey (tonic, mode);
    if (newKeyIdx < 0 || tonic < 0) return 0;
    return vox::keyShiftSemis (tonic, mode, newKeyIdx);
}

void VoxProcessor::setTrimPoint (bool out, double sec)
{
    (out ? trimOutSec : trimInSec) = juce::jlimit (0.0, getSourceSeconds(), sec);
    if (wantResult) dirtyTicks = 2;
    sendChangeMessage();
}

void VoxProcessor::setTrimAuto (bool out)
{
    (out ? trimOutSec : trimInSec) = -1.0;
    if (wantResult) dirtyTicks = 2;
    sendChangeMessage();
}

void VoxProcessor::seekPreview (double frac)
{
    if (! hasResult()) return;
    previewingSource = false;
    const int len = result->audio.size();
    xfadeLeft = 0;
    playPos = juce::jlimit (0, std::max (0, len - 1), (int) std::round (frac * len));
    jumpFade = 256;
    previewing = true;
    sendChangeMessage();
}

void VoxProcessor::updateSourceRange()
{
    const int n = source ? source->size() : 0;
    int a = 0, b = n;
    if (hasSelection())
    {
        a = juce::jlimit (0, n, (int) std::round (selStart * renderSr));
        b = juce::jlimit (a, n, (int) std::round (selEnd * renderSr));
        if (b - a < 32) { a = 0; b = n; }
    }
    srcA = a;
    srcB = b;
    const int p = srcPos.load();
    if (p < a || p >= b) srcPos = a;
}

void VoxProcessor::setPreviewingSource (bool on)
{
    if (on && (! hasSource() || source == nullptr)) return;
    if (on) previewing = false;   // only one thing plays at a time
    {
        const juce::SpinLock::ScopedLockType sl (playLock);
        playingSource = source;
    }
    updateSourceRange();
    srcPos = srcA.load();
    previewingSource = on;
    sendChangeMessage();
}

double VoxProcessor::getSourcePreviewPosition() const
{
    if (! previewingSource || source == nullptr || source->size() == 0) return -1.0;
    return (double) srcPos.load() / source->size();
}

void VoxProcessor::setSelection (double startSec, double endSec)
{
    if (endSec < startSec) std::swap (startSec, endSec);
    selStart = juce::jlimit (0.0, getSourceSeconds(), startSec);
    selEnd = juce::jlimit (0.0, getSourceSeconds(), endSec);
    if (selEnd - selStart < 0.02) { clearSelection(); return; }
    updateSourceRange();
    if (wantResult) dirtyTicks = 2;
    sendChangeMessage();
}

void VoxProcessor::clearSelection()
{
    const bool had = hasSelection();
    selStart = selEnd = -1.0;
    updateSourceRange();
    if (had && wantResult) dirtyTicks = 2;
    sendChangeMessage();
}

void VoxProcessor::applySettings (const vox::Settings& s)
{
    auto d = vox::Settings::defaults();
    for (auto& kv : d.v) setSetting (kv.first, s.get (kv.first));
}

void VoxProcessor::resetAll()
{
    auto d = vox::Settings::defaults();
    for (auto& e : vox::effects()) d.set (e.id + ".on", 0.0);   // Reset All switches everything off
    d.set ("ott", 0.0);
    applySettings (d);
}

void VoxProcessor::resetEffectSettings (const std::string& id)
{
    for (auto& e : vox::effects())
        if (e.id == id)
            for (auto& p : e.params) setSetting (p.key, p.def);
}

void VoxProcessor::valueTreePropertyChanged (juce::ValueTree&, const juce::Identifier&)
{
    if (wantResult) dirtyTicks = 2;   // regenerate ~200 ms after the last change
}

void VoxProcessor::timerCallback()
{
    if (dirtyTicks > 0 && --dirtyTicks == 0)
    {
        dirtyTicks = -1;
        generate (false);
    }
    // follow Ableton's tempo
    if (wantResult && hasSource() && std::abs (hostBpm.load() - renderedBpm) > 0.01 && dirtyTicks < 0)
        generate (false);
}

// ------------------------------------------------------------------ source
bool VoxProcessor::loadFile (const juce::File& f, juce::String& error)
{
    juce::AudioFormatManager fm;
    fm.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> r (fm.createReaderFor (f));
    if (r == nullptr) { error = "Can't read " + f.getFileName() + ". Use WAV, AIFF, FLAC, MP3 or OGG."; return false; }
    const auto maxLen = (juce::int64) (r->sampleRate * 60.0);
    if (r->lengthInSamples > maxLen) { error = "That file is longer than 60 seconds. Trim it to the vocal first."; return false; }
    juce::AudioBuffer<float> buf (2, (int) r->lengthInSamples);
    r->read (&buf, 0, (int) r->lengthInSamples, 0, true, true);
    if (r->numChannels == 1) buf.copyFrom (1, 0, buf, 0, 0, buf.getNumSamples());
    sourceOrig = std::move (buf);
    sourceOrigSr = r->sampleRate;
    sourceName = f.getFileNameWithoutExtension();
    selStart = selEnd = -1.0;   // a new vocal starts with no highlight
    trimInSec = trimOutSec = -1.0;   // and automatic trim
    origKeyOverride = newKeyIdx = -1;   // and its own key
    resampleSource();
    generate (true);
    return true;
}

void VoxProcessor::resampleSource()
{
    source = nullptr;
    if (sourceOrig.getNumSamples() == 0) return;
    auto out = std::make_shared<vox::Audio>();
    const double ratio = sourceOrigSr / renderSr;
    const int outLen = (int) std::ceil (sourceOrig.getNumSamples() / ratio);
    out->resize (outLen);
    for (int c = 0; c < 2; ++c)
    {
        if (std::abs (ratio - 1.0) < 1e-9)
            std::copy (sourceOrig.getReadPointer (c), sourceOrig.getReadPointer (c) + outLen, out->ch[c].begin());
        else
        {
            juce::LagrangeInterpolator li;
            std::vector<float> padded ((size_t) sourceOrig.getNumSamples() + 8, 0.0f);
            std::copy (sourceOrig.getReadPointer (c), sourceOrig.getReadPointer (c) + sourceOrig.getNumSamples(), padded.begin());
            li.process (ratio, padded.data(), out->ch[c].data(), outLen);
        }
    }
    source = out;
    detectedKey = vox::detectKey (*source, renderSr);
    {
        const juce::SpinLock::ScopedLockType sl (playLock);
        playingSource = source;
    }
    updateSourceRange();
}

void VoxProcessor::prepareToPlay (double sampleRate, int)
{
    if (std::abs (sampleRate - renderSr) > 0.5)
    {
        renderSr = sampleRate;
        juce::MessageManager::callAsync ([safe = juce::WeakReference<VoxProcessor> (this), this] {
            if (safe == nullptr) return;
            resampleSource();
            if (wantResult) generate (false);
        });
    }
    playPos = 0;
}

// ------------------------------------------------------------------ generate / preview
void VoxProcessor::generate (bool newVariation, bool synchronous)
{
    if (! hasSource() || source == nullptr) return;
    if (newVariation) seed = (uint32_t) juce::Random::getSystemRandom().nextInt (0x7fffffff) + 1u;
    renderedBpm = hostBpm.load();
    wantResult = true;
    const int id = ++requestId;
    auto src = source;
    const double sr = renderSr, bpm = renderedBpm;
    const auto st = currentSettings();
    const uint32_t sd = seed;
    if (synchronous)
    {
        publish (std::make_shared<vox::RenderResult> (vox::render (*src, sr, bpm, st, sd)), id);
        return;
    }
    rendering = true;
    sendChangeMessage();
    renderPool.addJob ([this, src, sr, bpm, st, sd, id, safe = juce::WeakReference<VoxProcessor> (this)] {
        if (id != requestId.load()) return;   // a newer request is already waiting: skip this one
        std::shared_ptr<const vox::RenderResult> r = std::make_shared<vox::RenderResult> (vox::render (*src, sr, bpm, st, sd));
        juce::MessageManager::callAsync ([safe, r, id] {
            if (auto* p = safe.get()) p->publish (r, id);
        });
    });
}

void VoxProcessor::publish (std::shared_ptr<const vox::RenderResult> r, int id)
{
    if (id != requestId.load()) return;   // outdated
    result = r;
    {
        const juce::SpinLock::ScopedLockType sl (playLock);
        if (previewing.load() && playing != nullptr)
        {
            playingOld = playing;                       // crossfade from what's playing now
            xfadeLen = std::max (1, (int) (renderSr * 0.012));
            xfadeLeft = xfadeLen;
        }
        playing = r;
        if (playPos.load() >= r->audio.size())
        {
            if (looping.load()) playPos = 0;
            else previewing = false;
        }
    }
    rendering = false;
    sendChangeMessage();
}

void VoxProcessor::setPreviewing (bool on)
{
    if (on && ! hasResult()) return;
    if (on) previewingSource = false;   // only one thing plays at a time
    xfadeLeft = 0;
    playPos = 0;
    previewing = on;
    sendChangeMessage();
}

double VoxProcessor::getPreviewPosition() const
{
    if (! previewing || ! hasResult()) return -1.0;
    return (double) playPos.load() / std::max (1, result->audio.size());
}

void VoxProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals nd;
    if (auto* ph = getPlayHead())
        if (auto pos = ph->getPosition())
            if (auto bpm = pos->getBpm())
            {
                hostBpm = *bpm;
                bpmFromHost = true;
            }

    // SOURCE play: the original sample, dry; loops over the highlight with LOOP on
    if (previewingSource.load())
    {
        std::shared_ptr<const vox::Audio> src;
        {
            const juce::SpinLock::ScopedTryLockType sl (playLock);
            if (! sl.isLocked()) return;
            src = playingSource;
        }
        if (src == nullptr || src->size() == 0) return;
        const int a0 = juce::jlimit (0, src->size() - 1, srcA.load()), b0 = juce::jlimit (a0 + 1, src->size(), srcB.load());
        int p = srcPos.load();
        if (p < a0 || p >= b0) p = a0;
        for (int i = 0; i < buffer.getNumSamples(); ++i)
        {
            if (p >= b0)
            {
                if (! looping.load()) { previewingSource = false; break; }
                p = a0;
            }
            // tiny fades at the highlight edges so looping doesn't click
            const int edge = 96;
            const float g = (float) std::min ({ 1.0, (double) (p - a0) / edge, (double) (b0 - 1 - p) / edge });
            for (int c = 0; c < buffer.getNumChannels(); ++c)
                buffer.addSample (c, i, src->ch[std::min (c, 1)][(size_t) p] * std::max (0.0f, g));
            ++p;
        }
        srcPos = p;
        return;
    }
    // the track's own audio passes through untouched; preview is added on top
    if (! previewing.load()) return;
    std::shared_ptr<const vox::RenderResult> r, old;
    {
        const juce::SpinLock::ScopedTryLockType sl (playLock);
        if (! sl.isLocked()) return;
        r = playing;
        old = playingOld;
    }
    if (r == nullptr || r->audio.size() == 0) return;
    const int n = buffer.getNumSamples(), len = r->audio.size(), chans = buffer.getNumChannels();
    const bool loop = looping.load();
    int p = playPos.load(), xf = xfadeLeft.load();
    const int xfLen = std::max (1, xfadeLen);
    for (int i = 0; i < n; ++i)
    {
        if (p >= len)
        {
            if (! loop) { previewing = false; break; }
            p = 0;   // LOOP: start again straight away
        }
        // a new render swaps in at the same spot with a short crossfade from the old one
        const float f = (xf > 0 && old != nullptr) ? (float) xf / (float) xfLen : 0.0f;
        const int jf = jumpFade.load();
        const float jg = jf > 0 ? 1.0f - (float) jf / 256.0f : 1.0f;
        if (jf > 0) jumpFade = jf - 1;
        for (int c = 0; c < chans; ++c)
        {
            const int ch = std::min (c, 1);
            float v = r->audio.ch[ch][(size_t) p];
            if (f > 0.0f)
                v = v * (1.0f - f) + (p < old->audio.size() ? old->audio.ch[ch][(size_t) p] : 0.0f) * f;
            buffer.addSample (c, i, v * jg);
        }
        if (xf > 0) --xf;
        ++p;
    }
    playPos = p;
    xfadeLeft = xf;
}

// ------------------------------------------------------------------ files
juce::File VoxProcessor::woller()
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("WOLLER").getChildFile ("VOX Effects");
}

juce::String VoxProcessor::makeFileName() const
{
    auto base = juce::File::createLegalFileName (sourceName.isEmpty() ? "vocal" : sourceName).replaceCharacter (' ', '-');
    juce::String n = base + "_VOX_" + juce::String (result ? result->tag : "trim");
    if (result && result->leadBars > 0) n << "_vocal-at-bar" << (result->leadBars + 1);
    return n;
}

juce::File VoxProcessor::uniqueFile (const juce::File& folder, const juce::String& name)
{
    folder.createDirectory();
    auto f = folder.getChildFile (name + ".wav");
    for (int i = 2; f.exists(); ++i) f = folder.getChildFile (name + "_" + juce::String (i) + ".wav");
    return f;
}

bool VoxProcessor::writeWav (const juce::File& f, const vox::RenderResult& r) const
{
    juce::AudioBuffer<float> buf (2, r.audio.size());
    for (int c = 0; c < 2; ++c) buf.copyFrom (c, 0, r.audio.ch[c].data(), r.audio.size());
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> os (f.createOutputStream());
    if (os == nullptr) return false;
    juce::WavAudioFormat wav;
    juce::StringPairArray meta;
    meta.set (juce::WavAudioFormat::bwavDescription, "WOLLER VOX Effects");
    meta.set ("tempo", juce::String (r.bpm, 2));
    auto* raw = os.get();
    std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (raw, r.sampleRate, 2, 24, meta, 0));
    if (w == nullptr) return false;
    os.release();
    return w->writeFromAudioSampleBuffer (buf, 0, buf.getNumSamples());
}

juce::File VoxProcessor::writeRenderForDrag()
{
    if (! hasResult()) return {};
    // Kept in ~/Music/WOLLER/VOX Effects/Renders (not a temp folder) so Ableton never loses the file.
    auto f = uniqueFile (woller().getChildFile ("Renders"), makeFileName());
    return writeWav (f, *result) ? f : juce::File();
}

juce::File VoxProcessor::saveToLibrary (juce::String& whereText)
{
    if (! hasResult()) return {};
    auto userLib = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Ableton").getChildFile ("User Library");
    juce::File folder;
    if (userLib.isDirectory())
    {
        folder = userLib.getChildFile ("Samples").getChildFile ("VOX Effects");
        whereText = "User Library > Samples > VOX Effects";
    }
    else
    {
        folder = woller().getChildFile ("Saved");
        whereText = "Music > WOLLER > VOX Effects > Saved";
    }
    auto f = uniqueFile (folder, makeFileName());
    return writeWav (f, *result) ? f : juce::File();
}

// ------------------------------------------------------------------ recipes
static const char* kBuiltIn[] = { "Crystal Riser", "Glitch Hello", "Backwards Ghost", "Tape Drop", "Ableton Chain" };

vox::Settings VoxProcessor::builtInRecipe (int i)
{
    auto s = vox::Settings::defaults();
    s.set ("trim.on", 1);
    switch (i)
    {
        case 0: s.set ("shatter.on", 1); s.set ("leadin.on", 1); s.set ("leadin.style", 2); s.set ("leadin.length", 2); break;
        case 1: s.set ("length", 2); s.set ("chop.on", 1); s.set ("chop.div", 2); s.set ("shuffle.on", 1);
                s.set ("stutter.on", 1); s.set ("stutter.ramp", 1); break;
        case 2: s.set ("reverse.on", 1); s.set ("reverse.what", 1); s.set ("harmony.on", 1);
                s.set ("shatter.on", 1); s.set ("shatter.amount", 25); s.set ("shatter.crush", 0); s.set ("shatter.space", 100); break;
        case 3: s.set ("length", 2); s.set ("chop.on", 1); s.set ("chop.div", 1); s.set ("tapestop.on", 1); break;
        case 4: s.set ("overdrive.on", 1); s.set ("delay.on", 1); s.set ("autopan.on", 1); break;   // Overdrive + Delay + Auto Pan at the Ableton settings
        default: break;
    }
    return s;
}

int VoxProcessor::numBuiltInRecipes() const { return (int) std::size (kBuiltIn); }

juce::StringArray VoxProcessor::getRecipeNames() const
{
    juce::StringArray names;
    for (auto* n : kBuiltIn) names.add (n);
    juce::StringArray saved;
    for (auto& f : woller().getChildFile ("Recipes").findChildFiles (juce::File::findFiles, false, "*.voxrecipe"))
        saved.add (f.getFileNameWithoutExtension());
    saved.sort (true);
    names.addArray (saved);
    return names;
}

bool VoxProcessor::loadRecipe (const juce::String& name)
{
    for (int i = 0; i < numBuiltInRecipes(); ++i)
        if (name == kBuiltIn[i]) { applySettings (builtInRecipe (i)); return true; }
    auto f = woller().getChildFile ("Recipes").getChildFile (name + ".voxrecipe");
    auto xml = juce::XmlDocument::parse (f);
    if (xml == nullptr) return false;
    auto t = juce::ValueTree::fromXml (*xml);
    auto s = vox::Settings::defaults();
    for (auto& kv : s.v) kv.second = (double) t.getProperty (idFor (kv.first), kv.second);
    applySettings (s);
    return true;
}

bool VoxProcessor::saveRecipe (const juce::String& name)
{
    auto clean = juce::File::createLegalFileName (name.trim());
    if (clean.isEmpty()) return false;
    auto folder = woller().getChildFile ("Recipes");
    folder.createDirectory();
    auto t = settings.createCopy();
    t.setProperty ("recipeName", name.trim(), nullptr);
    if (auto xml = t.createXml()) return xml->writeTo (folder.getChildFile (clean + ".voxrecipe"));
    return false;
}

// ------------------------------------------------------------------ Ableton state
void VoxProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree st ("VoxEffects");
    st.setProperty ("version", 1, nullptr);
    st.appendChild (settings.createCopy(), nullptr);
    st.setProperty ("seed", (int) seed, nullptr);
    st.setProperty ("hasResult", wantResult, nullptr);
    st.setProperty ("selStart", selStart, nullptr);
    st.setProperty ("uiScale", (double) uiScale, nullptr);
    st.setProperty ("trimIn", trimInSec, nullptr);
    st.setProperty ("origKey", origKeyOverride, nullptr);
    st.setProperty ("newKey", newKeyIdx, nullptr);
    st.setProperty ("trimOut", trimOutSec, nullptr);
    st.setProperty ("selEnd", selEnd, nullptr);
    if (hasSource())
    {
        st.setProperty ("sourceName", sourceName, nullptr);
        juce::MemoryBlock mb;
        {
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::MemoryOutputStream (mb, false), sourceOrigSr, 2, 24, {}, 0));
            if (w) w->writeFromAudioSampleBuffer (sourceOrig, 0, sourceOrig.getNumSamples());
        }
        st.setProperty ("sourceWav", juce::Base64::toBase64 (mb.getData(), mb.getSize()), nullptr);
    }
    if (auto xml = st.createXml()) copyXmlToBinary (*xml, dest);
}

void VoxProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;
    auto st = juce::ValueTree::fromXml (*xml);
    if (! st.hasType ("VoxEffects")) return;
    auto saved = st.getChildWithName ("Settings");
    auto s = vox::Settings::defaults();
    for (auto& kv : s.v) kv.second = (double) saved.getProperty (idFor (kv.first), kv.second);
    const bool hadResult = (bool) st.getProperty ("hasResult", false);
    const juce::String wavB64 = st.getProperty ("sourceWav").toString();
    const juce::String name = st.getProperty ("sourceName").toString();
    const uint32_t savedSeed = (uint32_t) (int) st.getProperty ("seed", 1);
    const double savedSelS = (double) st.getProperty ("selStart", -1.0), savedSelE = (double) st.getProperty ("selEnd", -1.0);
    uiScale = juce::jlimit (0.5f, 1.2f, (float) (double) st.getProperty ("uiScale", 0.8));
    const double savedTi = (double) st.getProperty ("trimIn", -1.0), savedTo = (double) st.getProperty ("trimOut", -1.0);
    const int savedOrigKey = (int) st.getProperty ("origKey", -1), savedNewKey = (int) st.getProperty ("newKey", -1);

    juce::MessageManager::callAsync ([safe = juce::WeakReference<VoxProcessor> (this), this, s, hadResult, wavB64, name, savedSeed, savedSelS, savedSelE, savedTi, savedTo, savedOrigKey, savedNewKey] {
        if (safe == nullptr) return;
        wantResult = false;
        applySettings (s);
        seed = savedSeed;
        if (wavB64.isNotEmpty())
        {
            juce::MemoryOutputStream mo;
            if (juce::Base64::convertFromBase64 (mo, wavB64))
            {
                juce::WavAudioFormat wav;
                std::unique_ptr<juce::AudioFormatReader> r (wav.createReaderFor (new juce::MemoryInputStream (mo.getData(), mo.getDataSize(), true), true));
                if (r != nullptr)
                {
                    juce::AudioBuffer<float> buf (2, (int) r->lengthInSamples);
                    r->read (&buf, 0, (int) r->lengthInSamples, 0, true, true);
                    sourceOrig = std::move (buf);
                    sourceOrigSr = r->sampleRate;
                    sourceName = name;
                    resampleSource();
                }
            }
        }
        selStart = savedSelS;
        selEnd = savedSelE;
        trimInSec = savedTi;
        trimOutSec = savedTo;
        origKeyOverride = savedOrigKey;
        newKeyIdx = savedNewKey;
        dirtyTicks = -1;
        if (hadResult && hasSource()) generate (false);
        else sendChangeMessage();
    });
}

juce::AudioProcessorEditor* VoxProcessor::createEditor() { return new VoxEditorWrapper (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new VoxProcessor(); }
