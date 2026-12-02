#include "automatch/MatchEngine.h"

#include "analysis/TapAnalyzer.h"
#include "dsp/MasterChain.h"
#include "reference/TrackAnalysis.h"
#include "state/Parameters.h"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <thread>

namespace mm::automatch
{
namespace
{
/** D-051: the Pultec knobs the match moves: Low Boost and Atten at 60 Hz (Sub and Bass), High Boost
    at 10 kHz (Bandwidth 5) and High Atten at 20 kHz (Presence and Air). The dB of each knob position,
    measured from the model ("Pultec EQ: dB per knob position" in the tests). */
constexpr double pqLoBoostTab[11] = { 0.0, 0.0, 0.4, 1.3, 3.1, 5.4, 7.9, 10.4, 12.6, 14.5, 15.9 };
constexpr double pqLoAttenTab[11] = { 0.0, 0.0, 0.4, 1.3, 3.1, 5.6, 8.6, 11.6, 14.6, 17.3, 19.9 };
constexpr double pqHiBoostTab[11] = { 0.0, 0.3, 0.9, 1.6, 2.5, 3.5, 4.7, 6.2, 7.9, 10.1, 13.1 };
constexpr double pqHiAttenTab[11] = { 0.0, 0.4, 1.3, 2.3, 3.5, 4.9, 6.6, 8.7, 11.5, 15.3, 18.7 };

/** The knob position (0..maxStep) whose dB is nearest to `db` (>= 0). */
float pqStep (const double (&tab)[11], double db, int maxStep)
{
    int best = 0;
    for (int k = 1; k <= std::min (10, maxStep); ++k)
        if (std::abs (tab[k] - db) < std::abs (tab[best] - db))
            best = k;
    return (float) best;
}
double pqDb (const double (&tab)[11], float step) { return tab[std::clamp ((int) std::lround (step), 0, 10)]; }
constexpr int dimEq0 = 0, dimMb0 = 4, dimBus = dimMb0 + params::mbBands, dimInfl = dimBus + 1, dimDrive = dimInfl + 1, dimMidW = dimDrive + 1,
              dimHighW = dimMidW + 1, dimTrans = dimHighW + 1, dimSatLow = dimTrans + 1;
constexpr float maxLowBoostDb = 3.0f; // Sub and Bass: at most +3 dB by EQ, the rest by harmonics (D-041)

double sq (double v) { return v * v; }

/** Tonal deviation per band with the median removed. The tonal balance is a share of the total, so
    one band that misses energy makes all others look too loud; without the common part the missing
    band stays the only one to correct (D-041). */
std::array<double, 6> tonalDeviation (const std::array<double, 6>& ours, const std::array<double, 6>& target)
{
    std::array<double, 6> d {}, sorted {};
    for (size_t b = 0; b < 6; ++b)
        d[b] = sorted[b] = ours[b] - target[b];
    std::sort (sorted.begin(), sorted.end());
    const double median = 0.5 * (sorted[2] + sorted[3]);
    for (auto& v : d)
        v -= median;
    return d;
}

/** The six tonal crest factors folded onto the four Multiband bands (D-048: 20-120, 120-650,
    650-5500 Hz and above; the tonal edges are 60, 150, 500, 2000, 6000 Hz). */
std::array<double, params::mbBands> crestMb (const std::array<double, 6>& c) { return { 0.5 * (c[0] + c[1]), c[2], 0.5 * (c[3] + c[4]), c[5] }; }
/** D-050: distance of the fine spectrum in 1/3-octave bands from 31.5 Hz to 16 kHz (close to the
    bands of the ear), outside the corridor of the reference set only (a dead band), weighted so that
    the sum is comparable with six tonal bands. */
double spectrumDistance (const Features& f, const Target& t)
{
    const auto& fr = reference::spectrumFreqs();
    if (t.spectrum.size() != fr.size() || f.spectrum.size() != fr.size())
        return 0.0;
    const bool corridor = t.low.size() == fr.size() && t.high.size() == fr.size();
    double c = 0.0;
    int groups = 0;
    for (double lo = 28.0; lo < 16000.0; lo *= std::pow (2.0, 1.0 / 3.0))
    {
        const double hi = lo * std::pow (2.0, 1.0 / 3.0);
        double ours = 0.0, ref = 0.0, l = 0.0, h = 0.0;
        int n = 0;
        for (size_t i = 0; i < fr.size(); ++i)
            if (fr[i] >= lo && fr[i] < hi)
            {
                ours += f.spectrum[i];
                ref += t.spectrum[i];
                l += corridor ? t.low[i] : t.spectrum[i] - 1.5f;
                h += corridor ? t.high[i] : t.spectrum[i] + 1.5f;
                ++n;
            }
        if (n == 0)
            continue;
        ours /= n, ref /= n, l /= n, h /= n;
        // at least +-1 dB of dead band, also with one reference
        const double up = std::max (h, ref + 1.0), down = std::min (l, ref - 1.0);
        const double out = ours > up ? ours - up : (ours < down ? ours - down : 0.0);
        c += sq (out / 1.0);
        ++groups;
    }
    return groups > 0 ? 6.0 * c / groups : 0.0;
}
} // namespace

const std::vector<Dim>& dims()
{
    static const std::vector<Dim> d = [] {
        std::vector<Dim> v;
        // the Pultec (D-051): low boost up to about +3 dB (the rest comes from harmonics), the cuts
        // and the high boost up to about 5 dB
        v.push_back ({ "pq_lo_boost", 0.0f, 4.0f, 0.0f }); // up to about +3 dB
        v.push_back ({ "pq_lo_atten", 0.0f, 5.0f, 0.0f }); // up to about -5.6 dB
        v.push_back ({ "pq_hi_boost", 0.0f, 5.0f, 0.0f }); // up to about +3.5 dB
        v.push_back ({ "pq_hi_atten", 0.0f, 5.0f, 0.0f }); // up to about -4.9 dB
        for (int b = 1; b <= params::mbBands; ++b)
            v.push_back ({ params::mb (b, "thr"), -40.0f, 0.0f, 0.0f });
        v.push_back ({ "bus_thr", -30.0f, 0.0f, 0.0f });
        v.push_back ({ "infl_effect", 0.0f, 60.0f, 0.0f });
        v.push_back ({ "lim_drive", 0.0f, 24.0f, 0.0f });
        v.push_back ({ "st_mid_width", 60.0f, 150.0f, 100.0f });
        v.push_back ({ "st_high_width", 60.0f, 160.0f, 100.0f });
        // a missing low end comes from harmonics rather than energy: Translator and the low band of Saturation
        v.push_back ({ "lem_tr_amount", 0.0f, 60.0f, 0.0f });
        v.push_back ({ params::sat (2, "drive"), 0.0f, 8.0f, 2.0f }); // Bass band (D-047)
        return v;
    }();
    return d;
}

std::vector<double> toUnit (const ParamMap& p)
{
    const auto& d = dims();
    std::vector<double> x (d.size());
    for (size_t i = 0; i < d.size(); ++i)
    {
        const auto it = p.find (d[i].id);
        const float v = it != p.end() ? it->second : d[i].neutral;
        x[i] = std::clamp ((double) (v - d[i].lo) / (double) (d[i].hi - d[i].lo), 0.0, 1.0);
    }
    return x;
}

void fromUnit (const std::vector<double>& x, ParamMap& p)
{
    const auto& d = dims();
    for (size_t i = 0; i < d.size() && i < x.size(); ++i)
    {
        float v = d[i].lo + (float) std::clamp (x[i], 0.0, 1.0) * (d[i].hi - d[i].lo);
        // the knob steps of the plugin: whole Pultec steps, whole percent, otherwise 0.1 dB
        const bool whole = i < (size_t) dimMb0 || i == (size_t) dimInfl || i == (size_t) dimMidW || i == (size_t) dimHighW || i == (size_t) dimTrans;
        v = whole ? std::round (v) : std::round (v * 10.0f) / 10.0f;
        p[d[i].id] = v;
    }
}

double cost (const Features& f, const Target& t, const std::vector<double>& x, const std::vector<double>& prior, double priorWeight)
{
    double c = 0.0;
    const auto dev = tonalDeviation (f.tonal, t.tonal);
    for (size_t b = 0; b < 6; ++b)
        c += sq (dev[b] / std::max (0.75, t.corridor[b]));
    c += 1.5 * sq ((f.lufs - t.lufs) / 0.5);
    if (t.hasCrest)
        for (size_t b = 0; b < 6; ++b)
            c += 0.4 * sq ((f.crest[b] - t.crest[b]) / 1.5);
    if (t.hasWidth)
        for (size_t b = 1; b <= 3; ++b)
            if (t.width[b] > 1.0)
                c += 0.5 * sq ((f.width[b] - t.width[b]) / std::max (8.0, 0.15 * t.width[b]));
    if (f.truePeak > t.ceiling + 0.05)
        c += 2.0 * sq ((f.truePeak - t.ceiling) / 0.1);
    if (t.hasHarshness)
        c += 0.3 * sq (std::max (0.0, f.harshness - t.harshness - 1.0));
    // a low boost costs more than a cut: it makes the low end boom (D-041)
    if (! x.empty())
    {
        const auto& d = dims()[(size_t) dimEq0];
        const double g = pqDb (pqLoBoostTab, (float) (d.lo + x[0] * (d.hi - d.lo)));
        c += sq (g / 2.0);
    }
    // boom: Sub and Bass more sustained (lower crest factor) than the reference
    if (t.hasCrest)
        for (size_t b = 0; b < 2; ++b)
            c += sq (std::max (0.0, t.crest[b] - f.crest[b] - 0.5));
    // pumping: the limiter gain reduction moving with the bass
    c += 0.8 * sq (std::max (0.0, f.grStd - 1.0) / 0.5);
    // D-050: heavy limiting and clipping distort the bass and the attacks
    c += 0.3 * sq (std::max (0.0, f.grMean - 4.0) / 2.0);
    c += 0.2 * sq (std::max (0.0, f.clipDb - 2.0) / 2.0);
    c += spectrumDistance (f, t);
    for (size_t i = 0; i < x.size() && i < prior.size(); ++i)
        c += priorWeight * sq ((x[i] - prior[i]) / 0.5);
    return c;
}

ParamMap fixedSetup (const ParamMap& current, double inputLufs)
{
    ParamMap p;
    // D-052: the Input module (trim, polarity, subsonic filter) stays as the user set it
    juce::ignoreUnused (inputLufs);
    // the Pultec (D-051): the frequencies the match works with; the four knobs are search knobs
    for (auto [id, v] : { std::pair { "eq_on", 1.0f }, { "pq_lo_freq", 2.0f }, { "pq_hi_freq", 4.0f }, { "pq_hi_bw", 5.0f }, { "pq_hi_atten_freq", 2.0f },
                          { "pq_out", 0.0f } })
        p[id] = v;
    // clean low end: mono below 120 Hz; Translator ready (its amount is a search knob)
    for (auto [id, v] : { std::pair { "lem_on", 1.0f }, { "lem_mono_on", 1.0f }, { "lem_mono_freq", 120.0f }, { "lem_mono_slope", 1.0f },
                          { "lem_mono_amount", 100.0f }, { "lem_tr_on", 1.0f }, { "lem_tr_mix", 50.0f } })
        p[id] = v;
    // D-053: the new Low-End stages start neutral (Match low end in the Low-End sets them)
    for (auto [id, v] : { std::pair { "lem_sub_on", 0.0f }, { "lem_sub_amount", 0.0f }, { "lem_lift_db", 0.0f }, { "lem_harm_char", 0.0f },
                          { "lem_harm_tone", 0.0f }, { "lem_tight_amount", 0.0f }, { "lem_delta", 0.0f }, { "lem_mono_solo", 0.0f } })
        p[id] = v;
    p["mb_on"] = 1.0f;
    // D-056: the crossover type stays as the user set it (Linear phase by default)
    for (int b = 1; b <= params::mbBands; ++b)
    {
        // the typical ratio, attack and release of each band (D-048)
        for (const auto* field : { "ratio", "att", "rel" })
            p[params::mb (b, field)] = params::find (params::mb (b, field))->defaultValue;
        for (auto [field, v] : { std::pair { "rel_auto", 1.0f }, { "knee", 6.0f }, { "makeup", 0.0f }, { "auto_gain", 0.0f },
                                 { "mix", 100.0f }, { "link", 100.0f }, { "mode", 0.0f }, { "solo", 0.0f }, { "bypass", 0.0f }, { "trim", 0.0f } })
            p[params::mb (b, field)] = v;
    }
    for (auto [id, v] : { std::pair { "bus_on", 1.0f }, { "bus_model", 0.0f }, { "bus_ratio_v", 2.0f }, { "bus_att", 25.0f }, { "bus_rel_auto", 1.0f },
                          { "bus_knee", 0.0f }, { "bus_sc_hpf", 90.0f }, { "bus_mix", 100.0f }, { "bus_makeup_auto", 0.0f }, { "bus_makeup", 0.0f },
                          { "sat_on", 1.0f }, { "clip_on", 1.0f }, { "infl_input", 0.0f }, { "infl_curve", 0.0f },
                          { "infl_output", 0.0f }, { "infl_clip", 1.0f }, { "infl_split", 0.0f },
                          { "st_on", 1.0f }, { "st_guard_on", 1.0f }, { "st_guard_thr", 0.0f }, { "st_ms_balance", 0.0f }, { "st_split_freq", 4500.0f },
                          { "lim_on", 1.0f }, { "out_on", 1.0f }, { "out_gain", 0.0f } })
        p[id] = v;
    // gentle density (D-031, six bands since D-047): Sub Tape 1 dB, Bass Tape (its drive is a search
    // knob), Low-mid and Mid Tube 1 dB at 50 %, Presence and Air clean
    const float sat[params::satBands][4] = { { 1.0f, 1.0f, 100.0f, 0.0f }, { 2.0f, 1.0f, 100.0f, 0.0f }, { 1.0f, 0.0f, 50.0f, 0.0f },
                                             { 1.0f, 0.0f, 50.0f, 0.0f }, { 0.0f, 0.0f, 100.0f, 0.0f }, { 0.0f, 0.0f, 100.0f, 0.0f } };
    for (int b = 1; b <= params::satBands; ++b)
    {
        if (b != 2) // the Bass drive is a search knob
            p[params::sat (b, "drive")] = sat[b - 1][0];
        p[params::sat (b, "type")] = sat[b - 1][1];
        p[params::sat (b, "mix")] = sat[b - 1][2];
        p[params::sat (b, "bias")] = sat[b - 1][3];
        p[params::sat (b, "out")] = 0.0f;
        p[params::sat (b, "solo")] = 0.0f;
        p[params::sat (b, "mute")] = 0.0f;
    }
    const auto ceil = current.find ("lim_ceiling");
    p["lim_ceiling"] = std::min (ceil != current.end() ? ceil->second : -1.0f, -1.0f);
    return p;
}

// ---- Twin --------------------------------------------------------------------------------------------------
struct Twin::Host final : public juce::AudioProcessor
{
    Host()
        : AudioProcessor (BusesProperties().withInput ("In", juce::AudioChannelSet::stereo(), true).withOutput ("Out", juce::AudioChannelSet::stereo(), true)),
          apvts (*this, nullptr, "MasterMindTwin", params::createLayout()),
          chain (apvts)
    {
    }
    const juce::String getName() const override { return "Twin"; }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}

