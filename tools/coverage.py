#!/usr/bin/env python3
"""Timing-independent comparison: order of first execution of each PC.

usage: coverage.py <mame_trace> <our_trace>
Prints how many PCs MAME executed, how many of those we also executed, and the
first PCs (in MAME's order) that we never reached.
"""
import sys

def first_visits(path, mame):
    seen = {}
    order = []
    with open(path) as f:
        for ln in f:
            if mame:
                if ln.startswith('   (') or ': ' not in ln:
                    continue
                p = ln.split(': ')[0].split()
                if len(p) != 6:
                    continue
                pc = int(p[5], 16)
            else:
                p = ln.split()
                if len(p) != 6:
                    continue
                pc = int(p[5], 16)
            if pc not in seen:
                seen[pc] = len(order)
                order.append(pc)
    return order, seen

m_order, m_seen = first_visits(sys.argv[1], True)
o_order, o_seen = first_visits(sys.argv[2], False)
missing = [pc for pc in m_order if pc not in o_seen]
extra = [pc for pc in o_order if pc not in m_seen]
print(f"MAME distinct PCs: {len(m_order)}, ours: {len(o_order)}, common: {len(m_order) - len(missing)}")
print(f"MAME PCs never reached by us: {len(missing)}")
for pc in missing[:40]:
    print(f"   {pc:08X} (MAME order #{m_seen[pc]})")
print(f"PCs we executed that MAME did not: {len(extra)}")
for pc in extra[:40]:
    print(f"   {pc:08X} (our order #{o_seen[pc]})")
