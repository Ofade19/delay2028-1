#!/usr/bin/env python3
"""Make the KEY check for Soul Collector.
Usage:  python make_key.py "YOUR-KEY-HERE"
It prints the line to paste into Source/KeyCheck.h (kKeyHash).  Letters are not case sensitive;
spaces and dashes are ignored, so  soul-2028  and  SOUL 2028  are the same key."""
import sys
def norm(k): return ''.join(c for c in k.upper() if c not in ' -_\t\r\n')
def fnv(s):
    h = 0xcbf29ce484222325
    for b in s.encode('utf-8'):
        h = ((h ^ b) * 0x100000001b3) & 0xFFFFFFFFFFFFFFFF
    return h
if len(sys.argv) < 2: sys.exit(__doc__)
print(f"constexpr unsigned long long kKeyHash = 0x{fnv(norm(sys.argv[1])):016x}ULL;")