    void set (const ParamMap& p)
    {
        for (const auto& [id, v] : p)
            if (auto* raw = apvts.getRawParameterValue (id))
                raw->store (v);
    }

    juce::AudioProcessorValueTreeState apvts;
    dsp::MasterChain chain;
    analysis::TapAnalyzer analyzer;
};

Twin::Twin (double sampleRate, const ParamMap& base) : host (std::make_unique<Host>()), fs (sampleRate)
{
    host->set (base);
    host->chain.prepare (fs, 512, false);
    host->analyzer.setLightweight (true);
    host->analyzer.prepare (fs, 13);
}

Twin::~Twin() = default;

Features Twin::run (const ParamMap& knobs, const juce::AudioBuffer<float>& audio, int preroll)
{
    auto& h = *host;
    h.set (knobs);
    h.chain.updateLinearPhase();
    h.chain.reset();
    h.analyzer.reset();
    const int n = audio.getNumSamples();
    work.setSize (2, n, false, false, true);
    for (int ch = 0; ch < 2; ++ch)
        work.copyFrom (ch, 0, audio, std::min (ch, audio.getNumChannels() - 1), 0, n);
    Features f;
    int meterBlocks = 0;
    grMeans.clear();
    constexpr int block = 512;
    for (int start = 0; start < n; start += block)
    {
        const int len = std::min (block, n - start);
        float* chans[2] = { work.getWritePointer (0) + start, work.getWritePointer (1) + start };
        juce::AudioBuffer<float> view (chans, 2, len);
        h.chain.process (view);
        if (start >= preroll)
        {
            h.analyzer.process (chans[0], chans[1], len);
            const auto& mb = h.chain.getMultiband();
            for (int b = 0; b < params::mbBands; ++b)
            {
                f.mbLevel[(size_t) b] += std::max (-100.0f, mb.bandLevelDb (b));
                f.mbGr[(size_t) b] += -mb.gainReductionDb (b);
            }
            f.busLevel += std::max (-100.0f, h.chain.getBusComp().detectorLevelDb());
            f.busGr += -h.chain.getBusComp().gainReductionDb();
            f.clipDb += h.chain.getLimiter().clipReductionDb();
            if (const float* tr = h.chain.limiterTrace())
            {
                double sum = 0.0;
                for (int i = 0; i < len; ++i)
                    sum += tr[i];
                grMeans.push_back (sum / len);
            }
            ++meterBlocks;
        }
    }
    if (meterBlocks > 0)
    {
        for (int b = 0; b < params::mbBands; ++b)
        {
            f.mbLevel[(size_t) b] /= meterBlocks;
            f.mbGr[(size_t) b] /= meterBlocks;
        }
        f.busLevel = f.busLevel / meterBlocks;
        f.busGr /= meterBlocks;
        f.clipDb /= meterBlocks;
    }
    if (grMeans.size() > 2)
    {
        const double mean = std::accumulate (grMeans.begin(), grMeans.end(), 0.0) / (double) grMeans.size();
        f.grMean = -mean;
        double var = 0.0;
        for (auto g : grMeans)
            var += sq (g - mean);
        f.grStd = std::sqrt (var / (double) grMeans.size());
    }
    auto& a = h.analyzer;
    f.tonal = a.tonalIntegrated();
    f.crest = a.crestDb();
    for (int b = 0; b < 4; ++b)
        f.width[(size_t) b] = a.stereoBand (b, false).widthPercent;
    f.lufs = a.loudness().integrated();
    f.truePeak = a.loudness().truePeakDb();
    f.harshness = a.harshnessDb();
    f.lowCorr = a.lowBelowMono().correlation;
    f.spectrum = reference::normalisedSpectrum (a);
    return f;
}

