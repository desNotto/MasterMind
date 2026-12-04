#pragma once

#include "dsp/Module.h"

#include <array>
#include <random>

namespace mm::dsp
{
/** 4.10 Output gain and dither (dither is the last step of the processing chain). */
class OutputStage final : public Module
{
public:
    struct Settings
    {
        float gainDb = 0.0f;
        int dither = 0; // 0 off, 1 TPDF, 2 noise-shaped
        int bits = 1;   // 0: 16, 1: 24
    } settings;

    void prepare (const Context& ctx) override;
    void reset() override;
    void process (float* left, float* right, int numSamples) noexcept override;

private:
    Ramp gain;
    std::minstd_rand rng { 12345 };
    std::array<std::array<double, 2>, 2> err {};
};
} // namespace mm::dsp
