#include "dsp/InputOutput.h"

namespace mm::dsp
{
// ---- Output -----------------------------------------------------------------------------------------
void OutputStage::prepare (const Context& ctx)
{
    (void) ctx;
    reset();
}

void OutputStage::reset()
{
    gain.reset (dbToGain (settings.gainDb));
    for (auto& e : err)
        e.fill (0.0);
}

void OutputStage::process (float* left, float* right, int numSamples) noexcept
{
    gain.setTarget (dbToGain (settings.gainDb), 960);
    if (gain.isRamping() || gain.value() != 1.0)
        for (int i = 0; i < numSamples; ++i)
        {
            const double g = gain.next();
            left[i] = (float) (left[i] * g);
            right[i] = (float) (right[i] * g);
        }

    if (settings.dither == 0)
        return;

    const double levels = settings.bits == 0 ? 32768.0 : 8388608.0;
    const double lsb = 1.0 / levels;
    std::uniform_real_distribution<double> uni (-0.5, 0.5);
    float* io[2] = { left, right };
    for (int ch = 0; ch < 2; ++ch)
    {
        auto& e = err[(size_t) ch];
        float* d = io[ch];
        for (int i = 0; i < numSamples; ++i)
        {
            double x = d[i];
            if (settings.dither == 2)
                x -= 2.0 * e[0] - e[1]; // second-order error feedback, (1 - z^-1)^2 noise shaping
            const double tpdf = (uni (rng) + uni (rng)) * lsb;
            const double q = std::round ((x + tpdf) * levels) / levels;
            if (settings.dither == 2)
            {
                e[1] = e[0];
                e[0] = std::clamp (q - x, -4.0 * lsb, 4.0 * lsb);
            }
            d[i] = (float) std::clamp (q, -1.0, 1.0 - lsb);
        }
    }
}
} // namespace mm::dsp