// ---- Matcher -----------------------------------------------------------------------------------------------
int Matcher::plannedEvaluations (int gens)
{
    // neutral + current + start point and corrections + search + corrections + final check
    return 1 + 1 + 4 + 16 * gens + 4 + 4;
}

Matcher::Matcher (double sampleRate, const ParamMap& current, const ParamMap& fixed, juce::AudioBuffer<float> excerpt, int pre, Target t, int threads, int gens)
    : juce::Thread ("MasterMind Auto match"), fs (sampleRate), base (current), user (current), audio (std::move (excerpt)), preroll (pre), searchGenerations (std::max (1, gens)),
      target (std::move (t))
{
    for (const auto& [id, v] : fixed)
        base[id] = v;
    for (const auto& d : dims())
        base[d.id] = d.neutral;
    const int n = std::clamp (threads, 1, 8);
    for (int i = 0; i < n; ++i)
        twins.push_back (std::make_unique<Twin> (fs, base));
    twins.push_back (std::make_unique<Twin> (fs, base)); // the last one: final check with the real settings
    plannedEvals = plannedEvaluations (searchGenerations);
    // the knobs the result sets: the fixed setup plus every dimension
    result = fixed;
}

Matcher::~Matcher() { stopThread (10000); }

Features Matcher::eval (int worker, const ParamMap& p)
{
    auto f = twins[(size_t) worker]->run (p, audio, preroll);
    ++evals;
    return f;
}

