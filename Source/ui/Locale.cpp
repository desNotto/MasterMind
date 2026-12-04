#include "ui/Locale.h"
#include "ui/TooltipText.h"

#include <string_view>
#include <unordered_map>

namespace mm::ui::tips
{
juce::String u (const char* s)
{
    if (language() == Language::english)
    {
        static const std::unordered_map<std::string_view, const char*> map = []
        {
            std::unordered_map<std::string_view, const char*> m;
            for (const auto& [ru, en] : englishTexts())
                m.emplace (ru, en);
            return m;
        }();
        if (const auto it = map.find (s); it != map.end())
            return juce::String (juce::CharPointer_UTF8 (it->second));
    }
    return juce::String (juce::CharPointer_UTF8 (s));
}
} // namespace mm::ui::tips
