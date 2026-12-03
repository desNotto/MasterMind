#pragma once

#include "dsp/FastFFT.h"
#include "dsp/Filters.h"

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <deque>
#include <memory>
#include <vector>

namespace mm::analysis
{
/** D-056 tonal balance meter: band levels relative to the loudness of the same audio.

    - Each band is the mean-square power of the stereo signal ((L^2 + R^2) / 2) in the band, in dB
      relative to the K-weighted mean-square power (the loudness basis of LUFS, ungated) of the same
      time. Raising one band does not move the others (only through the small change of the loudness),
      unlike a share of the total energy.
    - 20-250 Hz from the decimated low stream (about 1.5 kHz) with a 4096-point Hann FFT: 0.37 Hz bins,
      so a note 1.5 Hz from a band edge counts in its own band (B1 = 61.7 Hz is Bass).
    - 250 Hz-16 kHz from its own Hann FFT with 5.4-5.9 Hz bins at every sample rate (8192 points at 44.1
      and 48 kHz, 16384 at 88.2 and 96 kHz, 32768 at 192 kHz), independent of the spectrum display.
    The live taps, the references and the album passports all use this class, so they compare the same
    numbers. */
class TonalBands
{
public:
    static constexpr int numBands = 6;
    static constexpr double edges[numBands + 1] = { 20.0, 60.0, 150.0, 500.0, 2000.0, 6000.0, 16000.0 };
    static constexpr double lowSplit = 250.0; // below: the low stream, above: the full-rate FFT

    void prepare (double sampleRate, double lowRate);
    void reset();

    /** Every full-rate stereo sample. */
    void push (float left, float right) noexcept;
    /** Every sample of the decimated, anti-aliased low stream (rate `lowRate`). */
    void pushLow (float left, float right) noexcept;

    /** Band level in dB relative to the K-weighted level, since reset / over the last 10 s. -100 when
        there is no signal. */
    std::array<double, numBands> integrated() const;
    std::array<double, numBands> recent() const;
    /** Mean-square K-weighted power since reset (for normalising spectra the same way). */
    double kWeightedPower() const noexcept { return kCount > 0 ? kSum / (double) kCount : 0.0; }

private:
    struct Acc
    {
        std::array<double, numBands> low {}, high {};
        uint64_t lowFrames = 0, highFrames = 0, kCount = 0;
        double k = 0.0;
        void clear() { *this = {}; }
    };
    static std::array<double, numBands> levels (const Acc& a);
    void analyseHigh();
    void analyseLow();

    double fs = 48000.0, lowFs = 1500.0;
    // K-weighting
    std::array<dsp::Biquad, 2> kPre, kRlb;
    double kSum = 0.0;
    uint64_t kCount = 0;
    // full-rate FFT
    int highOrder = 12, highN = 4096, highFill = 0, highPos = 0;
    uint64_t highPushed = 0, lowPushed = 0; // frames count only once the ring is full (no zeros)
    std::unique_ptr<dsp::FastFFT> highFft;
    std::vector<float> highWin, highL, highR, highWork;
    double highNorm = 0.0;
    std::vector<int> highBandOfBin;
    // low FFT
    static constexpr int lowOrder = 12, lowN = 1 << lowOrder;
    int lowFill = 0, lowPos = 0;
    std::unique_ptr<dsp::FastFFT> lowFft;
    std::vector<float> lowWin, lowL, lowR, lowWork;
    double lowNorm = 0.0;
    std::vector<int> lowBandOfBin;
    // accumulators
    Acc total, second;
    std::deque<Acc> lastSeconds;
    int samplesThisSecond = 0;
};
} // namespace mm::analysis