void Matcher::evalBatch (std::vector<ParamMap>& ps, std::vector<Features>& out)
{
    out.assign (ps.size(), {});
    const int workers = (int) twins.size() - 1;
    std::vector<std::thread> pool;
    for (int w = 0; w < workers; ++w)
        pool.emplace_back ([&, w]
        {
            for (size_t i = (size_t) w; i < ps.size(); i += (size_t) workers)
                if (! threadShouldExit())
                    out[i] = eval (w, ps[i]);
        });
    for (auto& t : pool)
        t.join();
}

ParamMap Matcher::formula (const ParamMap& start, const Features& f0)
{
    ParamMap p = start;
    // EQ: the tonal difference on the Pultec knobs, a little less than all of it (the dynamics move the
    // balance too); Sub and Bass go to the low section, Presence and Air to the high one (D-051)
    const auto dev = tonalDeviation (f0.tonal, target.tonal);
    const double wantLow = -0.85 * 0.5 * (dev[0] + dev[1]), wantHigh = -0.85 * 0.5 * (dev[4] + dev[5]);
    const int loBoostMax = (int) dims()[(size_t) dimEq0].hi;
    p["pq_lo_boost"] = wantLow > 0.0 ? pqStep (pqLoBoostTab, wantLow, loBoostMax) : 0.0f;
    p["pq_lo_atten"] = wantLow < 0.0 ? pqStep (pqLoAttenTab, -wantLow, 5) : 0.0f;
    p["pq_hi_boost"] = wantHigh > 0.0 ? pqStep (pqHiBoostTab, wantHigh, 5) : 0.0f;
    p["pq_hi_atten"] = wantHigh < 0.0 ? pqStep (pqHiAttenTab, -wantHigh, 5) : 0.0f;
    const double missingLow = std::max (0.0, wantLow - pqLoBoostTab[loBoostMax]);
    // what the capped low boost cannot give comes from harmonics (Translator, low band Saturation)
    p["lem_tr_amount"] = (float) std::round (std::clamp (missingLow * 12.0, 0.0, 50.0));
    p[params::sat (2, "drive")] = (float) std::clamp (std::round ((2.0 + missingLow) * 10.0) / 10.0, 0.0, 8.0);
    // compression: target gain reduction from the crest factor above the reference (D-031)
    double excess = 0.0;
    if (target.hasCrest)
    {
        const auto ours = crestMb (f0.crest), refs = crestMb (target.crest);
        for (size_t b = 0; b < (size_t) params::mbBands; ++b)
        {
            const double e = ours[b] - refs[b];
            excess += e / params::mbBands;
            mbTargetGr[b] = e > 0.5 ? std::clamp (e, 0.5, 4.0) : 0.0;
            p[dims()[(size_t) dimMb0 + b].id] = mbTargetGr[b] > 0.0 ? (float) std::clamp (f0.mbLevel[b] - 2.0 * mbTargetGr[b], -40.0, 0.0) : 0.0f;
        }
    }
    p["bus_thr"] = f0.busLevel > -90.0 ? (float) std::clamp (f0.busLevel - 3.0, -30.0, 0.0) : 0.0f;
    // Inflator: density from the mean crest factor above the reference, up to 50 % (D-038)
    p["infl_effect"] = (float) std::round (std::clamp (excess * 12.0, 0.0, 50.0));
    // width from the side share of the reference
    if (target.hasWidth)
    {
        const double mixMid = 0.5 * (f0.width[1] + f0.width[2]), mixHigh = f0.width[3];
        const double refMid = 0.5 * (target.width[1] + target.width[2]), refHigh = target.width[3];
        if (mixMid > 1.0 && refMid > 1.0)
            p["st_mid_width"] = (float) std::round (std::clamp (100.0 * std::pow (refMid / mixMid, 0.8), 60.0, 150.0));
        if (mixHigh > 1.0 && refHigh > 1.0)
            p["st_high_width"] = (float) std::round (std::clamp (100.0 * std::pow (refHigh / mixHigh, 0.8), 60.0, 160.0));
    }
    // loudness: the Maximizer gain of the Ozone assistant is our Limiter Drive
    p["lim_drive"] = (float) std::clamp (std::round ((target.lufs - f0.lufs) * 10.0) / 10.0, 0.0, 24.0);
    return p;
}

