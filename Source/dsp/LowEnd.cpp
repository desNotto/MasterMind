#include "dsp/LowEnd.h"

#include <algorithm>
#include <cmath>

namespace mm::dsp
{
namespace
{
inline double onePole (double fs, double ms) { return ms <= 0.0 ? 0.0 : std::exp (-1.0 / (0.001 * ms * fs)); }
} // namespace

void LowEnd::prepare (const Context& ctx)
{
    fs = ctx.sampleRate;
    const Coeffs band[] = { Coeffs::highpass (fs, 30.0, 0.71), Coeffs::highpass (fs, 30.0, 0.71),
                            Coeffs::lowpass (fs, 90.0, 0.71), Coeffs::lowpass (fs, 90.0, 0.71) };
    trBand.setSections (band, 4);
    const Coeffs hp[] = { Coeffs::highpass (fs, 55.0, 0.71), Coeffs::highpass (fs, 55.0, 0.71) };
    trHighpass.setSections (hp, 2);
    trEnv.setup (fs, 5.0, 80.0);
    tap.setSize (2, std::max (1, ctx.maxBlock), false, true, false);
    // D-053
    const Coeffs tlp[] = { Coeffs::lowpass (fs, 150.0, 0.71), Coeffs::lowpass (fs, 150.0, 0.71) };
    for (auto& c : tightLp)
        c.setSections (tlp, 2);
    const Coeffs kb[] = { Coeffs::highpass (fs, 35.0, 0.71), Coeffs::lowpass (fs, 120.0, 0.71), Coeffs::lowpass (fs, 120.0, 0.71) };
    kickBand.setSections (kb, 3);
    const Coeffs fl[] = { Coeffs::highpass (fs, 30.0, 0.71), Coeffs::lowpass (fs, 160.0, 0.71), Coeffs::lowpass (fs, 160.0, 0.71) };
    followLp.setSections (fl, 3);
    decimFollow = std::max (1, (int) std::lround (fs / 4000.0));
    decim = std::max (1, (int) std::lround (fs / 2000.0));
    const Coeffs slp[] = { Coeffs::lowpass (fs, 400.0, 0.54), Coeffs::lowpass (fs, 400.0, 1.31) };
    for (auto& c : specLp)
        c.setSections (slp, 2);
    specIn.assign ((size_t) specFifo.getTotalSize(), 0.0f);
    specOut.assign ((size_t) specFifo.getTotalSize(), 0.0f);
    reset();
}

void LowEnd::reset()
{
    monoFreq.reset (settings.monoFreq);
    monoAmount.reset (settings.monoAmount);
    monoSlope = -1;
    updateMono (settings.monoFreq);
    sideSplit.reset();
    midAllpass.reset();
    rotFreq.reset (settings.rotFreq);
    rotAngle.reset (settings.rotAngle);
    updateRotator (settings.rotFreq, settings.rotAngle);
    for (auto& ch : rot)
        for (auto& s : ch)
            s.reset();
    rotWasOn = settings.rotOn;
    for (auto& sp : soloSplit)
        sp.reset();
    tapActive = false;
    trBand.reset();
    trHighpass.reset();
    trEnv.reset();
    trAmount.reset (settings.trAmount);
    trMeter.set (-100.0f);
    // D-053
    toneLow.reset();
    shownTone = -2.0f;
    for (auto& c : tightLp)
        c.reset();
    tightFast = tightSlow = 0.0;
    tightGain = 1.0;
    tightAmt.reset (settings.tightOn ? settings.tightAmount : 0.0f);
    liftShelf.reset();
    liftBand.reset();
    liftEnv = 0.0;
    liftAvgDb = -200.0;
    liftNow = 0.0;
    liftShown = liftFreqShown = -1.0;
    kickBand.reset();
    kickFast = kickSlow = subPhase = subEnv = 0.0;
    subFreq = subFreqTarget = settings.subTune;
    refractory = 0;
    kickArmed = true;
    sinceOnset = 1 << 20;
    followLp.reset();
    pitchBuf.fill (0.0f);
    pitchPos = pitchHop = decimCount = 0;
    followFreq = followAmp = followConf = followEnv = 0.0;
    for (auto& c : specLp)
        c.reset();
    specCount = 0;
}

void LowEnd::updateMono (double f) noexcept
{
    static constexpr int orders[] = { 2, 4, 8 };
    monoSlope = std::clamp (settings.monoSlope, 0, 2);
    sideSplit.setup (orders[monoSlope], fs, f);
    sideSplit.makeAllpass (midAllpass);
    for (auto& sp : soloSplit)
        sp.setup (orders[monoSlope], fs, f);
}

void LowEnd::updateRotator (double f, double angleDeg) noexcept
{
    // First-order allpass H = (a + z^-1) / (1 + a z^-1) with phase -phi at f, solved for a directly so
    // that a goes continuously to 1 (identity) as the angle goes to 0 (no clamping, no clicks).
    const double phi = std::clamp (angleDeg, 0.0, 360.0) * pi / 180.0 / rotStages;
    const double w = 2.0 * pi * std::clamp (f, 10.0, fs * 0.45) / fs;
    const double r = std::tan (phi * 0.5) / std::tan (w * 0.5);
    const double a = (1.0 - r) / (1.0 + r);
    for (auto& ch : rot)
        for (auto& s : ch)
            s.setCoeff (a);
}

void LowEnd::runPitch() noexcept
{
    // YIN (de Cheveigne and Kawahara 2002) on the newest pitchWin samples of the decimated low band
    const double fsd = fs / decimFollow;
    const int minTau = std::max (2, (int) (fsd / 160.0));
    const int maxTau = std::min ((int) yinDiff.size() - 1, (int) (fsd / 35.0));
    const int n = pitchWin - maxTau;
    if (n < 32)
        return;
    std::array<float, pitchWin> x {};
    for (int i = 0; i < pitchWin; ++i)
        x[(size_t) i] = pitchBuf[(size_t) ((pitchPos - pitchWin + i + pitchRing) % pitchRing)];
    double energy = 0.0;
    for (int i = 0; i < pitchWin; ++i)
        energy += (double) x[(size_t) i] * x[(size_t) i];
    if (energy < 1.0e-6)
    {
        followConf = 0.0;
        return;
    }
    double running = 0.0;
    yinDiff[0] = 1.0f;
    for (int tau = 1; tau <= maxTau; ++tau)
    {
        double d = 0.0;
        for (int j = 0; j < n; ++j)
        {
            const double v = (double) x[(size_t) j] - x[(size_t) (j + tau)];
            d += v * v;
        }
        running += d;
        yinDiff[(size_t) tau] = running > 0.0 ? (float) (d * tau / running) : 1.0f;
    }
    int best = -1;
    for (int tau = minTau; tau < maxTau; ++tau)
        if (yinDiff[(size_t) tau] < 0.2f && yinDiff[(size_t) tau] <= yinDiff[(size_t) tau + 1])
        {
            best = tau;
            break;
        }
    if (best < 0)
    {
        followConf = 0.0;
        return;
    }
    // parabolic interpolation of the minimum
    const double a = yinDiff[(size_t) best - 1], b = yinDiff[(size_t) best], c = yinDiff[(size_t) best + 1];
    const double den = a - 2.0 * b + c;
    const double shift = std::abs (den) > 1.0e-9 ? std::clamp (0.5 * (a - c) / den, -0.5, 0.5) : 0.0;
    followFreq = fsd / (best + shift);
    followConf = std::clamp (1.0 - b, 0.0, 1.0);
}

void LowEnd::process (float* left, float* right, int numSamples) noexcept
{
    const int ramp = (int) (0.05 * fs);
    monoFreq.setTarget (settings.monoFreq, ramp);
    monoAmount.setTarget (settings.monoOn ? settings.monoAmount : 0.0, ramp);
    rotFreq.setTarget (settings.rotFreq, ramp);
    rotAngle.setTarget (settings.rotAngle, ramp / controlBlock + 1);
    trAmount.setTarget (settings.trOn ? settings.trAmount : 0.0, ramp);
    tightAmt.setTarget (settings.tightOn ? settings.tightAmount : 0.0f, ramp);
    if (settings.monoSlope != monoSlope)
        updateMono (monoFreq.value());
    if (settings.rotOn && ! rotWasOn)
        for (auto& ch : rot)
            for (auto& s : ch)
                s.reset();
    rotWasOn = settings.rotOn;

    // harmonics tone tilt (D-053): below 0 a low shelf (darker), above 0 a high shelf (brighter), 300 Hz
    if (settings.harmTone != shownTone)
    {
        const double t = std::clamp ((double) settings.harmTone, -1.0, 1.0);
        toneLow.setCoeffs (t >= 0.0 ? Coeffs::highShelf (fs, 300.0, 0.71, 6.0 * t) : Coeffs::lowShelf (fs, 300.0, 0.71, -6.0 * t));
        shownTone = settings.harmTone;
    }
    const float liftWant = settings.liftOn ? settings.liftDb : 0.0f;
    const bool liftActive = liftWant > 0.001f || liftNow > 0.0;
    if (liftActive && settings.liftFreq != liftFreqShown)
    {
        const Coeffs lb[] = { Coeffs::highpass (fs, 40.0, 0.71), Coeffs::lowpass (fs, settings.liftFreq, 0.71) };
        liftBand.setSections (lb, 2);
        liftShown = -1.0; // redesign the shelf at the new frequency
    }

    const bool tapFits = numSamples <= tap.getNumSamples();
    const bool delta = settings.delta && tapFits;
    const int part = tapFits ? std::clamp (settings.soloPart, 0, 5) : 0;
    const bool wantTap = (part > 0 || settings.monoSolo || delta) && tapFits;
    if (wantTap && ! tapActive)
        for (auto& sp : soloSplit)
            sp.reset();
    const bool subActive = settings.subOn && settings.subAmount > 0.0f;
    const bool tightActive = (settings.tightOn && settings.tightAmount > 0.0f) || tightAmt.isRamping() || tightAmt.value() > 0.0;
    const double subAmt = std::clamp ((double) settings.subAmount, 0.0, 1.0);
    const double decayCoef = onePole (fs, std::max (20.0, subDecayMs()));
    const double kFastAtt = onePole (fs, 0.5), kFastRel = onePole (fs, 20.0), kSlow = onePole (fs, 250.0);
    const double kickGlide = onePole (fs, 25.0), followGlide = onePole (fs, 8.0);
    const double followAtt = onePole (fs, 10.0), followRel = onePole (fs, 60.0);
    const double fEnvAtt = onePole (fs, 5.0), fEnvRel = onePole (fs, 80.0);
    const double speed = std::clamp ((double) settings.tightSpeed, 0.0, 1.0);
    const double tAtt = onePole (fs, 20.0 - 16.0 * speed), tRel = onePole (fs, 150.0 - 110.0 * speed);
    const double tSlowAtt = onePole (fs, 300.0), tSlowRel = onePole (fs, 1000.0);
    const double lEnvAtt = onePole (fs, 10.0), lEnvRel = onePole (fs, 120.0);
    const double lAvgUp = onePole (fs / controlBlock, 300.0), lAvgDown = onePole (fs / controlBlock, 2000.0);
    const double lGain = onePole (fs / controlBlock, 50.0);
    const int attackSamples = std::max (1, (int) (0.003 * fs));
    const int kickHold = (int) (0.06 * fs), kickWindow = (int) (0.12 * fs), kickSkip = (int) (0.035 * fs);

    double harmPeak = 0.0, lowPeak = 0.0, subPeak = 0.0, inPeak = 0.0, outPeak = 0.0, tightMin = 0.0;
    bool fired = false;
    for (int start = 0; start < numSamples; start += controlBlock)
    {
        const int end = std::min (numSamples, start + controlBlock);
        if (monoFreq.isRamping())
            updateMono (monoFreq.next());
        const bool rotRamping = rotFreq.isRamping() || rotAngle.isRamping();
        const double rf = rotFreq.next(), ra = rotAngle.next();
        if (rotRamping && settings.rotOn)
            updateRotator (rf, ra);
        // Bass Lift (D-053): less lift while the bass is above its own average level (rises in 0.3 s,
        // falls in 2 s), down to 35 % of the lift
        if (liftActive)
        {
            const double envDb = gainToDb (liftEnv + 1.0e-9);
            if (envDb < -60.0)
                liftAvgDb = envDb; // silence: no reference yet
            else
                liftAvgDb = envDb + (envDb > liftAvgDb ? lAvgUp : lAvgDown) * (liftAvgDb - envDb);
            const double over = std::max (0.0, envDb - liftAvgDb);
            const double want = liftWant * std::clamp (1.0 - over / 9.0, 0.35, 1.0);
            liftNow = want + lGain * (liftNow - want);
            if (liftWant <= 0.001f && liftNow < 0.01)
                liftNow = 0.0;
            if (std::abs (liftNow - liftShown) > 0.01 || settings.liftFreq != liftFreqShown)
            {
                liftShelf.setCoeffs (Coeffs::lowShelf (fs, settings.liftFreq, 0.71, liftNow));
                liftShown = liftNow;
                liftFreqShown = settings.liftFreq;
            }
        }

        for (int i = start; i < end; ++i)
        {
            const float inL = left[i], inR = right[i];
            inPeak = std::max (inPeak, (double) std::max (std::abs (inL), std::abs (inR)));
            double m = 0.5 * (left[i] + right[i]);
            double s = 0.5 * (left[i] - right[i]);
            const double midIn = m;
            double partM = 0.0, partS = 0.0; // D-064: the soloed section

            // Mono maker
            const double amount = monoAmount.next();
            double sl, sh;
            sideSplit.process (s, sl, sh);
            m = midAllpass.process (m);
            s = sh + (1.0 - amount) * sl;

            // Phase rotator (full band allpass on mid and side)
            if (settings.rotOn)
                for (int k = 0; k < rotStages; ++k)
                {
                    m = rot[0][(size_t) k].process (m);
                    s = rot[1][(size_t) k].process (s);
                }
            const double refM = m, refS = s; // the Delta reference: Tighten, Lift, Harmonics and Sub follow

            // Tighten (D-053): peaks of the low band (below 150 Hz) above their own slow level, 4:1, linked
            const double ta = tightAmt.next();
            if (tightActive)
            {
                const double lm = tightLp[0].process (m), ls = tightLp[1].process (s);
                const double a = std::abs (lm) + 0.5 * std::abs (ls);
                tightFast = a > tightFast ? a + tAtt * (tightFast - a) : a + tRel * (tightFast - a);
                tightSlow = tightFast > tightSlow ? tightFast + tSlowAtt * (tightSlow - tightFast)
                                                  : tightFast + tSlowRel * (tightSlow - tightFast);
                double grDb = 0.0;
                if (ta > 0.0 && tightSlow > 1.0e-5)
                {
                    const double overDb = 20.0 * std::log10 (std::max (1.0e-9, tightFast) / tightSlow) - 2.0;
                    if (overDb > 0.0)
                        grDb = std::max (-12.0, -overDb * 0.75 * ta);
                }
                tightGain = dbToGain (grDb);
                tightMin = std::min (tightMin, grDb);
                m += lm * (tightGain - 1.0);
                s += ls * (tightGain - 1.0);
                if (part == 4)
                {
                    partM = lm * (1.0 - tightGain);
                    partS = ls * (1.0 - tightGain);
                }
            }

            // Bass Lift
            if (liftActive)
            {
                const double b = std::abs (liftBand.process (m));
                liftEnv = b > liftEnv ? b + lEnvAtt * (liftEnv - b) : b + lEnvRel * (liftEnv - b);
                const double before = m;
                m = liftShelf.process (m);
                if (part == 2)
                    partM = m - before;
            }

            // Harmonics (the Low-End Translator with the D-053 characters): harmonics of the 30-90 Hz band
            // by Chebyshev polynomials of the envelope-normalised band (finite order: no aliasing)
            const double tra = trAmount.next();
            if (tra > 0.0)
            {
                const double x = trBand.process (m);
                const double env = trEnv.process (std::abs (x)) + 1.0e-6;
                const double u = std::clamp (x / env, -1.0, 1.0);
                const double h2 = (2.0 * u * u - 1.0) * env;
                const double h3 = (4.0 * u * u * u - 3.0 * u) * env;
                double harm;
                switch (settings.harmChar)
                {
                    case 1: // Warm: even harmonics and a little 3rd
                    {
                        const double u2 = u * u;
                        const double h4 = (8.0 * u2 * u2 - 8.0 * u2 + 1.0) * env;
                        harm = 0.65 * h2 + 0.25 * h4 + 0.10 * h3;
                        break;
                    }
                    case 2: // Growl: odd harmonics up to the 7th
                    {
                        const double u2 = u * u, u3 = u2 * u, u5 = u3 * u2, u7 = u5 * u2;
                        const double h5 = (16.0 * u5 - 20.0 * u3 + 5.0 * u) * env;
                        const double h7 = (64.0 * u7 - 112.0 * u5 + 56.0 * u3 - 7.0 * u) * env;
                        harm = 0.45 * h3 + 0.30 * h5 + 0.15 * h7 + 0.10 * h2;
                        break;
                    }
                    case 3: // Tape: 2nd and 3rd with a soft 5th
                    {
                        const double u2 = u * u, u3 = u2 * u, u5 = u3 * u2;
                        const double h5 = (16.0 * u5 - 20.0 * u3 + 5.0 * u) * env;
                        harm = 0.40 * h2 + 0.45 * h3 + 0.15 * h5;
                        break;
                    }
                    default: // Clean: 2nd and 3rd by the 2nd/3rd knob (the D-022 Translator)
                        harm = (1.0 - settings.trMix) * h2 + settings.trMix * h3;
                        break;
                }
                if (settings.harmTone != 0.0f)
                    harm = toneLow.process (harm);
                // less harmonic content on loud passages (env around -12 dBFS and above)
                const double levelScale = 1.0 / (1.0 + env * 4.0);
                const double out = trHighpass.process (harm) * tra * 0.8 * levelScale;
                m += out;
                if (part == 3)
                    partM = out;
                harmPeak = std::max (harmPeak, std::abs (out));
                lowPeak = std::max (lowPeak, std::abs (x));
            }

            // Sub Synth (D-053): a clean sine in the mid; the detectors run whenever it is on (Auto tune
            // needs the kick frequency also at Amount 0)
            if (settings.subOn || subEnv > 1.0e-5)
            {
                if (settings.subMode == 0)
                {
                    // Kick: an onset of the 35-120 Hz band (the fast level 8 dB over the 250 ms average); the
                    // detector re-arms when the level falls back near the average
                    const double kb = kickBand.process (midIn);
                    const double a = std::abs (kb);
                    kickFast = a > kickFast ? a + kFastAtt * (kickFast - a) : a + kFastRel * (kickFast - a);
                    kickSlow = a + kSlow * (kickSlow - a);
                    if (refractory > 0)
                        --refractory;
                    if (! kickArmed && kickFast < 1.5 * kickSlow)
                        kickArmed = true;
                    if (settings.subOn && kickArmed && refractory == 0 && kickFast > 2.5 * kickSlow && kickFast > 0.01)
                    {
                        kickArmed = false;
                        refractory = kickHold;
                        if (subEnv < 0.01)
                            subPhase = 0.0;
                        subFreq = settings.subTune * 1.5; // the punch: glides down to the tune
                        sinceOnset = 0;
                        zcCount = 0;
                        zcFirst = zcLast = -1;
                        fired = true;
                    }
                    // the kick fundamental from 35 to 120 ms after the onset (zero crossings)
                    if (sinceOnset < kickWindow)
                    {
                        if (sinceOnset > kickSkip && prevKick <= 0.0 && kb > 0.0)
                        {
                            if (zcFirst < 0)
                                zcFirst = sinceOnset;
                            zcLast = sinceOnset;
                            ++zcCount;
                        }
                        if (++sinceOnset == kickWindow && zcCount >= 2 && zcLast > zcFirst)
                        {
                            const double hz = fs * (zcCount - 1) / (double) (zcLast - zcFirst);
                            if (hz >= 30.0 && hz <= 120.0)
                            {
                                kickHzHistory[(size_t) (kickHzCount++ % (int) kickHzHistory.size())] = (float) hz;
                                const int nh = std::min (kickHzCount, (int) kickHzHistory.size());
                                auto sorted = kickHzHistory;
                                std::sort (sorted.begin(), sorted.begin() + nh);
                                kickHzMedian = sorted[(size_t) (nh / 2)];
                            }
                        }
                    }
                    prevKick = kb;
                    subFreqTarget = settings.subTune;
                    subFreq = subFreqTarget + kickGlide * (subFreq - subFreqTarget);
                    // envelope: a 3 ms attack to the kick level (the loudest in the first 35 ms), then the decay
                    if (sinceOnset <= kickSkip)
                    {
                        kickHoldLevel = sinceOnset <= 1 ? kickFast : std::max (kickHoldLevel, kickFast);
                        const double peak = std::min (0.6, 1.4 * kickHoldLevel);
                        subEnv = std::max (subEnv * decayCoef, peak * std::min (1.0, sinceOnset / (double) attackSamples));
                    }
                    else
                        subEnv *= decayCoef;
                }
                else
                {
                    // Follow: the pitch of the bass, faded out where the pitch is not sure
                    const double fl = followLp.process (midIn);
                    const double a = std::abs (fl);
                    followEnv = a > followEnv ? a + fEnvAtt * (followEnv - a) : a + fEnvRel * (followEnv - a);
                    if (++decimCount >= decimFollow)
                    {
                        decimCount = 0;
                        pitchBuf[(size_t) pitchPos] = (float) fl;
                        pitchPos = (pitchPos + 1) % pitchRing;
                        if (++pitchHop >= 80) // every 20 ms
                        {
                            pitchHop = 0;
                            runPitch();
                        }
                    }
                    const double gate = std::clamp ((followConf - 0.75) / 0.15, 0.0, 1.0);
                    const double wantAmp = subActive && followFreq > 0.0 ? std::min (0.6, 1.2 * followEnv) * gate : 0.0;
                    followAmp = wantAmp > followAmp ? wantAmp + followAtt * (followAmp - wantAmp)
                                                    : wantAmp + followRel * (followAmp - wantAmp);
                    double f = followFreq * (settings.subOctave ? 0.5 : 1.0);
                    while (f > 100.0)
                        f *= 0.5;
                    while (f > 0.0 && f < 25.0)
                        f *= 2.0;
                    if (f > 0.0)
                        subFreqTarget = f;
                    subFreq = subFreqTarget + followGlide * (subFreq - subFreqTarget);
                    subEnv = followAmp;
                }
                subPhase += 2.0 * pi * subFreq / fs;
                if (subPhase > 2.0 * pi)
                    subPhase -= 2.0 * pi;
                const double sub = std::sin (subPhase) * subEnv * subAmt;
                const double limited = 0.6 * std::tanh (sub / 0.6); // never above -4.4 dBFS
                m += limited;
                if (part == 1)
                    partM = limited;
                subPeak = std::max (subPeak, std::abs (limited));
            }

            left[i] = (float) (m + s);
            right[i] = (float) (m - s);
            outPeak = std::max (outPeak, (double) std::max (std::abs (left[i]), std::abs (right[i])));

            // the low band of the mid in and out for the meters and the editor spectrum
            const double li = specLp[0].process (midIn), lo = specLp[1].process (m);
            addedIn += li * li;
            addedOut += lo * lo;
            if (++specCount >= decim)
            {
                specCount = 0;
                if (specFifo.getFreeSpace() > 0)
                {
                    const auto w = specFifo.write (1);
                    const int at = w.blockSize1 > 0 ? w.startIndex1 : w.startIndex2;
                    specIn[(size_t) at] = (float) li;
                    specOut[(size_t) at] = (float) lo;
                }
            }

            if (wantTap)
            {
                if (part == 5)
                {
                    // the low band (below the Mono frequency) after the mono maker and the rotator
                    double lo2, hi2;
                    soloSplit[0].process (refM + refS, lo2, hi2);
                    tap.setSample (0, i, (float) lo2);
                    soloSplit[1].process (refM - refS, lo2, hi2);
                    tap.setSample (1, i, (float) lo2);
                }
                else if (part > 0)
                {
                    tap.setSample (0, i, (float) (partM + partS));
                    tap.setSample (1, i, (float) (partM - partS));
                }
                else if (delta && ! settings.monoSolo)
                {
                    // what Tighten, Lift, Harmonics and Sub add or take away
                    const double dm = m - refM, ds = s - refS;
                    tap.setSample (0, i, (float) (dm + ds));
                    tap.setSample (1, i, (float) (dm - ds));
                }
                else
                {
                    double lo2, hi2;
                    soloSplit[0].process (left[i], lo2, hi2);
                    tap.setSample (0, i, (float) lo2);
                    soloSplit[1].process (right[i], lo2, hi2);
                    tap.setSample (1, i, (float) lo2);
                }
            }
        }
    }
    tapActive = wantTap;
    trMeter.set (lowPeak > 0.0 ? (float) gainToDb (harmPeak / lowPeak) : -100.0f);
    subMeter.set (subPeak > 0.0 ? (float) gainToDb (subPeak) : -100.0f);
    liftMeter.set ((float) liftNow);
    tightMeter.set ((float) tightMin);
    if (addedIn > 1.0e-10 * numSamples)
        addedMeter.set ((float) (10.0 * std::log10 ((addedOut + 1.0e-12) / addedIn)));
    else
        addedMeter.set (0.0f);
    addedIn = addedOut = 0.0;
    growthMeter.set (inPeak > 1.0e-4 ? (float) gainToDb (outPeak / inPeak) : 0.0f);
    kickHzMeter.set (kickHzMedian);
    followHzMeter.set (followConf > 0.75 ? (float) followFreq : 0.0f);
    followConfMeter.set ((float) followConf);
    bpmMeter.set (settings.bpm);
    if (fired)
        kickFlag.store (true, std::memory_order_relaxed);
}

LowEnd::Readout LowEnd::readout() const noexcept
{
    Readout r;
    r.subDb = subMeter.get();
    r.liftNowDb = liftMeter.get();
    r.tightGrDb = tightMeter.get();
    r.addedDb = addedMeter.get();
    r.peakGrowthDb = growthMeter.get();
    r.kickHz = kickHzMeter.get();
    r.followHz = followHzMeter.get();
    r.followConf = followConfMeter.get();
    r.bpm = bpmMeter.get();
    r.kickFired = kickFlag.exchange (false, std::memory_order_relaxed);
    return r;
}

int LowEnd::readSpectrumInput (float* in, float* out, int maxSamples) const noexcept
{
    const int n = std::min (maxSamples, specFifo.getNumReady());
    const auto r = specFifo.read (n);
    int k = 0;
    for (int j = 0; j < r.blockSize1; ++j, ++k)
    {
        in[k] = specIn[(size_t) (r.startIndex1 + j)];
        out[k] = specOut[(size_t) (r.startIndex1 + j)];
    }
    for (int j = 0; j < r.blockSize2; ++j, ++k)
    {
        in[k] = specIn[(size_t) (r.startIndex2 + j)];
        out[k] = specOut[(size_t) (r.startIndex2 + j)];
    }
    return k;
}
} // namespace mm::dsp
