#pragma once
// THE KEY. The analyzer and the EQ pass only the dry signal until this key is typed in.
// Only a fingerprint is stored. For your own key:  python tools/make_key.py "YOUR-KEY"  and paste the line below.
// The key now built in:  ROOM-2028-MIASS   (not case sensitive; dashes and spaces ignored)
#include <juce_core/juce_core.h>

namespace rakey
{
constexpr unsigned long long kKeyHash = 0xaec12d8f744b9f0dULL;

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