void Matcher::correct (ParamMap& p, const Features& f, const std::array<double, params::mbBands>& targetGr)
{
    // the Pultec: a boost and an atten of the same section act as one signed amount (D-051)
    const auto dev = tonalDeviation (f.tonal, target.tonal);
    const auto section = [&p] (const char* boostId, const char* attenId, const double (&boostTab)[11], const double (&attenTab)[11], double want, int boostMax, int attenMax)
    {
        const double now = pqDb (boostTab, p[boostId]) - pqDb (attenTab, p[attenId]) + want;
        p[boostId] = now > 0.0 ? pqStep (boostTab, now, boostMax) : 0.0f;
        p[attenId] = now < 0.0 ? pqStep (attenTab, -now, attenMax) : 0.0f;
    };
    section ("pq_lo_boost", "pq_lo_atten", pqLoBoostTab, pqLoAttenTab, -0.85 * 0.5 * (dev[0] + dev[1]), (int) dims()[(size_t) dimEq0].hi, 5);
    section ("pq_hi_boost", "pq_hi_atten", pqHiBoostTab, pqHiAttenTab, -0.85 * 0.5 * (dev[4] + dev[5]), 5, 5);
    for (size_t b = 0; b < (size_t) params::mbBands; ++b)
        if (targetGr[b] > 0.0)
        {
            auto& thr = p[dims()[(size_t) dimMb0 + b].id];
            thr = (float) std::clamp (thr - 1.6 * (targetGr[b] - f.mbGr[b]), -40.0, 0.0);
        }
    p["bus_thr"] = (float) std::clamp (p["bus_thr"] - 1.6 * (1.5 - f.busGr), -30.0, 0.0);
    if (target.hasWidth)
    {
        const double mixMid = 0.5 * (f.width[1] + f.width[2]), mixHigh = f.width[3];
        const double refMid = 0.5 * (target.width[1] + target.width[2]), refHigh = target.width[3];
        if (mixMid > 1.0 && refMid > 1.0)
            p["st_mid_width"] = (float) std::round (std::clamp (p["st_mid_width"] * std::pow (refMid / mixMid, 0.8), 60.0, 150.0));
        if (mixHigh > 1.0 && refHigh > 1.0)
            p["st_high_width"] = (float) std::round (std::clamp (p["st_high_width"] * std::pow (refHigh / mixHigh, 0.8), 60.0, 160.0));
    }
    p["lim_drive"] = (float) std::clamp (std::round ((p["lim_drive"] + 0.9 * (target.lufs - f.lufs)) * 10.0) / 10.0, 0.0, 24.0);
}

