// PrintClubEmu2 - Yamaha SCSP (YMF292) : 32-slot PCM sound generator + DSP
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Register layout (SCSP user's manual):
//   0x000-0x3FF slot registers (32 slots x 0x20)
//     +00 KYONEX(12) KYONB(11) SBCTL(10-9) SSCTL(8-7) LPCTL(6-5) PCM8B(4) SA19-16(3-0)
//     +02 SA15-0   +04 LSA   +06 LEA
//     +08 D2R(15-11) D1R(10-6) EGHOLD(5) AR(4-0)
//     +0A LPSLNK(14) KRS(13-10) DL(9-5) RR(4-0)
//     +0C STWINH(9) SDIR(8) TL(7-0)
//     +0E MDL(15-12) MDXSL(11-6) MDYSL(5-0)
//     +10 OCT(14-11) FNS(9-0)
//     +12 LFORE(15) LFOF(14-10) PLFOWS(9-8) PLFOS(7-5) ALFOWS(4-3) ALFOS(2-0)
//     +14 ISEL(6-3) IMXL(2-0)
//     +16 DISDL(15-13) DIPAN(12-8) EFSDL(7-5) EFPAN(4-0)
//   0x400 MEM4MB(9) DAC18B(8) VER(7-4) MVOL(3-0)
//   0x402 RBL(8-7) RBP(6-0)              DSP ring buffer
//   0x408 MSLC(15-11) / CA(10-7) SGC(6-5) EG(4-0)   slot monitor
//   0x418/41A/41C timer A/B/C : bits 10-8 prescale (TxCTL), 7-0 count
//   0x41E SCIEB 0x420 SCIPD 0x422 SCIRE   (sound CPU interrupts)
//   0x424/426/428 SCILV0-2                (level bits per source)
//   0x42A MCIEB 0x42C MCIPD 0x42E MCIRE   (main CPU interrupts)
//   0x700 COEF[64]  0x780 MADRS[32]  0x800 MPRO[128] (64-bit steps)
//   0xEC0 EFREG[16] 0xEE0 EXTS[2]
#include "scsp.h"
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <cstring>

namespace pc2 {

namespace {
// gain for an attenuation in EG units (0.09375 dB; 64 units = 6 dB), Q16
struct GainTable {
    int32_t g[0x400];
    GainTable() { for (int i = 0; i < 0x400; i++) g[i] = (int32_t)std::lround(65536.0 * std::pow(2.0, -i / 64.0)); g[0x3FF] = 0; }
} const kGain;

// LFO frequencies (Hz) selected by LFOF
const double kLfoHz[32] = {
    0.17, 0.19, 0.23, 0.27, 0.34, 0.39, 0.45, 0.55, 0.68, 0.78, 0.92, 1.10, 1.39, 1.60, 1.87, 2.27,
    2.87, 3.31, 3.92, 4.79, 6.15, 7.18, 8.60, 10.8, 14.4, 17.2, 21.5, 28.7, 43.1, 57.4, 86.1, 172.3 };

// pitch LFO: frequency factor for depth PLFOS (1..7) and wave value -128..127.
// A table, because pow() for every slot and sample is very slow in some C runtimes.
struct PlfoTable {
    double f[8][256];
    PlfoTable() {
        for (int d = 1; d < 8; d++)
            for (int w = -128; w < 128; w++) f[d][w + 128] = std::pow(2.0, (w / 128.0 * 3.4 * (1 << (d - 1))) / 1200.0);
    }
} const kPlfo;

// LFO phase step per sample for each LFOF
struct LfoStepTable {
    uint32_t s[32];
    LfoStepTable() { for (int i = 0; i < 32; i++) s[i] = (uint32_t)(kLfoHz[i] * 4294967296.0 / 44100.0); }
} const kLfoStep;

// EG: time (ms) to travel the whole 0x3FF range at an effective rate 0..63
inline double egDecayMs(int rate) { return 118200.0 * std::pow(2.0, -rate / 4.0); }
struct EgTable {
    double decay[64], attack[64];          // per-sample decay step / attack factor
    EgTable() { for (int r = 0; r < 64; r++) { decay[r] = 1023.0 / (egDecayMs(r) * 44.1); attack[r] = 6.93 / (egDecayMs(r) / 8.0 * 44.1); } }
} const kEg;

inline int32_t clamp24(int64_t v) { return v > 0x7FFFFF ? 0x7FFFFF : v < -0x800000 ? -0x800000 : (int32_t)v; }
inline int32_t wrap24(int64_t v) { return (int32_t)((uint32_t)v << 8) >> 8; }
inline int16_t clamp16(int32_t v) { return (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }

// DSP memory word format: sign(15) exponent(14-11) mantissa(10-0)
uint16_t floatEncode(int32_t v)
{
    v = wrap24(v);
    uint32_t sign = (v >> 23) & 1;
    int exp = 0;
    while (exp < 12 && (((v >> (22 - exp)) & 1) == (int32_t)sign)) exp++;
    uint32_t mant = exp < 12 ? ((uint32_t)(v << exp) >> 11) & 0x7FF : ((uint32_t)v >> 0) & 0x7FF;
    return (uint16_t)(sign << 15 | (uint32_t)exp << 11 | mant);
}
int32_t floatDecode(uint16_t w)
{
    int32_t sign = (w >> 15) & 1, exp = (w >> 11) & 15, mant = w & 0x7FF;
    if (exp >= 12) {                                  // denormal: no hidden bit, no shift
        int32_t v = mant | (sign ? ~0x7FF : 0);
        return v;
    }
    int32_t v = (sign << 23) | ((sign ^ 1) << 22) | (mant << 11);
    v = wrap24(v);
    return v >> exp;
}
} // namespace

void Scsp::reset()
{
    std::memset(regs_, 0, sizeof regs_);
    scieb_ = scipd_ = mcieb_ = mcipd_ = 0;
    scilv_[0] = scilv_[1] = scilv_[2] = 0;
    for (int i = 0; i < 3; i++) { timerCnt_[i] = 0; timerPre_[i] = 0; }
    for (auto& s : slot_) s = Slot{};
    std::memset(stack_, 0, sizeof stack_); stackPos_ = 0;
    std::memset(temp_, 0, sizeof temp_); std::memset(mems_, 0, sizeof mems_);
    std::memset(mixs_, 0, sizeof mixs_); std::memset(efreg_, 0, sizeof efreg_);
    dec_ = 0; noise_ = 1; progDirty_ = true;
    out.clear();
    cpu.halted = true;
    cpu.setIpl(0);
}

void Scsp::raise(int bit)
{
    scipd_ |= (uint16_t)(1u << bit);
    mcipd_ |= (uint16_t)(1u << bit);
    updateIpl();
}

void Scsp::updateIpl()
{
    uint16_t act = scipd_ & scieb_;
    int best = 0;
    for (int b = 0; b < 11; b++) {
        if (!(act & (1u << b))) continue;
        int s = b > 7 ? 7 : b;
        int lv = ((scilv_[0] >> s) & 1) | (((scilv_[1] >> s) & 1) << 1) | (((scilv_[2] >> s) & 1) << 2);
        if (lv > best) best = lv;
    }
    cpu.setIpl(best);
}

// ---------------------------------------------------------------------------
// key on / off: KYONEX applies KYONB of every slot at once
// ---------------------------------------------------------------------------
void Scsp::keyOnEx()
{
    for (int s = 0; s < 32; s++) {
        Slot& sl = slot_[s];
        bool kb = (sreg(s, 0) & 0x0800) != 0;
        if (kb && !sl.on) {
            static const bool lg = std::getenv("PC2_KEYLOG") != nullptr;
            if (lg) std::fprintf(stderr, "[key t%.2f] s%d SA=%05X LSA=%04X LEA=%04X r0=%04X r8=%04X rA=%04X rC=%04X r10=%04X rE=%04X r12=%04X r14=%04X r16=%04X\n",
                cpu.totalCycles / 11289600.0, s, (sreg(s,0)&0xF)<<16 | sreg(s,2), sreg(s,4), sreg(s,6), sreg(s,0), sreg(s,8), sreg(s,0xA), sreg(s,0xC), sreg(s,0xE), sreg(s,0x10), sreg(s,0x12), sreg(s,0x14), sreg(s,0x16));
            sl.on = true;
            sl.pos = 0; sl.backward = false; sl.passedLoop = false; sl.egFrac = 0;
            sl.eg = EG_ATTACK;
            sl.att = 0x3FF;
            int ar = sreg(s, 8) & 0x1F;
            if (ar == 0x1F || (sreg(s, 8) & 0x20)) sl.att = 0;     // instant attack / EGHOLD
            if (sreg(s, 0x12) & 0x8000) sl.lfoPhase = 0;
        } else if (!kb && sl.on) {
            sl.on = false;
            if (sl.eg != EG_OFF) sl.eg = EG_RELEASE;
        }
    }
}

int Scsp::egRate(int s, int r) const
{
    if (r == 0) return 0;
    int rate = 2 * r;
    int krs = (sreg(s, 0x0A) >> 10) & 0xF;
    if (krs != 0xF) {
        int oct = (sreg(s, 0x10) >> 11) & 0xF; if (oct & 8) oct -= 16;
        int ks = 2 * (krs + oct) + ((sreg(s, 0x10) >> 9) & 1);
        rate += ks;
    }
    return rate < 0 ? 0 : rate > 63 ? 63 : rate;
}

void Scsp::egStep(int s)
{
    Slot& sl = slot_[s];
    auto decay = [&](int r) {
        int rate = egRate(s, r);
        if (!rate) return;
        sl.egFrac += kEg.decay[rate];
        int n = (int)sl.egFrac; sl.egFrac -= n;
        sl.att += n; if (sl.att > 0x3FF) sl.att = 0x3FF;
    };
    switch (sl.eg) {
    case EG_ATTACK: {
        int rate = egRate(s, sreg(s, 8) & 0x1F);
        if (rate >= 62) sl.att = 0;
        else if (rate) {
            // exponential approach to full level, about 1/8 of the decay time
            sl.egFrac += (sl.att + 1) * kEg.attack[rate];
            int n = (int)sl.egFrac; sl.egFrac -= n;
            sl.att -= n; if (sl.att < 0) sl.att = 0;
        }
        bool lpslnk = (sreg(s, 0x0A) & 0x4000) != 0;
        if (sl.att == 0 && (!lpslnk || sl.passedLoop)) { sl.eg = EG_DECAY1; sl.egFrac = 0; }
        break; }
    case EG_DECAY1: {
        decay((sreg(s, 8) >> 6) & 0x1F);
        int dl = (sreg(s, 0x0A) >> 5) & 0x1F;
        if (sl.att >= (dl << 5)) { sl.eg = EG_DECAY2; sl.egFrac = 0; }
        break; }
    case EG_DECAY2:
        decay((sreg(s, 8) >> 11) & 0x1F);
        break;
    case EG_RELEASE:
        decay(sreg(s, 0x0A) & 0x1F);
        if (sl.att >= 0x3FF) sl.eg = EG_OFF;
        break;
    case EG_OFF: break;
    }
}

// ---------------------------------------------------------------------------
// one slot, one sample: returns the slot output after EG/TL/ALFO
// ---------------------------------------------------------------------------
int16_t Scsp::slotSample(int s)
{
    Slot& sl = slot_[s];
    if (sl.eg == EG_OFF) return 0;
    uint16_t r0 = sreg(s, 0);
    bool pcm8 = (r0 & 0x10) != 0;
    int lpctl = (r0 >> 5) & 3, ssctl = (r0 >> 7) & 3, sbctl = (r0 >> 9) & 3;
    uint32_t sa = ((uint32_t)(r0 & 0xF) << 16) | sreg(s, 2);
    uint32_t lsa = sreg(s, 4), lea = sreg(s, 6);
    uint32_t ramMask = (rawReg(0x400) & 0x200) ? 0xFFFFF : 0x7FFFF;
    if (ramMask >= ram_.size()) ramMask = (uint32_t)ram_.size() - 1;

    // LFO
    uint16_t lr = sreg(s, 0x12);
    int lfoWave = 0;            // 0..255
    if (!(lr & 0x8000)) sl.lfoPhase += kLfoStep.s[(lr >> 10) & 31];
    uint8_t ph = (uint8_t)(sl.lfoPhase >> 24);

    // pitch
    uint16_t pr = sreg(s, 0x10);
    int oct = (pr >> 11) & 0xF; if (oct & 8) oct -= 16;
    uint64_t step = (uint64_t)(1024 + (pr & 0x3FF)) << 8;       // 1.0 = 1 << 18
    step = oct >= 0 ? step << oct : step >> (-oct);
    int plfos = (lr >> 5) & 7;
    if (plfos) {
        int w;
        switch ((lr >> 8) & 3) {
        case 0: w = (int)ph - 128; break;                          // saw
        case 1: w = ph < 128 ? 127 : -128; break;                  // square
        case 2: w = ph < 128 ? (int)ph * 2 - 128 : 383 - (int)ph * 2; break;   // triangle
        default: w = (int)(noise_ & 0xFF) - 128; break;
        }
        step = (uint64_t)(step * kPlfo.f[plfos][w + 128]);
    }

    // FM modulation from the sound stack
    int32_t mod = 0;
    int mdl = (sreg(s, 0x0E) >> 12) & 0xF;
    if (mdl >= 5) {
        int x = (sreg(s, 0x0E) >> 6) & 0x3F, y = sreg(s, 0x0E) & 0x3F;
        int32_t smp = (stack_[(stackPos_ + x) & 63] + stack_[(stackPos_ + y) & 63]) / 2;
        mod = smp >> (16 - mdl);
    }

    auto fetch = [&](int32_t n) -> int32_t {
        if (ssctl == 1) return (int16_t)(noise_ & 0xFFFF);
        if (ssctl >= 2) return 0;
        int32_t v;
        if (pcm8) v = (int8_t)ram_[(sa + (uint32_t)n) & ramMask] << 8;
        else { uint32_t a = (sa + (uint32_t)n * 2) & ramMask & ~1u; v = (int16_t)(ram_[a] << 8 | ram_[a + 1]); }
        if (sbctl & 1) v ^= 0x7FFF;
        if (sbctl & 2) v ^= 0x8000;
        return (int16_t)v;
    };
    int32_t ipos = (int32_t)(sl.pos >> 18);
    int32_t frac = (int32_t)(sl.pos & 0x3FFFF);
    int32_t s0 = fetch(ipos + mod);
    int32_t s1 = 0;
    // the SCSP plays the sample at the integer position (no interpolation);
    // the spectrum then matches the reference recordings
    (void)s1; (void)frac;
    int32_t smp = s0;

    // advance and loop
    if (!sl.backward) sl.pos += step; else sl.pos = sl.pos > step ? sl.pos - step : 0;
    ipos = (int32_t)(sl.pos >> 18);
    if (ipos >= (int32_t)lsa) sl.passedLoop = true;
    uint64_t len = (uint64_t)(lea > lsa ? lea - lsa : 1) << 18;
    if (!sl.backward && ipos > (int32_t)lea) {
        switch (lpctl) {
        case 0: sl.eg = EG_OFF; sl.on = sl.on; break;            // one shot: the slot stops
        case 1: sl.pos -= len; break;
        case 2: sl.backward = true; sl.pos = (uint64_t)lea << 18; break;
        case 3: sl.backward = true; sl.pos = ((uint64_t)lea << 18) * 2 - sl.pos; break;
        }
    } else if (sl.backward && ipos < (int32_t)lsa) {
        if (lpctl == 3) { sl.backward = false; sl.pos = ((uint64_t)lsa << 18) * 2 - sl.pos; }
        else sl.pos += len;
    }

    egStep(s);

    // level
    uint16_t tr = sreg(s, 0x0C);
    if (tr & 0x100) return (int16_t)smp;                          // SDIR: bypass EG/TL/ALFO
    int att = sl.att + ((tr & 0xFF) << 2);
    int alfos = lr & 7;
    if (alfos) {
        int w;
        switch ((lr >> 3) & 3) {
        case 0: w = ph; break;
        case 1: w = ph < 128 ? 255 : 0; break;
        case 2: w = ph < 128 ? ph * 2 : 511 - ph * 2; break;
        default: w = noise_ & 0xFF; break;
        }
        lfoWave = w;
        att += (lfoWave * (2 << alfos)) >> 8;
    }
    if (att >= 0x3FF) return 0;
    return (int16_t)(((int64_t)smp * kGain.g[att]) >> 16);
}

// ---------------------------------------------------------------------------
// DSP: 128-step microprogram run once per sample
// ---------------------------------------------------------------------------
void Scsp::runDsp()
{
    std::memset(efreg_, 0, sizeof efreg_);
    uint32_t rbl = (rawReg(0x402) >> 7) & 3, rbp = rawReg(0x402) & 0x7F;
    uint32_t ringMask = (0x2000u << rbl) - 1;
    if (progDirty_) {
        prog_.clear();
        for (int st = 0; st < 128; st++) {
            uint32_t base = 0x800 + st * 8;
            DspStep d{ rawReg(base), rawReg(base + 2), rawReg(base + 4), rawReg(base + 6) };
            if (d.w0 | d.w1 | d.w2 | d.w3) prog_.push_back(d);
        }
        progDirty_ = false;
    }
    if (prog_.empty()) { dec_--; std::memset(mixs_, 0, sizeof mixs_); return; }
    int64_t acc = 0;
    int32_t shifted = 0, yReg = 0, frcReg = 0, adrsReg = 0, memVal = 0;
    for (const DspStep& d : prog_) {
        uint16_t w0 = d.w0, w1 = d.w1, w2 = d.w2, w3 = d.w3;
        int tra = (w0 >> 8) & 0x7F, twt = (w0 >> 7) & 1, twa = w0 & 0x7F;
        int xsel = (w1 >> 15) & 1, ysel = (w1 >> 13) & 3, ira = (w1 >> 6) & 0x3F, iwt = (w1 >> 5) & 1, iwa = w1 & 0x1F;
        int table = (w2 >> 15) & 1, mwt = (w2 >> 14) & 1, mrd = (w2 >> 13) & 1, ewt = (w2 >> 12) & 1, ewa = (w2 >> 8) & 0xF;
        int adrl = (w2 >> 7) & 1, frcl = (w2 >> 6) & 1, shift = (w2 >> 4) & 3, yrl = (w2 >> 3) & 1;
        int negb = (w2 >> 2) & 1, zero = (w2 >> 1) & 1, bsel = w2 & 1;
        int nofl = (w3 >> 15) & 1, coef = (w3 >> 9) & 0x3F, masa = (w3 >> 2) & 0x1F, adreb = (w3 >> 1) & 1, nxadr = w3 & 1;

        int32_t inputs;
        if (ira < 0x20) inputs = mems_[ira];
        else if (ira < 0x30) inputs = wrap24((int64_t)mixs_[ira - 0x20] << 4);
        else inputs = 0;                                             // EXTS (no CD audio on ST-V)

        if (iwt) mems_[iwa] = memVal;

        int32_t b = 0;
        if (!zero) {
            b = bsel ? wrap24(acc) : temp_[(tra + dec_) & 0x7F];
            if (negb) b = -b;
        }
        int32_t x = xsel ? inputs : temp_[(tra + dec_) & 0x7F];
        int32_t y;
        switch (ysel) {
        case 0: y = frcReg; break;
        case 1: y = (int16_t)rawReg(0x700 + coef * 2) >> 3; break;
        case 2: y = (yReg >> 11) & 0x1FFF; if (y & 0x1000) y -= 0x2000; break;
        default: y = (yReg >> 4) & 0xFFF; break;
        }
        if (yrl) yReg = inputs;

        switch (shift) {
        case 0: shifted = clamp24(acc); break;
        case 1: shifted = clamp24(acc * 2); break;
        case 2: shifted = wrap24(acc * 2); break;
        default: shifted = wrap24(acc); break;
        }
        acc = (((int64_t)x * y) >> 12) + b;

        if (twt) temp_[(twa + dec_) & 0x7F] = shifted;
        if (frcl) frcReg = shift == 3 ? (shifted & 0xFFF) : ((shifted >> 11) & 0x1FFF);

        if (mrd || mwt) {
            uint32_t addr = rawReg(0x780 + masa * 2);
            if (!table) addr += dec_;
            if (adreb) addr += adrsReg & 0xFFF;
            if (nxadr) addr++;
            addr = table ? (addr & 0xFFFF) : (addr & ringMask);
            addr = ((addr + (rbp << 12)) * 2) & 0x7FFFE;
            if (mrd) {
                uint16_t wv = (uint16_t)(ram_[addr] << 8 | ram_[addr + 1]);
                memVal = nofl ? wrap24((int32_t)wv << 8) : floatDecode(wv);
            }
            if (mwt) {
                uint16_t wv = nofl ? (uint16_t)(shifted >> 8) : floatEncode(shifted);
                ram_[addr] = (uint8_t)(wv >> 8); ram_[addr + 1] = (uint8_t)wv;
            }
        }
        if (adrl) adrsReg = shift == 3 ? ((shifted >> 12) & 0xFFF) : ((inputs >> 16) & 0xFFF);
        if (ewt) efreg_[ewa] += shifted >> 8;
    }
    dec_--;
    std::memset(mixs_, 0, sizeof mixs_);
}

// ---------------------------------------------------------------------------
// one output sample
// ---------------------------------------------------------------------------
void Scsp::sampleOut(int32_t& outL, int32_t& outR)
{
    int64_t l = 0, r = 0;
    static const struct PanTable { int32_t g[16]; PanTable() { for (int i = 0; i < 15; i++) g[i] = (int32_t)std::lround(65536.0 * std::pow(2.0, -i / 2.0)); g[15] = 0; } } kPan;
    auto pan = [](int32_t v, int p, int64_t& L, int64_t& R) {
        int32_t att = (int32_t)(((int64_t)v * kPan.g[p & 0xF]) >> 16);
        if (p & 0x10) { L += att; R += v; } else { L += v; R += att; }
    };
    noise_ = noise_ * 1103515245u + 12345u;
    for (int s = 0; s < 32; s++) {
        int16_t v = slotSample(s);
        stack_[stackPos_] = v;
        stackPos_ = (stackPos_ + 1) & 63;
        if (!v) continue;
        uint16_t mx = sreg(s, 0x14), dr = sreg(s, 0x16);
        int imxl = mx & 7;
        if (imxl) mixs_[(mx >> 3) & 0xF] += v >> (7 - imxl);
        int disdl = (dr >> 13) & 7;
        if (disdl) pan(v >> (7 - disdl), (dr >> 8) & 0x1F, l, r);
    }
    runDsp();
    for (int i = 0; i < 16; i++) {
        if (!efreg_[i]) continue;
        uint16_t dr = sreg(i, 0x16);
        int efsdl = (dr >> 5) & 7;
        if (efsdl) pan(clamp16(efreg_[i]) >> (7 - efsdl), dr & 0x1F, l, r);
    }
    int mvol = rawReg(0x400) & 0xF;
    if (!mvol) { outL = outR = 0; return; }
    static const struct MvolTable { int32_t g[16]; MvolTable() { for (int i = 0; i < 16; i++) g[i] = (int32_t)std::lround(65536.0 * std::pow(2.0, -(15 - i) / 2.0)); } } kMvol;
    outL = (int32_t)((l * kMvol.g[mvol]) >> 16); outR = (int32_t)((r * kMvol.g[mvol]) >> 16);
}

void Scsp::tickSamples(int samples)
{
    for (int n = 0; n < samples; n++) {
        for (int t = 0; t < 3; t++) {
            int pre = (rawReg(0x418 + t * 2) >> 8) & 7;
            if (++timerPre_[t] >= (1 << pre)) {
                timerPre_[t] = 0;
                if (++timerCnt_[t] > 0xFF) { timerCnt_[t] = 0; raise(6 + t); }
            }
        }
        int32_t l = 0, r = 0;
        if (generate) sampleOut(l, r);
        out.push_back(clamp16(l));
        out.push_back(clamp16(r));
    }
    if (samples > 0) raise(10);                        // sample-rate interrupt
    if (out.size() > 44100 * 2 * 2) out.erase(out.begin(), out.begin() + (out.size() - 44100 * 2));   // nobody reads
}

uint16_t Scsp::regRead16(uint32_t off)
{
    off &= 0xFFE;
    switch (off) {
    case 0x408: {                                  // slot monitor for MSLC
        int s = (rawReg(0x408) >> 11) & 31;
        const Slot& sl = slot_[s];
        int ca = (int)((sl.pos >> 18) >> 12) & 0xF;
        int sgc = sl.eg == EG_OFF ? 3 : sl.eg == EG_ATTACK ? 0 : sl.eg == EG_RELEASE ? 3 : sl.eg == EG_DECAY1 ? 1 : 2;
        return (uint16_t)((rawReg(0x408) & 0xF800) | ca << 7 | sgc << 5 | ((sl.att >> 5) & 0x1F));
    }
    case 0x418: case 0x41A: case 0x41C: {
        int t = (off - 0x418) / 2;
        return (uint16_t)((rawReg(off) & 0x0700) | (timerCnt_[t] & 0xFF));
    }
    case 0x41E: return scieb_;
    case 0x420: return scipd_;
    case 0x422: return 0;
    case 0x424: return scilv_[0];
    case 0x426: return scilv_[1];
    case 0x428: return scilv_[2];
    case 0x42A: return mcieb_;
    case 0x42C: return mcipd_;
    case 0x42E: return 0;
    default:
        if (off >= 0xEC0 && off < 0xEE0) return (uint16_t)efreg_[(off - 0xEC0) / 2];
        return rawReg(off);
    }
}

void Scsp::regWrite16(uint32_t off, uint16_t v, uint16_t mask)
{
    off &= 0xFFE;
    uint16_t cur = off < 0x400 ? rawReg(off) : regRead16(off);
    uint16_t nv = (uint16_t)((cur & ~mask) | (v & mask));
    bool kyonex = false;
    if (off < 0x400 && (off & 0x1E) == 0) {
        kyonex = (nv & 0x1000) != 0;
        nv &= (uint16_t)~0x1000;
    }
    switch (off) {
    case 0x418: case 0x41A: case 0x41C: {
        int t = (off - 0x418) / 2;
        if (mask & 0x00FF) timerCnt_[t] = nv & 0xFF;
        break; }
    case 0x41E: scieb_ = nv & 0x7FF; updateIpl(); break;
    case 0x420: if (v & mask & 0x20) { scipd_ |= 0x20; updateIpl(); } break;   // software interrupt to sound CPU
    case 0x422: scipd_ &= (uint16_t)~(v & mask); updateIpl(); break;
    case 0x424: scilv_[0] = nv & 0xFF; updateIpl(); break;
    case 0x426: scilv_[1] = nv & 0xFF; updateIpl(); break;
    case 0x428: scilv_[2] = nv & 0xFF; updateIpl(); break;
    case 0x42A: mcieb_ = nv & 0x7FF; break;
    case 0x42C: if (v & mask & 0x20) mcipd_ |= 0x20; break;                     // software interrupt to main CPU
    case 0x42E: mcipd_ &= (uint16_t)~(v & mask); break;
    }
    regs_[off] = (uint8_t)(nv >> 8);
    regs_[off + 1] = (uint8_t)nv;
    if (off >= 0x800 && off < 0xC00) progDirty_ = true;
    if (kyonex) keyOnEx();
}

// ---- 68000 view: 0x000000-0x0FFFFF sound RAM (512KB mirrored), 0x100000 regs
uint8_t Scsp::read8(uint32_t a)
{
    if (a < 0x100000) return ram_[a & 0x7FFFF];
    if (a < 0x101000) { uint16_t v = regRead16(a & 0xFFE); return (a & 1) ? (uint8_t)v : (uint8_t)(v >> 8); }
    return 0;
}
uint16_t Scsp::read16(uint32_t a)
{
    if (a < 0x100000) { uint32_t o = a & 0x7FFFE; return (uint16_t)(ram_[o] << 8 | ram_[o + 1]); }
    if (a < 0x101000) return regRead16(a & 0xFFE);
    return 0;
}
void Scsp::write8(uint32_t a, uint8_t v)
{
    writes68k++;
    if (a < 0x100000) { ram_[a & 0x7FFFF] = v; return; }
    if (a < 0x101000) {
        if (a & 1) regWrite16(a & 0xFFE, v, 0x00FF);
        else regWrite16(a & 0xFFE, (uint16_t)(v << 8), 0xFF00);
    }
}
void Scsp::write16(uint32_t a, uint16_t v)
{
    writes68k++;
    if (a < 0x100000) { uint32_t o = a & 0x7FFFE; ram_[o] = (uint8_t)(v >> 8); ram_[o + 1] = (uint8_t)v; return; }
    if (a < 0x101000) regWrite16(a & 0xFFE, v);
}

} // namespace pc2
