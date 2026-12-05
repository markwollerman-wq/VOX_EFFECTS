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
};

struct EffectDef
{
    std::string id;     // "shatter"
    std::string name;   // "SHATTER"
    std::vector<ParamDef> params;
};

inline ParamDef knob (const std::string& k, const std::string& l, double mn, double mx, double d, const std::string& sfx = "")
{
    return { k, l, ParamType::Knob, mn, mx, d, {}, sfx };
}
inline ParamDef choice (const std::string& k, const std::string& l, std::vector<std::string> c, int d)
{
    return { k, l, ParamType::Choice, 0.0, (double) c.size() - 1, (double) d, std::move (c), "" };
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
        { "formant", "FORMANT", { knob ("formant.amount", "Shift", -12, 12, -5, "") } },
        { "harmony", "HARMONY", { choice ("harmony.layers", "Layers", { "Octave up", "Octave down", "Fifth up", "Oct up + down", "Choir (all)" }, 3),
                                  knob ("harmony.mix", "Mix", 0, 100, 50, " %") } },
        { "stutter", "STUTTER", { choice ("stutter.rate", "Rate", { "1/32", "1/64", "1/128" }, 0),
                                  knob ("stutter.amount", "Amount", 0, 100, 30, " %"),
                                  choice ("stutter.ramp", "Ramp", { "Off", "On" }, 1) } },
        { "gate", "GATE", { choice ("gate.pattern", "Pattern", { "8ths", "16ths", "Offbeat 16ths", "Trance A", "Trance B", "Dotted" }, 3),
                            knob ("gate.depth", "Depth", 0, 100, 100, " %") } },
        { "robot", "ROBOT", { knob ("robot.tone", "Tone", 50, 300, 120, " Hz"),
                              knob ("robot.mix", "Mix", 0, 100, 100, " %") } },
        { "telephone", "TELEPHONE", { choice ("telephone.type", "Type", { "Landline", "Cell", "Walkie-talkie", "Old radio" }, 0),
                                      knob ("telephone.drive", "Drive", 0, 100, 40, " %"),
                                      knob ("telephone.noise", "Noise", 0, 100, 25, " %"),
                                      knob ("telephone.mix", "Mix", 0, 100, 100, " %") } },
        { "shatter", "SHATTER", { knob ("shatter.amount", "Amount", 0, 100, 70, " %"),
                                  knob ("shatter.crush", "Crush", 0, 100, 40, " %"),
                                  knob ("shatter.space", "Space", 0, 100, 50, " %"),
                                  knob ("shatter.mix", "Mix", 0, 100, 100, " %") } },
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