std::vector<double> Matcher::search (const std::vector<double>& start, double sigma, int lambda, int generations, const std::vector<double>& prior, double priorWeight, ParamMap& searchBase,
                                     double& bestOut)
{
    // separable CMA-ES (Ros and Hansen 2008) on the unit cube; candidates outside are clamped
    const int n = (int) start.size();
    const int mu = lambda / 2;
    std::vector<double> w ((size_t) mu);
    for (int i = 0; i < mu; ++i)
        w[(size_t) i] = std::log (mu + 0.5) - std::log (i + 1.0);
    const double wsum = std::accumulate (w.begin(), w.end(), 0.0);
    for (auto& v : w)
        v /= wsum;
    double w2 = 0.0;
    for (auto v : w)
        w2 += v * v;
    const double mueff = 1.0 / w2;
    const double cs = (mueff + 2.0) / (n + mueff + 5.0);
    const double ds = 1.0 + 2.0 * std::max (0.0, std::sqrt ((mueff - 1.0) / (n + 1.0)) - 1.0) + cs;
    const double cc = (4.0 + mueff / n) / (n + 4.0 + 2.0 * mueff / n);
    double c1 = 2.0 / (sq (n + 1.3) + mueff), cmu = std::min (1.0 - c1, 2.0 * (mueff - 2.0 + 1.0 / mueff) / (sq (n + 2.0) + mueff));
    const double sepScale = (n + 2.0) / 3.0;
    c1 *= sepScale;
    cmu = std::min (1.0 - c1, cmu * sepScale);
    const double chiN = std::sqrt ((double) n) * (1.0 - 1.0 / (4.0 * n) + 1.0 / (21.0 * n * n));

    std::vector<double> m = start, C ((size_t) n, 1.0), ps ((size_t) n, 0.0), pc ((size_t) n, 0.0);
    std::vector<double> best = start;
    double bestCostV = bestOut;
    std::mt19937 rng (20261128u);
    std::normal_distribution<double> nd;
    for (int g = 0; g < generations && ! threadShouldExit(); ++g)
    {
        std::vector<std::vector<double>> ys ((size_t) lambda, std::vector<double> ((size_t) n)), xs = ys;
        std::vector<ParamMap> cands ((size_t) lambda, searchBase);
        for (int k = 0; k < lambda; ++k)
        {
            for (int i = 0; i < n; ++i)
            {
                ys[(size_t) k][(size_t) i] = std::sqrt (C[(size_t) i]) * nd (rng);
                xs[(size_t) k][(size_t) i] = std::clamp (m[(size_t) i] + sigma * ys[(size_t) k][(size_t) i], 0.0, 1.0);
            }
            fromUnit (xs[(size_t) k], cands[(size_t) k]);
        }
        std::vector<Features> fs_;
        evalBatch (cands, fs_);
        if (threadShouldExit())
            break;
        std::vector<std::pair<double, int>> order;
        for (int k = 0; k < lambda; ++k)
        {
            const double c = cost (fs_[(size_t) k], target, xs[(size_t) k], prior, priorWeight);
            order.push_back ({ c, k });
            if (c < bestCostV)
            {
                bestCostV = c;
                best = xs[(size_t) k];
                bestCost = (float) c;
            }
        }
        std::sort (order.begin(), order.end());
        std::vector<double> yw ((size_t) n, 0.0);
        for (int i = 0; i < mu; ++i)
            for (int d = 0; d < n; ++d)
                yw[(size_t) d] += w[(size_t) i] * ys[(size_t) order[(size_t) i].second][(size_t) d];
        double psNorm = 0.0;
        for (int d = 0; d < n; ++d)
        {
            m[(size_t) d] = std::clamp (m[(size_t) d] + sigma * yw[(size_t) d], 0.0, 1.0);
            ps[(size_t) d] = (1.0 - cs) * ps[(size_t) d] + std::sqrt (cs * (2.0 - cs) * mueff) * yw[(size_t) d] / std::sqrt (C[(size_t) d]);
            psNorm += sq (ps[(size_t) d]);
        }
        psNorm = std::sqrt (psNorm);
        const bool hsig = psNorm / std::sqrt (1.0 - std::pow (1.0 - cs, 2.0 * (g + 1))) < (1.4 + 2.0 / (n + 1.0)) * chiN;
        for (int d = 0; d < n; ++d)
        {
            pc[(size_t) d] = (1.0 - cc) * pc[(size_t) d] + (hsig ? std::sqrt (cc * (2.0 - cc) * mueff) : 0.0) * yw[(size_t) d];
            double rankMu = 0.0;
            for (int i = 0; i < mu; ++i)
                rankMu += w[(size_t) i] * sq (ys[(size_t) order[(size_t) i].second][(size_t) d]);
            C[(size_t) d] = (1.0 - c1 - cmu) * C[(size_t) d] + c1 * (sq (pc[(size_t) d]) + (hsig ? 0.0 : cc * (2.0 - cc) * C[(size_t) d])) + cmu * rankMu;
            C[(size_t) d] = std::clamp (C[(size_t) d], 1.0e-4, 4.0);
        }
        sigma = std::clamp (sigma * std::exp ((cs / ds) * (psNorm / chiN - 1.0)), 0.005, 0.5);
    }
    bestOut = bestCostV;
    return best;
}

