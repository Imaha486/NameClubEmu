#!/usr/bin/env python3
"""Compare a PrintClubEmu2 CPU trace with a MAME debugger trace.

MAME line : "R0 R1 R2 R3 R15 PC: disasm"   (registers before execution)
ours line : "R0 R1 R2 R3 R15 PC"
MAME collapses loops ("(loops for N instructions)"), so on our side we skip
(a) iterations that only re-visit recently seen PCs and (b) short wait loops
(<= 24 distinct PCs) whose length differs because of timing.
Options: --noregs  --maxdiff=N
"""
import sys, collections

def mame_iter(path):
    with open(path) as f:
        for ln in f:
            if ln.startswith('   (loops') or not ln.strip():
                continue
            head, _, dis = ln.partition(': ')
            p = head.split()
            if len(p) != 6:
                continue
            yield int(p[5], 16), tuple(int(x, 16) for x in p[:5]), dis.strip()

class Ours:
    def __init__(self, path):
        self.f = open(path)
        self.buf = collections.deque()
        self.line = 0
    def _read(self):
        ln = self.f.readline()
        if not ln:
            return None
        p = ln.split()
        return int(p[5], 16), tuple(int(x, 16) for x in p[:5])
    def peek(self, i):
        while len(self.buf) <= i:
            r = self._read()
            if r is None:
                return None
            self.buf.append(r)
        return self.buf[i]
    def pop(self):
        self.line += 1
        if self.buf:
            return self.buf.popleft()
        return self._read()

def main():
    mpath, opath = sys.argv[1], sys.argv[2]
    regcheck = '--noregs' not in sys.argv
    maxdiff = int(next((a.split('=')[1] for a in sys.argv if a.startswith('--maxdiff=')), '1'))
    recent = collections.deque(maxlen=4000)
    recent_set = collections.Counter()
    ours = Ours(opath)
    hist = collections.deque(maxlen=12)
    n = 0; regdiffs = 0; waits = 0
    for mpc, mregs, dis in mame_iter(mpath):
        n += 1
        skipped = 0
        while True:
            r = ours.peek(0)
            if r is None:
                print(f"ours ended at MAME entry {n}: {mpc:08X} {dis}")
                print(f"(wait-loop resyncs: {waits})")
                return
            opc, oregs = r
            if opc == mpc:
                ours.pop()
                break
            if recent_set[opc] > 0 and skipped < 50_000_000:
                ours.pop(); skipped += 1
                continue
            # look ahead for a short wait loop that eventually reaches mpc
            found = -1; pcs = set()
            for i in range(0, 3_000_000):
                q = ours.peek(i)
                if q is None:
                    break
                if q[0] == mpc:
                    found = i; break
                pcs.add(q[0])
                if len(pcs) > 24:
                    break
            if found < 0:
                print(f"DIVERGE at MAME entry {n}: MAME expects {mpc:08X} ({dis}), ours went to {opc:08X} (our line {ours.line})")
                print("last MAME entries:")
                for h in hist:
                    print("   ", h)
                print(f"(wait-loop resyncs: {waits})")
                return
            for _ in range(found):
                ours.pop()
            waits += 1
        if regcheck and mregs != oregs and skipped == 0:
            names = ['R0', 'R1', 'R2', 'R3', 'R15']
            diff = [f"{nm}: mame={a:08X} ours={b:08X}" for nm, a, b in zip(names, mregs, oregs) if a != b]
            print(f"REGS differ at MAME entry {n} PC {mpc:08X} ({dis}): {', '.join(diff)}")
            regdiffs += 1
            if regdiffs >= maxdiff:
                print("last MAME entries:")
                for h in hist:
                    print("   ", h)
                return
        hist.append(f"{mpc:08X} {dis}")
        if len(recent) == recent.maxlen:
            recent_set[recent[0]] -= 1
        recent.append(mpc)
        recent_set[mpc] += 1
    print(f"all {n} MAME entries matched (wait-loop resyncs: {waits})")

if __name__ == '__main__':
    main()
