// VOX Effects (WOLLER) - offline render engine. Plain C++17, no JUCE, so it can be tested on its own.
#pragma once
#include "Params.h"
#include <cstdint>
#include <string>
#include <vector>

namespace vox
{
// Always 2 channels (mono sources are duplicated on load).
struct Audio
{
    std::vector<float> ch[2];
    int size() const { return (int) ch[0].size(); }
    void resize (int n) { ch[0].assign ((size_t) n, 0.0f); ch[1].assign ((size_t) n, 0.0f); }
    float peak() const;
};

struct Step   // one grid step of the result (used by Reverse / Pitch step / Stutter)
{
    int start = 0, len = 0, slice = 0, rep = 0;
};

struct RenderResult
{
    Audio audio;
    double sampleRate = 44100.0, bpm = 120.0;
    int vocalStart = 0;        // sample where the vocal hits (after Lead In)
    int leadBars = 0;          // whole bars added in front by Lead In
    int trimStart = 0, trimEnd = 0;   // trimmed region in source samples (for the source display)
    std::string summary;       // "4 slices x 8 = 2 bars"
    std::string tag;           // "chop16-shatter-leadin" for file names
    int detectedMidi = -1;     // main note of the vocal before Key shift (-1 = not sure)
    int keyShift = 0;          // semitones applied by the KEY control
    int formantOctave = 0;     // octave moved by a Formant voice type (keeps the key)
    std::string riserText;     // Freeze Riser readout, e.g. "word x6 . syllable x8 . sound x16 . freeze 2 bars"
    int riserCounts[3] = { 0, 0, 0 };   // word / syllable / sound repeats
    bool riserUsedSelection = false;
    int riserBuildStart = 0, riserBuildLen = 0;   // where the build starts (after the phrase) and how long it is
    std::vector<int> riserHitTimes, riserHitLens; // for testing smoothness
    bool ok = false;
};

// Renders the whole chain. Same source + settings + seed always gives the same result.
RenderResult render (const Audio& source, double sampleRate, double bpm, const Settings& s, uint32_t seed);

// Main note of a vocal as a MIDI number, or -1 when no clear pitch is found.
int detectNote (const Audio& a, double sampleRate);

// Key of a vocal. status: 0 = no pitch found, 1 = not enough notes (tonic = main note, mode unknown),
// 2 = unclear (best guess + alternative), 3 = likely.
struct KeyInfo
{
    int tonic = -1, mode = -1, status = 0;
    int altTonic = -1, altMode = -1;
    double confidence = 0.0;
};
KeyInfo detectKey (const Audio& a, double sampleRate);

// Helper used by the UI for the source display: where Trim would cut.
void findTrim (const Audio& a, double sampleRate, double sensDb, bool doStart, bool doEnd, int& start, int& end);
} // namespace vox
