#pragma once

#include "dsp/PreClean.h"
#include "ui/Context.h"

#include <vector>

/** D-062 helpers shared by the Pre-Clean editor and the Pre-Clean view of the spectrum (mockup v28). */
namespace mm::ui::preclean
{
inline const juce::Colour subColour = col::blue, mudColour = col::orange, fizzColour { 0xffa98bff }, sideColour { 0xff4fd1e8 };

inline dsp::PreClean::Settings settings (const Context& c)
{
    dsp::PreClean::Settings s;
    s.subFreq = c.param ("pc_sub_freq");
    s.mudFreq = c.param ("pc_mud_freq");
    s.mudCut = -c.param ("pc_mud_cut");
    s.fizzFreq = c.param ("pc_fizz_freq");
    s.fizzCut = -c.param ("pc_fizz_cut");
    s.sideLowCut = c.param ("pc_side_lc") >= 0.5f;
    return s;
}

inline double sampleRate (const Context& c)
{
    const double fs = c.proc.getChain().getSampleRate();
    return fs > 1000.0 ? fs : 48000.0;
}

/** Response (dB) of the Pre-Clean filters at f; side adds the Side Low-Cut. */
inline double response (const Context& c, double f, bool side = false)
{
    return dsp::PreClean::responseDb (settings (c), sampleRate (c), f, side);
}

/** The loudest resonance in [lo, hi]: the frequency where the spectrum stands highest above its
    own average over +-1/3 octave. 0 when there is no spectrum or no peak of at least 1.5 dB. */
inline double resonance (const std::vector<float>& spec, const std::vector<double>& freqs, double lo, double hi)
{
    if (spec.size() != freqs.size() || spec.size() < 8)
        return 0.0;
    double best = 1.5, at = 0.0;
    size_t a = 0, b = 0;
    double sum = 0.0;
    for (size_t i = 0; i < freqs.size(); ++i)
    {
        const double f = freqs[i];
        // sliding window of +-1/3 octave
        while (b < freqs.size() && freqs[b] <= f * 1.26)
            sum += spec[b++];
        while (a < b && freqs[a] < f / 1.26)
            sum -= spec[a++];
        if (f < lo || f > hi || b - a < 3)
            continue;
        const double above = spec[i] - sum / (double) (b - a);
        if (above > best && i > 0 && i + 1 < spec.size() && spec[i] >= spec[i - 1] && spec[i] >= spec[i + 1])
        {
            best = above;
            at = f;
        }
    }
    return at;
}
} // namespace mm::ui::preclean
