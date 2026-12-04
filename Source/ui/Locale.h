#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <map>

/** Language (spec section 8, localisation; D-064). The interface is always English. The flags in the
    top bar choose the language of the tips only: russian = Russian tips, english = English tips
    (tips::u). Keys of tr() may carry a context after "##", which tr() removes. */
namespace mm::ui
{
enum class Language
{
    english,
    russian
};

inline std::atomic<int>& languageFlag()
{
    static std::atomic<int> lang { 0 };
    return lang;
}

inline void setLanguage (Language l) { languageFlag().store ((int) l); }
inline Language language() { return (Language) languageFlag().load(); }

inline juce::String tr (const juce::String& key) { return key.upToFirstOccurrenceOf ("##", false, false); }

inline juce::String tr (const char* key) { return tr (juce::String (juce::CharPointer_UTF8 (key))); }
} // namespace mm::ui
