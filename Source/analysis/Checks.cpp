#include "analysis/Checks.h"

namespace mm::analysis
{
namespace
{
juce::String signedDb (double v, int decimals = 1)
{
    const auto s = juce::String (std::abs (v), decimals);
    return (v < 0.0 && std::abs (v) >= 0.5 * std::pow (10.0, -decimals) ? juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92"))
                                                                         : juce::String ("+"))
         + s;
}

juce::String minus (double v, int decimals = 1)
{
    const auto s = juce::String (std::abs (v), decimals);
    return (v < -0.5 * std::pow (10.0, -decimals) ? juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92")) : juce::String()) + s;
}

// D-064: Russian or English, as the tip flag in the top bar says
juce::String ru (const char* utf8)
{
    if (const auto fn = checkText().load())
        return fn (utf8);
    return juce::String (juce::CharPointer_UTF8 (utf8));
}

Light byAbs (double v, double g, double y) { return std::abs (v) <= g ? Light::ok : (std::abs (v) <= y ? Light::warn : Light::bad); }
} // namespace

const char* tonalBandName (int band)
{
    static const char* names[] = { "Sub", "Bass", "Low-mid", "Mid", "Presence", "Air" };
    return names[std::clamp (band, 0, numTonalBands - 1)];
}

const char* tonalBandRange (int band)
{
    static const char* ranges[] = { "20\xe2\x80\x93" "60 Hz", "60\xe2\x80\x93" "150 Hz", "150\xe2\x80\x93" "500 Hz",
                                    "0.5\xe2\x80\x93" "2 kHz", "2\xe2\x80\x93" "6 kHz", "6\xe2\x80\x93" "16 kHz" };
    return ranges[std::clamp (band, 0, numTonalBands - 1)];
}

juce::String tonalLabel (int band, double deviation)
{
    return juce::String (tonalBandName (band)) + " " + signedDb (deviation) + " dB vs target";
}

std::vector<Check> computeChecks (const CheckInput& in, const Targets& t, const Thresholds& th)
{
    std::vector<Check> out;

    // Six tonal bands
    static const char* advice[numTonalBands][2] = {
        { "Самая низкая октава громче цели. В машине и в клубе низ будет гудеть, а лимитер работает сильнее. Проверьте бочку и нижние ноты на вкладке Low-End.",
          "Самая низкая октава тише цели. На больших системах трек звучит тонко. Проверьте Sub Freq в Pre-Clean и бочку."},
        { "Басовая полоса громче цели. Бочка и бас могут замаскировать гитары.",
          "Басовая полоса тише цели. Микс может звучать тонко."},
        { "«Грязь» 150–500 Hz громче цели. Звук может быть мутным. Попробуйте Mud Control в Pre-Clean.",
          "Нижняя середина тише цели. Гитары могут звучать тонко."},
        { "Середина громче цели. Звук может быть «коробочным».",
          "Середина тише цели. Вокал и гитары могут пропадать."},
        { "Верхняя середина громче цели. Звук может утомлять.",
          "Верхняя середина тише цели. Микс может звучать глухо."},
        { "Верх громче цели. Тарелки и «песок» гитар могут резать слух.",
          "Верх тише цели. Микс может звучать тускло."},
    };

    for (int b = 0; b < numTonalBands; ++b)
    {
        const double dev = in.tonal[(size_t) b] - t.tonal[(size_t) b];
        Check c;
        // D-056: the corridor of the references widens the green and yellow zones
        const double cor = t.corridor[(size_t) b];
        const double green = std::max (th.tonalGreen, cor), yellow = std::max (th.tonalYellow, cor + (th.tonalYellow - th.tonalGreen));
        c.light = in.hasSignal && t.referenceCount > 0 ? byAbs (dev, green, yellow) : Light::info;
        c.title = tonalBandName (b);
        c.value = signedDb (dev) + " dB";
        c.detail = std::abs (dev) <= th.tonalGreen ? "Within target" : (dev > 0 ? "Above target" : "Below target");
        c.tooltip = tonalLabel (b, dev) + "\n"
                  + (std::abs (dev) <= th.tonalGreen ? ru ("Полоса в норме. Изменений не нужно.")
                                                     : ru (advice[b][dev > 0 ? 0 : 1]));
        out.push_back (c);
    }

    // Mono loss
    {
        Check c;
        c.title = "Mono loss";
        c.value = minus (in.monoLossDb) + " dB";
        c.light = in.monoLossDb >= th.monoLossGreen ? Light::ok : (in.monoLossDb >= th.monoLossYellow ? Light::warn : Light::bad);
        c.detail = c.light == Light::ok ? "Safe on mono phones" : "Phase problems in mono";
        c.tooltip = ru ("Потеря уровня, когда стерео сводится в моно. Большая потеря означает, что часть звука пропадёт на телефоне и в клубе. Смотрите вкладку Stereo.");
        out.push_back (c);
    }

    // Low-band correlation
    {
        Check c;
        c.title = "Low-band corr.";
        c.value = minus (in.lowCorrelation, 2);
        c.light = in.lowCorrelation >= th.lowCorrGreen ? Light::ok : (in.lowCorrelation >= th.lowCorrYellow ? Light::warn : Light::bad);
        c.detail = c.light == Light::ok ? "Bass is mono-safe" : "Bass is not mono-safe";
        c.tooltip = ru ("Корреляция низа показывает, насколько похожи левый и правый каналы ниже частоты Mono. 1 — полное моно. Если значение низкое, включите Mono в модуле Low-End.");
        out.push_back (c);
    }

    // PLR
    {
        Check c;
        c.title = "PLR";
        c.value = juce::String (in.plr, 1) + " LU";
        c.light = in.plr >= th.plrGreen ? Light::ok : (in.plr >= th.plrYellow ? Light::warn : Light::bad);
        c.detail = c.light == Light::ok ? "Healthy dynamics" : (c.light == Light::warn ? "Dense, check the drums" : "Over-compressed");
        c.tooltip = ru ("PLR — разница между пиком и средней громкостью. Малое значение означает, что удары барабанов сплющены. Проверьте Drive лимитера и клиппер.");
        out.push_back (c);
    }

    // Harshness
    {
        const double dev = in.harshness - t.harshness;
        Check c;
        c.title = "Harshness";
        c.value = signedDb (dev) + " dB";
        c.light = in.hasSignal ? (dev <= th.harshGreen ? Light::ok : (dev <= th.harshYellow ? Light::warn : Light::bad)) : Light::info;
        c.detail = ru (dev <= th.harshGreen ? "3\xe2\x80\x93" "8 kHz in range" : "3\xe2\x80\x93" "8 kHz fizz above target");
        c.tooltip = ru ("Жёсткость — энергия 3–8 kHz относительно 0.5–2 kHz. Высокое значение означает «песок» гитар и резкие тарелки. Попробуйте Fizz Tamer в Pre-Clean или уменьшите High Boost в Pultec.");
        out.push_back (c);
    }

    // True peak vs ceiling
    {
        Check c;
        c.title = "True peak";
        c.value = minus (in.truePeak) + " dBTP";
        const double over = in.truePeak - t.truePeakCeiling;
        c.light = over <= 0.0 ? Light::ok : (over <= th.tpYellowMargin ? Light::warn : Light::bad);
        c.detail = over <= 0.0 ? "Below ceiling " + minus (t.truePeakCeiling) : "Above ceiling " + minus (t.truePeakCeiling);
        c.tooltip = ru ("True peak — реальный пик волны между сэмплами. Если он выше Ceiling, звук может перегрузиться после перевода в MP3 и AAC. Включите Limiter и проверьте Ceiling.");
        out.push_back (c);
    }

    return out;
}
} // namespace mm::analysis
