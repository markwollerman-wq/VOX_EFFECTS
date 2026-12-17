// VOX Effects (WOLLER) - the settings table shared by the engine, the UI and recipes.
#pragma once
#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace vox
{
enum class ParamType { Knob, Choice };

struct ParamDef
{
    std::string key;    // full key, e.g. "shatter.amount"
    std::string label;  // shown under the control
    ParamType type;
    double minV, maxV, def;
    std::vector<std::string> choices;  // for Choice params, value = index
    std::string suffix;                // for knobs, e.g. " %"
    double step = 0.0;                 // knob step (0 = automatic)
};

struct EffectDef
{
    std::string id;     // "shatter"
    std::string name;   // "SHATTER"
    std::vector<ParamDef> params;
};

inline ParamDef knob (const std::string& k, const std::string& l, double mn, double mx, double d, const std::string& sfx = "", double step = 0.0)
{
    return { k, l, ParamType::Knob, mn, mx, d, {}, sfx, step };
}
inline ParamDef choice (const std::string& k, const std::string& l, std::vector<std::string> c, int d)
{
    return { k, l, ParamType::Choice, 0.0, (double) c.size() - 1, (double) d, std::move (c), "", 0.0 };
}

// Pre Stutter patterns: groups of hits, -1 = a fast roll (8 hits at double speed, 4 steps long).
inline const std::vector<int>& preStutterGroups (int variance)
{
    static const std::vector<std::vector<int>> g = {
        { 1 }, { 2 }, { 3 }, { 1, 3 }, { 2, 3 }, { 1, 2, 3 }, { 3, 3 }, { 1, 3, 3 }, { 2, 3, 4 }, { 1, 2, 3, 4 }, { 1, 2, 3, -1 } };
    return g[(size_t) std::max (0, std::min (10, variance - 1))];
}

// Total length in steps (gaps between groups, plus one before the word if gap is on).
inline int preStutterSteps (int variance, bool gapBeforeWord)
{
    const auto& g = preStutterGroups (variance);
    int steps = 0;
    for (int n : g) steps += n < 0 ? 4 : n;
    return steps + (int) g.size() - 1 + (gapBeforeWord ? 1 : 0);
}

// Text preview, e.g. "ro · rororo · ROCK".
inline std::string preStutterText (int variance, bool gapBeforeWord)
{
    std::string t;
    const auto& g = preStutterGroups (variance);
    for (size_t i = 0; i < g.size(); ++i)
    {
        if (i) t += " \u00b7 ";
        if (g[i] < 0) t += "rorororororororo";
        else for (int k = 0; k < g[i]; ++k) t += "ro";
    }
    return t + (gapBeforeWord ? " \u00b7 ROCK" : "-ROCK");
}

// ---- keys: index 0-11 = C..B major, 12-23 = C..B minor
inline std::string keyName (int tonic, int mode)   // mode 0 major, 1 minor, -1 unknown
{
    static const char* n[12] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    if (tonic < 0) return "?";
    return std::string (n[tonic % 12]) + (mode == 1 ? " minor" : (mode == 0 ? " major" : ""));
}

// Shortest move (-5..+6 semitones) from the original key to a target key. A pitch shift keeps the mode,
// so a minor vocal heading for a major key goes to that key's relative minor (same notes), and vice versa.
inline int keyShiftSemis (int origTonic, int origMode, int targetIdx, int* effTonic = nullptr)
{
    int tt = targetIdx % 12;
    const int tm = targetIdx / 12;
    if (origMode >= 0 && tm != origMode) tt = origMode == 1 ? (tt + 9) % 12 : (tt + 3) % 12;
    if (effTonic) *effTonic = tt;
    int d = ((tt - origTonic) % 12 + 12) % 12;
    if (d > 6) d -= 12;
    return d;
}

inline const std::vector<std::string>& lengthChoices()
{
    static const std::vector<std::string> c = { "Original", "1/2 bar", "1 bar", "2 bars", "4 bars", "8 bars" };
    return c;
}

// Chain order. The engine runs the effects in exactly this order.
inline const std::vector<EffectDef>& effects()
{
    static const std::vector<EffectDef> fx = {
        { "trim", "TRIM", { choice ("trim.start", "Start", { "Off", "On" }, 1),
                            choice ("trim.end", "End", { "Off", "On" }, 1),
                            knob ("trim.sens", "Start Sensitivity", -70, -3, -45, " dB"),
                            knob ("trim.fade", "Fade", 1, 20, 4, " ms") } },
        { "freezeriser", "FREEZE RISER", { choice ("freezeriser.length", "Riser Length", { "1 bar", "2 bars", "4 bars", "8 bars", "16 bars", "32 bars" }, 3),
                                           choice ("freezeriser.phrase", "Include Phrase", { "Off", "On" }, 1),
                                           knob ("freezeriser.word", "Word", 0, 100, 50, " %", 1.0),
                                           knob ("freezeriser.freeze", "Freeze Point", 10, 95, 75, " %", 1.0),
                                           knob ("freezeriser.rise", "Pitch Rise", 0, 24, 12, " st", 1.0),
                                           knob ("freezeriser.curve", "Rise Curve", 0, 100, 50, " %", 1.0),
                                           choice ("freezeriser.grid", "Grid", { "Steps", "Accelerating", "Smooth" }, 2),
                                           knob ("freezeriser.blend", "Blend", 0, 100, 30, " %", 1.0),
                                           knob ("freezeriser.build", "Build", 0, 100, 50, " %", 1.0),
                                           knob ("freezeriser.filter", "Filter Sweep", 0, 100, 0, " %", 1.0),
                                           choice ("freezeriser.ending", "Ending", { "Cut", "Fade", "Cut + Splash" }, 0) } },
        { "stretch", "STRETCH", { choice ("stretch.mode", "Mode", { "Fit to Length", "Amount" }, 0),
                                  choice ("stretch.amount", "Amount", { "x1.5", "x2", "x3", "x4", "x8" }, 1),
                                  choice ("stretch.style", "Style", { "Clean", "Tape", "Ambient" }, 0),
                                  knob ("stretch.smooth", "Smoothness", 0, 100, 40, " %") } },
        { "chop", "CHOP", { choice ("chop.div", "Chop", { "1/4", "1/8", "1/16", "1/32" }, 2) } },
        { "shuffle", "SHUFFLE", { knob ("shuffle.amount", "Amount", 0, 100, 100, " %") } },
        { "halfdbl", "SPEED", { choice ("halfdbl.mode", "Speed", { "Half", "Double", "Triple", "Quad" }, 0),
                                   choice ("halfdbl.style", "Style", { "Keep pitch", "Tape" }, 0) } },
        { "reverse", "REVERSE", { choice ("reverse.what", "Reverse", { "Each slice", "Whole" }, 0) } },
        { "freeze", "FREEZE", { knob ("freeze.pos", "Position", 0, 100, 30, " %"),
                                knob ("freeze.grain", "Smoothness", 20, 250, 90, " ms"),
                                knob ("freeze.mix", "Mix", 0, 100, 100, " %") } },
        { "pitch", "PITCH", { knob ("pitch.semis", "Semitones", -12, 12, 5, " st"),
                              knob ("pitch.step", "Step", -3, 3, 0, " st") } },
        { "formant", "FORMANT", { choice ("formant.type", "Type", { "Manual", "Male to Female", "Female to Male", "Child", "Giant", "Chipmunk", "Whisper", "Alien", "Elder", "Demon" }, 0),
                                  knob ("formant.strength", "Strength", 0, 100, 70, " %", 1.0),
                                  knob ("formant.amount", "Shift (Manual)", -12, 12, -5, "", 1.0),
                                  knob ("formant.fine", "Fine", -6, 6, 0, "", 0.5) } },
        { "harmony", "HARMONY", { choice ("harmony.layers", "Layers", { "Octave up", "Octave down", "Fifth up", "Oct up + down", "Choir (all)" }, 3),
                                  knob ("harmony.mix", "Mix", 0, 100, 50, " %") } },
        { "stutter", "STUTTER", { choice ("stutter.rate", "Rate", { "1/32", "1/64", "1/128" }, 0),
                                  knob ("stutter.amount", "Amount", 0, 100, 30, " %"),
                                  choice ("stutter.ramp", "Ramp", { "Off", "On" }, 1) } },
        { "gate", "GATE", { choice ("gate.pattern", "Pattern", { "8ths", "16ths", "Offbeat 16ths", "Trance A", "Trance B", "Dotted" }, 3),
                            knob ("gate.depth", "Depth", 0, 100, 100, " %") } },
        { "robot", "ROBOT", { knob ("robot.tone", "Tone", 50, 300, 120, " Hz"),
                              knob ("robot.mix", "Mix", 0, 100, 100, " %") } },
        // Defaults below match Ableton's Overdrive / Delay / Auto Pan Legacy as set in the reference screenshot.
        { "overdrive", "OVERDRIVE", { knob ("overdrive.freq", "Freq", 50, 18000, 1960, " Hz", 1.0),
                                      knob ("overdrive.width", "Width", 0.5, 9.0, 3.16, "", 0.01),
                                      knob ("overdrive.drive", "Drive", 0, 100, 41, " %", 1.0),
                                      knob ("overdrive.tone", "Tone", 0, 100, 50, " %", 1.0),
                                      knob ("overdrive.dynamics", "Dynamics", 0, 100, 21, " %", 1.0),
                                      knob ("overdrive.mix", "Dry/Wet", 0, 100, 100, " %", 1.0) } },
        { "telephone", "TELEPHONE", { choice ("telephone.type", "Type", { "Landline", "Cell", "Walkie-talkie", "Old radio", "Airline PA", "Airport Terminal" }, 0),
                                      knob ("telephone.drive", "Drive", 0, 100, 40, " %"),
                                      knob ("telephone.noise", "Noise", 0, 100, 25, " %"),
                                      knob ("telephone.mix", "Mix", 0, 100, 100, " %"),
                                      choice ("telephone.chime", "Chime", { "Off", "Before", "Before + After" }, 0) } },
        { "shatter", "SHATTER", { knob ("shatter.amount", "Amount", 0, 100, 70, " %"),
                                  knob ("shatter.crush", "Crush", 0, 100, 40, " %"),
                                  knob ("shatter.space", "Space", 0, 100, 50, " %"),
                                  knob ("shatter.mix", "Mix", 0, 100, 100, " %") } },
        { "delay", "DELAY", { choice ("delay.left", "Left", { "1", "2", "3", "4", "5", "6", "8", "16" }, 1),
                              choice ("delay.right", "Right", { "1", "2", "3", "4", "5", "6", "8", "16" }, 1),
                              choice ("delay.link", "Link", { "Off", "On" }, 1),
                              knob ("delay.offl", "L Offset", -33.3, 33.3, 0, " %", 0.1),
                              knob ("delay.offr", "R Offset", -33.3, 33.3, 0, " %", 0.1),
                              knob ("delay.feedback", "Feedback", 0, 95, 50, " %", 1.0),
                              choice ("delay.filter", "Filter", { "Off", "On" }, 1),
                              knob ("delay.freq", "Freq", 50, 18000, 1060, " Hz", 1.0),
                              knob ("delay.width", "Width", 0.5, 9.0, 2.51, "", 0.01),
                              choice ("delay.pingpong", "Ping Pong", { "Off", "On" }, 0),
                              knob ("delay.mix", "Dry/Wet", 0, 100, 25, " %", 1.0) } },
        { "autopan", "AUTO PAN", { knob ("autopan.amount", "Amount", 0, 100, 78.6, " %", 0.1),
                                   choice ("autopan.rate", "Rate", { "1/16", "1/8", "1/4", "1/2", "1 bar", "2 bars", "4 bars" }, 2),
                                   knob ("autopan.phase", "Phase", 0, 360, 0, " deg", 1.0),
                                   knob ("autopan.offset", "Offset", 0, 360, 0, " deg", 1.0),
                                   knob ("autopan.shape", "Shape", 0, 100, 36.5, " %", 0.1),
                                   choice ("autopan.wave", "Waveform", { "Sine", "Triangle", "Saw Down", "Random" }, 2),
                                   choice ("autopan.invert", "Invert", { "Off", "On" }, 1) } },
        { "prestutter", "PRE STUTTER", { knob ("prestutter.variance", "Variance", 1, 11, 3, ""),
                                         choice ("prestutter.rate", "Rate", { "1/8", "1/16", "1/32" }, 1),
                                         choice ("prestutter.piece", "Piece Size", { "Auto", "1/32", "1/16", "1/8" }, 0),
                                         knob ("prestutter.build", "Build", 0, 100, 40, " %"),
                                         choice ("prestutter.gap", "Gap Before Word", { "Off", "On" }, 1),
                                         knob ("prestutter.rise", "Pitch Rise", 0, 12, 0, " st") } },
        { "leadin", "LEAD IN", { choice ("leadin.style", "Style", { "Swell", "Roll", "Both" }, 2),
                                 choice ("leadin.length", "Length", { "1/2 bar", "1 bar", "2 bars" }, 1),
                                 knob ("leadin.size", "Reverb Size", 0, 100, 80, " %"),
                                 knob ("leadin.curve", "Rise Curve", 0, 100, 60, " %"),
                                 choice ("leadin.source", "Source Size", { "1/32", "1/16", "1/8", "1/4" }, 1) } },
        { "tapestop", "TAPE STOP", { choice ("tapestop.length", "Length", { "1/2 beat", "1 beat", "2 beats", "1 bar" }, 1),
                                     knob ("tapestop.curve", "Curve", 0, 100, 50, " %") } },
        { "leadout", "LEAD OUT", { choice ("leadout.style", "Style", { "Swell", "Roll", "Both" }, 2),
                                   choice ("leadout.length", "Length", { "1/2 bar", "1 bar", "2 bars" }, 1),
                                   knob ("leadout.size", "Reverb Size", 0, 100, 80, " %"),
                                   knob ("leadout.curve", "Fall Curve", 0, 100, 60, " %"),
                                   choice ("leadout.source", "Source Size", { "1/32", "1/16", "1/8", "1/4" }, 1) } },
        { "tailout", "TAIL OUT", { choice ("tailout.style", "Style", { "Echo", "Reverb", "Both" }, 0),
                                   choice ("tailout.length", "Tail Length", { "1 beat", "1/2 bar", "1 bar", "2 bars", "4 bars" }, 2),
                                   choice ("tailout.time", "Echo Time", { "1/4", "1/8", "Dotted 1/8", "1/4 triplet" }, 2),
                                   knob ("tailout.feedback", "Feedback", 0, 100, 55, " %"),
                                   knob ("tailout.size", "Size", 0, 100, 70, " %"),
                                   knob ("tailout.darken", "Darken", 0, 100, 50, " %"),
                                   choice ("tailout.feed", "Feed", { "Whole vocal", "Last word" }, 1) } },
    };
    return fx;
}


// Global settings that aren't effects: Length (index into lengthChoices) and Key.
inline const std::vector<ParamDef>& globals()
{
    static const std::vector<ParamDef> g = {
        choice ("length", "Length", lengthChoices(), 0),
        knob ("key", "Key", -12, 12, 0, " st"),
        choice ("key.natural", "Natural voice", { "Off", "On" }, 1),
        choice ("ott", "OTT", { "Off", "On" }, 0),
        knob ("ott.depth", "Depth", 0, 100, 100, " %", 1.0),
    };
    return g;
}

// Plain settings: "<id>.on" (0/1), every param key, and the globals.
struct Settings
{
    std::map<std::string, double> v;

    double get (const std::string& k) const
    {
        auto it = v.find (k);
        if (it != v.end()) return it->second;
        for (auto& e : effects())
            for (auto& p : e.params)
                if (p.key == k) return p.def;
        for (auto& p : globals())
            if (p.key == k) return p.def;
        return 0.0;
    }
    int geti (const std::string& k) const { return (int) std::lround (get (k)); }
    bool on (const std::string& id) const { return get (id + ".on") > 0.5; }
    void set (const std::string& k, double x) { v[k] = x; }

    static Settings defaults()
    {
        Settings s;
        for (auto& p : globals()) s.set (p.key, p.def);
        for (auto& e : effects())
        {
            s.set (e.id + ".on", e.id == "trim" ? 1.0 : 0.0);
            for (auto& p : e.params) s.set (p.key, p.def);
        }
        return s;
    }
};
} // namespace vox
