// VOX Effects (WOLLER) - the settings table shared by the engine, the UI and recipes.
#pragma once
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

// Chain order. The engine runs the effects in exactly this order.
inline const std::vector<EffectDef>& effects()
{
    static const std::vector<EffectDef> fx = {
        { "trim", "TRIM", { choice ("trim.start", "Start", { "Off", "On" }, 1),
                            choice ("trim.end", "End", { "Off", "On" }, 1),
                            knob ("trim.sens", "Sensitivity", -70, -3, -45, " dB"),
                            knob ("trim.fade", "Fade", 1, 20, 4, " ms") } },
        { "chop", "CHOP", { choice ("chop.div", "Chop", { "1/4", "1/8", "1/16", "1/32" }, 2) } },
        { "shuffle", "SHUFFLE", { knob ("shuffle.amount", "Amount", 0, 100, 100, " %") } },
        { "halfdbl", "HALF/DBL", { choice ("halfdbl.mode", "Speed", { "Half", "Double" }, 0),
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
        { "shatter", "SHATTER", { knob ("shatter.amount", "Amount", 0, 100, 70, " %"),
                                  knob ("shatter.crush", "Crush", 0, 100, 40, " %"),
                                  knob ("shatter.space", "Space", 0, 100, 50, " %"),
                                  knob ("shatter.mix", "Mix", 0, 100, 100, " %") } },
        { "leadin", "LEAD IN", { choice ("leadin.style", "Style", { "Swell", "Roll", "Both" }, 2),
                                 choice ("leadin.length", "Length", { "1/2 bar", "1 bar", "2 bars" }, 1),
                                 knob ("leadin.size", "Reverb Size", 0, 100, 80, " %"),
                                 knob ("leadin.curve", "Rise Curve", 0, 100, 60, " %"),
                                 choice ("leadin.source", "Source Size", { "1/32", "1/16", "1/8", "1/4" }, 1) } },
        { "tapestop", "TAPE STOP", { choice ("tapestop.length", "Length", { "1/2 beat", "1 beat", "2 beats", "1 bar" }, 1),
                                     knob ("tapestop.curve", "Curve", 0, 100, 50, " %") } },
    };
    return fx;
}

inline const std::vector<std::string>& lengthChoices()
{
    static const std::vector<std::string> c = { "Original", "1/2 bar", "1 bar", "2 bars", "4 bars", "8 bars" };
    return c;
}

// Plain settings: "<id>.on" (0/1), every param key, and "length" (index into lengthChoices).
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
        return 0.0;
    }
    int geti (const std::string& k) const { return (int) (get (k) + 0.5); }
    bool on (const std::string& id) const { return get (id + ".on") > 0.5; }
    void set (const std::string& k, double x) { v[k] = x; }

    static Settings defaults()
    {
        Settings s;
        s.set ("length", 0);
        for (auto& e : effects())
        {
            s.set (e.id + ".on", e.id == "trim" ? 1.0 : 0.0);
            for (auto& p : e.params) s.set (p.key, p.def);
        }
        return s;
    }
};
} // namespace vox