void Matcher::run()
{
    ParamMap searchBase = base;
    const auto neutralUnit = toUnit (searchBase);

    // 1. analyse: the neutral pass (for the start point) and the user's current settings (for the check)
    stage = 1;
    neutralFeatures = eval (0, searchBase);
    const auto& f0 = neutralFeatures;
    if (threadShouldExit())
        return;
    userFeatures = eval (0, user);
    {
        const auto xu = toUnit (user);
        userCost = cost (userFeatures, target, xu, xu, 0.0);
    }
    startCost = (float) cost (f0, target, neutralUnit, neutralUnit, 0.0);
    bestCost = startCost.load();

    ParamMap best = searchBase;
    double bestC = 1.0e30;
    const auto consider = [&] (const ParamMap& p, const Features& f)
    {
        const auto x = toUnit (p);
        const double c = cost (f, target, x, x, 0.0);
        if (c < bestC)
        {
            bestC = c;
            best = p;
            bestCost = (float) c;
        }
    };

    // 2. start point from the measured distributions, then correction passes on the twin
    auto p = formula (searchBase, f0);
    for (int i = 0; i < 4 && ! threadShouldExit(); ++i)
    {
        const auto f = eval (0, p);
        consider (p, f);
        correct (p, f, mbTargetGr);
    }
    if (threadShouldExit())
        return;

    // 3. search around the start point, then two correction passes from the best result
    stage = 2;
    {
        const auto start = toUnit (best);
        double sc = 1.0e30;
        const auto x = search (start, 0.12, 16, searchGenerations, start, 0.25, searchBase, sc);
        if (threadShouldExit())
            return;
        ParamMap q = searchBase;
        fromUnit (x, q);
        auto f = eval (0, q);
        consider (q, f);
        for (int i = 0; i < 2 && ! threadShouldExit(); ++i)
        {
            q = best;
            const auto fb = eval (0, q);
            correct (q, fb, mbTargetGr);
            f = eval (0, q);
            consider (q, f);
        }
    }

    // 4. verify with the user's limiter setting: loudness by the secant method, then the comparison
    stage = 3;
    ParamMap fin = base;
    for (const auto& d : dims())
        fin[d.id] = best[d.id];
    auto& last = twins.back();
    finalFeatures = last->run (fin, audio, preroll);
    ++evals;
    double slope = 0.9;
    for (int pass = 0; pass < 3 && std::abs (finalFeatures.lufs - target.lufs) > 0.2 && ! threadShouldExit(); ++pass)
    {
        const float d0 = fin["lim_drive"];
        const double l0 = finalFeatures.lufs;
        const float d1 = (float) std::clamp (std::round ((d0 + (target.lufs - l0) / slope) * 10.0) / 10.0, 0.0, 24.0);
        if (std::abs (d1 - d0) < 0.05f)
            break;
        fin["lim_drive"] = d1;
        finalFeatures = last->run (fin, audio, preroll);
        ++evals;
        slope = std::clamp ((finalFeatures.lufs - l0) / (double) (d1 - d0), 0.25, 1.2);
    }
    ParamMap rounded = fin;
    fromUnit (toUnit (fin), rounded); // the knob steps of the plugin
    for (const auto& d : dims())
        result[d.id] = rounded[d.id];
    const auto xf = toUnit (fin);
    finalCost = cost (finalFeatures, target, xf, xf, 0.0);
    bestCost = (float) finalCost;
    // the result must be clearly closer to the reference than what the user has now
    keptCurrent = finalCost > 0.9 * userCost;
    if (keptCurrent)
        result.clear();
    stage = 4;
    done = true;
}
} // namespace mm::automatch
