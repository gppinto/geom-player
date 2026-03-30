#pragma once
#include <vector>
#include <map>
#include <string>
#include <cmath>

// ─────────────────────────────────────────────
// Enums
// ─────────────────────────────────────────────
enum class GeomMode  { Polygon, Spiral, Spiral2, Spiral3, Fractal, Circle };
enum class FreqMode  { Single, Sequence };
enum class MouseMode { Deform, Modulate, Excite };
enum class ScaleMode {
    PentatonicMajor, PentatonicMinor, HarmonicMinor, MelodicMinor,
    Major, Minor, Dorian, Phrygian, Lydian, Mixolydian,
    WholeTone, Chromatic, Dodecaphonic, Random
};
enum class BaseMode {
    // Ultrabass
    SubBoom,       // 20 Hz  — infrasound
    SubRumble,     // 28 Hz
    UltraBass1,    // 36 Hz  — original 'deep'
    UltraBass2,    // 40 Hz
    // Bass
    Bass1,         // 55 Hz  — A1
    Bass2,         // 80 Hz
    Bass3,         // 110 Hz — A2, original 'presence'
    Bass4,         // 146 Hz — D3
    // Mid
    Melodic,       // 220 Hz — A3, original 'melodic'
    Presence,      // 330 Hz
    // High
    Bright,        // 440 Hz — A4, original 'loud'
    High,          // 880 Hz
    Random
};

// ─────────────────────────────────────────────
// Shape Point (mirrors JS shape[] array)
// ─────────────────────────────────────────────
struct ShapePoint {
    double x, y;
    double vx=0, vy=0;
    double phase=0;
    double energy=0;
    double originalR=0;
    // for fractal
    double startX=0, startY=0;
    int    depth=0;
    double branchAngle=0;
};

// ─────────────────────────────────────────────
// Scale definitions
// ─────────────────────────────────────────────
inline const std::map<ScaleMode, std::vector<int>> SCALES = {
    {ScaleMode::PentatonicMajor, {0,2,4,7,9}},
    {ScaleMode::PentatonicMinor, {0,3,5,7,10}},
    {ScaleMode::HarmonicMinor,   {0,2,3,5,7,8,11}},
    {ScaleMode::MelodicMinor,    {0,2,3,5,7,9,11}},
    {ScaleMode::Major,           {0,2,4,5,7,9,11}},
    {ScaleMode::Minor,           {0,2,3,5,7,8,10}},
    {ScaleMode::Dorian,          {0,2,3,5,7,9,10}},
    {ScaleMode::Phrygian,        {0,1,3,5,7,8,10}},
    {ScaleMode::Lydian,          {0,2,4,6,7,9,11}},
    {ScaleMode::Mixolydian,      {0,2,4,5,7,9,10}},
    {ScaleMode::WholeTone,       {0,2,4,6,8,10}},
    {ScaleMode::Chromatic,       {0,1,2,3,4,5,6,7,8,9,10,11}},
    {ScaleMode::Dodecaphonic,    {0,1,2,3,4,5,6,7,8,9,10,11}},
};

inline const std::map<BaseMode, double> BASE_NOTES = {
    {BaseMode::SubBoom,    20.0},
    {BaseMode::SubRumble,  28.0},
    {BaseMode::UltraBass1, 36.0},
    {BaseMode::UltraBass2, 40.0},
    {BaseMode::Bass1,      55.0},
    {BaseMode::Bass2,      80.0},
    {BaseMode::Bass3,      110.0},
    {BaseMode::Bass4,      146.0},
    {BaseMode::Melodic,    220.0},
    {BaseMode::Presence,   330.0},
    {BaseMode::Bright,     440.0},
    {BaseMode::High,       880.0},
    {BaseMode::Random,     36.0},
};

inline const std::vector<double> BOWL_RATIOS = {1.0, 1.51, 1.98, 2.44, 3.02, 4.07};

inline std::string scaleName(ScaleMode m) {
    switch(m) {
        case ScaleMode::PentatonicMajor: return "pentatonic_major";
        case ScaleMode::PentatonicMinor: return "pentatonic_minor";
        case ScaleMode::HarmonicMinor:   return "harmonic_minor";
        case ScaleMode::MelodicMinor:    return "melodic_minor";
        case ScaleMode::Major:           return "major";
        case ScaleMode::Minor:           return "minor";
        case ScaleMode::Dorian:          return "dorian";
        case ScaleMode::Phrygian:        return "phrygian";
        case ScaleMode::Lydian:          return "lydian";
        case ScaleMode::Mixolydian:      return "mixolydian";
        case ScaleMode::WholeTone:       return "whole_tone";
        case ScaleMode::Chromatic:       return "chromatic";
        case ScaleMode::Dodecaphonic:    return "dodecaphonic";
        default: return "random";
    }
}

// ─────────────────────────────────────────────
// Quantize frequency to musical scale
// ─────────────────────────────────────────────
inline double quantizeFreq(double freq, double amount,
                           const std::vector<int>& scale, double baseNote) {
    if (scale.empty() || baseNote<=0 || freq<=0) return freq;
    double note = 12.0 * std::log2(freq / baseNote);
    int sz = (int)scale.size();
    int octave = (int)std::floor(note / sz);
    int idx = ((int)std::round(note) % sz + sz) % sz;
    double n = scale[idx] + octave * 12.0;
    double qFreq = baseNote * std::pow(2.0, n / 12.0);
    return freq*(1.0-amount) + qFreq*amount;
}
