#!/usr/bin/env python3
"""Turns hosts.txt into the sorted hash table that ad_hosts.cc searches:
   generate.py <hosts.txt> <ad_hosts_data.inc>"""
import os
import sys


def fnv1a(text):
    """Keep in sync with Hash() in ad_hosts.cc."""
    h = 0xCBF29CE484222325
    for byte in text.encode():
        h = (h ^ byte) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
    return h


source, target = sys.argv[1:]
with open(source) as f:
    rules = [line.strip().removeprefix("@@") for line in f if line[0] != "#"]
data = "".join(f"0x{h:016x},\n" for h in sorted({fnv1a(r) for r in rules}))
# An unchanged file keeps its timestamp, so ninja doesn't rebuild.
if not os.path.exists(target) or open(target).read() != data:
    with open(target, "w") as f:
        f.write(data)
