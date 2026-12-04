#pragma once

#include <juce_core/juce_core.h>

#include <array>
#include <vector>

/** Approved Russian tooltip texts (mockup v4, D-011), plain UTF-8 literals, and their English texts
    (D-064, docs/tooltips_en.txt). */
namespace mm::ui::tips
{
struct ModuleText
{
    const char* key;
    const char* name;
    const char* text;
};

struct KnobText
{
    const char* id;
    const char* label;
    const char* range;
    const char* text;
    const char* kind; // "Совет" or "Внимание"
    const char* tip;
};

struct ControlText
{
    const char* id;
    const char* title;
    const char* values;
    const char* text;
    const char* kind;
    const char* tip;
    const char* gesture;
};

/** Advice for a tonal balance band above (up) or below (dn) the target (mockup v7). */
struct TonalAdvice
{
    const char* upHeard;
    std::vector<const char*> upSteps;
    const char* dnHeard;
    std::vector<const char*> dnSteps;
};

const std::vector<ModuleText>& modules();
const std::vector<KnobText>& knobs();
const std::vector<ControlText>& controls();
const std::vector<TonalAdvice>& tonalAdvice();

/** Multiband advice per band (mockup v12): knob tooltip id ("mb.thresh") and one text per band
    (Low, Lo-mid, Mid, Hi-mid, High). */
struct BandAdvice
{
    const char* id;
    std::array<const char*, 4> perBand; // Sub, Low-mid, High-mid, Air (D-048)
};
const std::vector<BandAdvice>& multibandAdvice();

/** Advice in the v26 card format (D-058): a first step and what each direction does to the sound.
    Row labels "+", "-", "on", "off" become the arrows; other labels are shown as they are (options). */
struct DirText
{
    const char* id;
    const char* start; // empty: keep the advice of the knob or control table
    std::vector<std::pair<const char*, const char*>> rows;
};
const std::vector<DirText>& directions();

/** Russian text -> English text, generated (D-064). */
const std::vector<std::pair<const char*, const char*>>& englishTexts();

/** A tip text in the language of the top bar flag (D-064): Russian as written, or its English text
    with the US flag. A text without an English entry stays as it is. */
juce::String u (const char* s);
} // namespace mm::ui::tips
