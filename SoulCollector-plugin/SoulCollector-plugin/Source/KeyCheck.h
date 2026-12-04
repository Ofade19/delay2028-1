#pragma once
// ============================================================================================
//  THE KEY.  The unit does nothing until this key is typed into the panel.
//  The key itself is not stored here, only a fingerprint of it.  To use your own key:
//     python tools/make_key.py "YOUR-NEW-KEY"      then paste the line it prints over the line below.
//  The key now built in:  SOUL-2028-MIASS   (not case sensitive, dashes and spaces are ignored)
// ============================================================================================
#include <juce_core/juce_core.h>

namespace soulkey
{
constexpr unsigned long long kKeyHash = 0x51157f32b7607c71ULL;

inline unsigned long long fingerprint (const juce::String& key)
{
    juce::String n;
    for (auto c : key.toUpperCase()) if (c != ' ' && c != '-' && c != '_' && c != '\t') n += juce::String::charToString (c);
    unsigned long long h = 0xcbf29ce484222325ULL;
    const char* p = n.toRawUTF8();
    for (; *p != 0; ++p) h = (h ^ (unsigned long long) (unsigned char) *p) * 0x100000001b3ULL;
    return h;
}
inline bool isValid (const juce::String& key) { return key.isNotEmpty() && fingerprint (key) == kKeyHash; }
}
