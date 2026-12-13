// PrintClubEmu2 - Print Club 2 (ST-V) cartridge catalogue
// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Imaha486
//
// Generated table. The dump file names, load offsets, sizes and CRC32 values
// are the identifiers commonly used for these cartridges (they match the
// ROM catalogue published by the MAME project, stv.cpp), so ZIP sets made
// for other emulators load as they are. Only these factual identifiers are
// listed here; no program code is taken from anywhere.
#include "gamelist.h"
#include <cstring>

namespace pc2 {

static const RomFile f_nclubv2[] = {
    {"nclubv2.ic22", 0x0200000, 0x200000, 0x7e81676d},
    {"nclubv2.ic24", 0x0600000, 0x200000, 0x1b7637de},
    {"nclubv2.ic26", 0x0A00000, 0x200000, 0x630be99d},
    {"nclubv2.ic28", 0x0E00000, 0x200000, 0x1a3ca5e2},
};
static const RomFile f_pclub2[] = {
    {"pclub2_ic22", 0x0200000, 0x200000, 0xd2ceade7},
    {"pclub2_ic24", 0x0400000, 0x200000, 0x0e968c2d},
    {"pclub2_ic26", 0x0600000, 0x200000, 0xab51da70},
    {"pclub2_ic28", 0x0800000, 0x200000, 0x3a654b2a},
    {"pclub2_ic30", 0x0A00000, 0x200000, 0x8d89877e},
};
static const RomFile f_pclub2v3[] = {
    {"pclub2v3_ic22", 0x0200000, 0x200000, 0xf88347aa},
    {"pclub2v3_ic24", 0x0400000, 0x200000, 0xb5871198},
    {"pclub2v3_ic26", 0x0600000, 0x200000, 0xd97034ed},
    {"pclub2v3_ic28", 0x0800000, 0x200000, 0xf1421506},
    {"pclub2v3_ic30", 0x0A00000, 0x200000, 0x8d89877e},
};
static const RomFile f_pclubpok[] = {
    {"pclubpok_ic22", 0x0200000, 0x200000, 0x48ab8371},
    {"pclubpok_ic24", 0x0400000, 0x200000, 0x9915faea},
    {"pclubpok_ic26", 0x0600000, 0x200000, 0x054ad120},
    {"pclubpok_ic28", 0x0800000, 0x200000, 0x3a654b2a},
    {"pclubpok_ic30", 0x0A00000, 0x200000, 0x98747bef},
};
static const RomFile f_pclub2fc[] = {
    {"pclub2fc_ic22", 0x0200000, 0x200000, 0x109c61a5},
    {"pclub2fc_ic24", 0x0400000, 0x200000, 0x0ccc5538},
    {"pclub2fc_ic26", 0x0600000, 0x200000, 0x8d89877e},
    {"pclub2fc_ic28", 0x0800000, 0x200000, 0xff9643ca},
    {"pclub2fc_ic30", 0x0A00000, 0x200000, 0x03b9eacf},
};
static const RomFile f_pclub2pf[] = {
    {"pclb2puf.ic22", 0x0200000, 0x200000, 0xa14282f2},
    {"pclb2puf.ic24", 0x0400000, 0x200000, 0x4fb4dc74},
    {"pclb2puf.ic26", 0x0600000, 0x200000, 0xd20bbfb5},
    {"pclb2puf.ic28", 0x0800000, 0x200000, 0xda658ae9},
    {"pclb2puf.ic30", 0x0A00000, 0x200000, 0xcafc0e6b},
};
static const RomFile f_pclub2mb[] = {
    {"ic22.bin", 0x0200000, 0x200000, 0xd16683a9},
    {"ic24.bin", 0x0400000, 0x200000, 0x67eba65e},
    {"ic26.bin", 0x0600000, 0x200000, 0x05f5e4ff},
    {"ic28.bin", 0x0800000, 0x200000, 0xb7fcaa7c},
    {"ic30.bin", 0x0A00000, 0x200000, 0x7de3ee3c},
};
static const RomFile f_pclub2pe[] = {
    {"pclb2psi_ic22", 0x0200000, 0x200000, 0xcaadc660},
    {"pclb2psi_ic24", 0x0400000, 0x200000, 0xece82698},
    {"pclb2psi_ic26", 0x0600000, 0x200000, 0xc8a1e335},
    {"pclb2psi_ic28", 0x0800000, 0x200000, 0x52f09627},
    {"pclb2psi_ic30", 0x0A00000, 0x200000, 0x03b9eacf},
};
static const RomFile f_pclub2wb[] = {
    {"pclb2wb_ic22", 0x0200000, 0x200000, 0x12245be7},
    {"pclb2wb_ic24", 0x0400000, 0x200000, 0xe5d6e11e},
    {"pclb2wb_ic26", 0x0600000, 0x200000, 0x7ee066f0},
    {"pclb2wb_ic28", 0x0800000, 0x200000, 0x9ed59513},
    {"pclb2wb_ic30", 0x0A00000, 0x200000, 0x00a0c702},
};
static const RomFile f_pclb2elk[] = {
    {"pclb2elk_ic22", 0x0200000, 0x200000, 0x2faed82a},
    {"pclb2elk_ic24", 0x0400000, 0x200000, 0x9cacfb7b},
    {"pclb2elk_ic26", 0x0600000, 0x200000, 0x533a189e},
    {"pclb2elk_ic28", 0x0800000, 0x200000, 0x1f0c9113},
    {"pclb2elk_ic30", 0x0A00000, 0x200000, 0x0e188b8c},
};
static const RomFile f_pckobe99[] = {
    {"ic22.bin", 0x0200000, 0x200000, 0x670296eb},
    {"ic24.bin", 0x0400000, 0x200000, 0xc2139f62},
    {"ic26.bin", 0x0600000, 0x200000, 0x17e3efd0},
    {"ic28.bin", 0x0800000, 0x200000, 0xa52f99f6},
    {"ic30.bin", 0x0A00000, 0x200000, 0xf1b7e3d5},
    {"ic32.bin", 0x0C00000, 0x200000, 0x76f6efaa},
    {"ic34.bin", 0x0E00000, 0x200000, 0x894c63f9},
    {"ic36.bin", 0x1000000, 0x200000, 0x078694c3},
};
static const RomFile f_pclub2bb[] = {
    {"lh28f016sut-10.ic22", 0x0200000, 0x200000, 0x525d9690},
    {"lh28f016sut-10.ic24", 0x0400000, 0x200000, 0x8bde60c5},
    {"lh28f016sut-10.ic26", 0x0600000, 0x200000, 0xc057b121},
    {"lh28f016sut-10.ic28", 0x0800000, 0x200000, 0x5ca801e6},
    {"lh28f016sut-10.ic30", 0x0A00000, 0x200000, 0x03b9eacf},
};
static const RomFile f_pclub2bu[] = {
    {"lh28f016sut-10.ic22", 0x0200000, 0x200000, 0x869d7837},
    {"lh28f016sut-10.ic24", 0x0400000, 0x200000, 0x7bdd8e08},
    {"lh28f016sut-10.ic26", 0x0600000, 0x200000, 0x4086c7ed},
    {"lh28f016sut-10.ic28", 0x0800000, 0x200000, 0x5ca801e6},
    {"lh28f016sut-10.ic30", 0x0A00000, 0x200000, 0x03b9eacf},
};
static const RomFile f_pclub2ev[] = {
    {"lh28f016sut-10.ic22", 0x0200000, 0x200000, 0xe6001adf},
    {"lh28f016sut-10.ic24", 0x0400000, 0x200000, 0x255b3cd2},
    {"lh28f016sut-10.ic26", 0x0600000, 0x200000, 0x64ac47ba},
    {"lh28f016sut-10.ic28", 0x0800000, 0x200000, 0xff9643ca},
    {"lh28f016sut-10.ic30", 0x0A00000, 0x200000, 0x03b9eacf},
};
static const RomFile f_pclub2ts[] = {
    {"lh28f016sut-10.ic22", 0x0200000, 0x200000, 0xa8fef41b},
    {"lh28f016sut-10.ic24", 0x0400000, 0x200000, 0x5f550c41},
    {"lh28f016sut-10.ic26", 0x0600000, 0x200000, 0xb26d9dba},
    {"lh28f016sut-10.ic28", 0x0800000, 0x200000, 0x4b9df566},
    {"lh28f016sut-10.ic30", 0x0A00000, 0x200000, 0x03b9eacf},
    {"lh28f016sut-10.ic32", 0x0C00000, 0x200000, 0x3438c564},
    {"lh28f016sut-10.ic34", 0x0E00000, 0x200000, 0x8d89877e},
    {"lh28f016sut-10.ic36", 0x1000000, 0x200000, 0x8d89877e},
};
static const RomFile f_pclub26w[] = {
    {"pclbvol6w_ic22", 0x0200000, 0x200000, 0x72aa320c},
    {"pclbvol6w_ic24", 0x0400000, 0x200000, 0xd98371e2},
    {"pclbvol6w_ic26", 0x0600000, 0x200000, 0xe6bbe3a5},
    {"pclbvol6w_ic28", 0x0800000, 0x200000, 0x3c330c9b},
    {"pclbvol6w_ic30", 0x0A00000, 0x200000, 0x67646090},
};
static const RomFile f_pclub26wa[] = {
    {"ic22.bin", 0x0200000, 0x200000, 0xa88e117d},
    {"ic24.bin", 0x0400000, 0x200000, 0xd98371e2},
    {"ic26.bin", 0x0600000, 0x200000, 0xd0412c8d},
    {"ic28.bin", 0x0800000, 0x200000, 0x3c330c9b},
    {"ic30.bin", 0x0A00000, 0x200000, 0x00a0c702},
};
static const RomFile f_pclub27s[] = {
    {"pclub2v7.ic22", 0x0200000, 0x200000, 0x44c8ab27},
    {"pclub2v7.ic24", 0x0400000, 0x200000, 0x24818437},
    {"pclub2v7.ic26", 0x0600000, 0x200000, 0x076c1d44},
    {"pclub2v7.ic28", 0x0800000, 0x200000, 0xff9643ca},
    {"pclub2v7.ic30", 0x0A00000, 0x200000, 0x03b9eacf},
};
static const RomFile f_prc28su[] = {
    {"u22.bin", 0x0200000, 0x200000, 0xb78cf122},
    {"u24.bin", 0x0400000, 0x200000, 0xaca05d29},
    {"u26.bin", 0x0600000, 0x200000, 0x5591f6e2},
    {"u28.bin", 0x0800000, 0x200000, 0x0899889b},
    {"u30.bin", 0x0A00000, 0x200000, 0x03b9eacf},
    {"u32.bin", 0x0C00000, 0x200000, 0x5dc1f4d7},
    {"u34.bin", 0x0E00000, 0x200000, 0x0222734a},
    {"u36.bin", 0x1000000, 0x200000, 0x57c30e0f},
};
static const RomFile f_prc29au[] = {
    {"ic22.bin", 0x0200000, 0x200000, 0xb7a9bfa4},
    {"ic24.bin", 0x0400000, 0x200000, 0x91f36785},
    {"ic26.bin", 0x0600000, 0x200000, 0x4c1b8823},
    {"ic28.bin", 0x0800000, 0x200000, 0x594d200f},
    {"ic30.bin", 0x0A00000, 0x200000, 0x03b9eacf},
    {"ic32.bin", 0x0C00000, 0x200000, 0x76f6efaa},
    {"ic34.bin", 0x0E00000, 0x200000, 0x894c63f9},
    {"ic36.bin", 0x1000000, 0x200000, 0x524a1c4e},
};
static const RomFile f_prc297wi[] = {
    {"prc297wi_ic22", 0x0200000, 0x200000, 0x589f6705},
    {"prc297wi_ic24", 0x0400000, 0x200000, 0x4bd706d1},
    {"prc297wi_ic26", 0x0600000, 0x200000, 0x417e182a},
    {"prc297wi_ic28", 0x0800000, 0x200000, 0x73da594e},
    {"prc297wi_ic30", 0x0A00000, 0x200000, 0x03b9eacf},
    {"prc297wi_ic32", 0x0C00000, 0x200000, 0x20437e93},
    {"prc297wi_ic34", 0x0E00000, 0x200000, 0x9639b003},
    {"prc297wi_ic36", 0x1000000, 0x200000, 0xdd1b57b6},
    {"prc297wi_ic23", 0x1200000, 0x200000, 0xe3d9d12b},
    {"prc297wi_ic25", 0x1400000, 0x200000, 0x71238374},
    {"prc297wi_ic27", 0x1600000, 0x200000, 0x7485a9a2},
};
static const RomFile f_prc297wia[] = {
    {"pclb297w_ic22_alt", 0x0200000, 0x200000, 0x1feb3bfe},
    {"prc297wi_ic24", 0x0400000, 0x200000, 0x4bd706d1},
    {"prc297wi_ic26", 0x0600000, 0x200000, 0x417e182a},
    {"prc297wi_ic28", 0x0800000, 0x200000, 0x73da594e},
    {"prc297wi_ic30", 0x0A00000, 0x200000, 0x03b9eacf},
    {"prc297wi_ic32", 0x0C00000, 0x200000, 0x20437e93},
    {"prc297wi_ic34", 0x0E00000, 0x200000, 0x9639b003},
    {"prc297wi_ic36", 0x1000000, 0x200000, 0xdd1b57b6},
    {"prc297wi_ic23", 0x1200000, 0x200000, 0xe3d9d12b},
    {"prc297wi_ic25", 0x1400000, 0x200000, 0x71238374},
    {"prc297wi_ic27", 0x1600000, 0x200000, 0x7485a9a2},
};
static const RomFile f_prc298sp[] = {
    {"prc298sp_ic22", 0x0200000, 0x200000, 0xcb0ec98a},
    {"prc298sp_ic24", 0x0400000, 0x200000, 0x645e7e24},
    {"prc298sp_ic26", 0x0600000, 0x200000, 0x9d3ad85d},
    {"prc298sp_ic28", 0x0800000, 0x200000, 0x877e73cc},
    {"prc298sp_ic30", 0x0A00000, 0x200000, 0x03b9eacf},
    {"prc298sp_ic32", 0x0C00000, 0x200000, 0x62c10626},
    {"prc298sp_ic34", 0x0E00000, 0x200000, 0x8d89877e},
    {"prc298sp_ic36", 0x1000000, 0x200000, 0x8d89877e},
};
static const RomFile f_prc298su[] = {
    {"pclb298s_ic22", 0x0200000, 0x200000, 0x9720fe7a},
    {"pclb298s_ic24", 0x0400000, 0x200000, 0x380496dc},
    {"pclb298s_ic26", 0x0600000, 0x200000, 0x42622126},
    {"pclb298s_ic28", 0x0800000, 0x200000, 0xc03e861a},
    {"pclb298s_ic30", 0x0A00000, 0x200000, 0x01844b12},
};
static const RomFile f_prc298au[] = {
    {"prc298au_ic22", 0x0200000, 0x200000, 0x21a995ce},
    {"prc298au_ic24", 0x0400000, 0x200000, 0x94540f39},
    {"prc298au_ic26", 0x0600000, 0x200000, 0x8b22c41f},
    {"prc298au_ic28", 0x0800000, 0x200000, 0xbf68cec0},
    {"prc298au_ic30", 0x0A00000, 0x200000, 0xae276c06},
    {"prc298au_ic32", 0x0C00000, 0x200000, 0xa3fb81f5},
    {"prc298au_ic34", 0x0E00000, 0x200000, 0x04200dc9},
    {"prc298au_ic36", 0x1000000, 0x200000, 0x9a4109e5},
};
static const RomFile f_pclub2sr[] = {
    {"lh28f016sut-10.ic22", 0x0200000, 0x200000, 0x83bc85e3},
    {"lh28f016sut-10.ic24", 0x0400000, 0x200000, 0x35721f04},
    {"lh28f016sut-10.ic26", 0x0600000, 0x200000, 0x1b621078},
    {"lh28f016sut-10.ic28", 0x0800000, 0x200000, 0x295970fc},
    {"lh28f016sut-10.ic30", 0x0A00000, 0x200000, 0x2cc5a926},
};
static const RomFile f_pclub2lc[] = {
    {"lh28f016sut-10.ic22", 0x0200000, 0x200000, 0xa86f1ee5},
    {"lh28f016sut-10.ic24", 0x0400000, 0x200000, 0xc15fd4d6},
    {"lh28f016sut-10.ic26", 0x0600000, 0x200000, 0x71267925},
    {"lh28f016sut-10.ic28", 0x0800000, 0x200000, 0xc92f8a94},
    {"lh28f016sut-10.ic30", 0x0A00000, 0x200000, 0xa6eb45e0},
    {"lh28f016sut-10.ic32", 0x0C00000, 0x200000, 0x3438c564},
    {"lh28f016sut-10.ic34", 0x0E00000, 0x200000, 0x8d89877e},
    {"lh28f016sut-10.ic36", 0x1000000, 0x200000, 0x8d89877e},
};
static const RomFile f_prc2ksu[] = {
    {"ic22.bin", 0x0200000, 0x200000, 0x4b3de7df},
    {"ic24.bin", 0x0400000, 0x200000, 0x02da49b7},
    {"ic26.bin", 0x0600000, 0x200000, 0xa431d614},
    {"ic28.bin", 0x0800000, 0x200000, 0xc0fba1a5},
    {"ic30.bin", 0x0A00000, 0x200000, 0x0811d0e4},
};
static const RomFile f_pclubor[] = {
    {"pclubor_ic22", 0x0200000, 0x200000, 0xb25072f7},
    {"pclubor_ic24", 0x0400000, 0x200000, 0xa4863a0e},
    {"pclubor_ic26", 0x0600000, 0x200000, 0x7f55baf7},
    {"pclubor_ic28", 0x0800000, 0x200000, 0xcafd2a7d},
    {"pclubor_ic30", 0x0A00000, 0x200000, 0xccf6f885},
    {"pclubor_ic32", 0x0C00000, 0x200000, 0x62e6d1e1},
    {"pclubor_ic34", 0x0E00000, 0x200000, 0x19cdd167},
    {"pclubor_ic36", 0x1000000, 0x200000, 0x9a4109e5},
};
static const RomFile f_pclubol[] = {
    {"pclubol_ic22", 0x0200000, 0x200000, 0x668b1049},
    {"pclubol_ic24", 0x0400000, 0x200000, 0x35721f04},
    {"pclubol_ic26", 0x0600000, 0x200000, 0x17b3cc4b},
    {"pclubol_ic28", 0x0800000, 0x200000, 0x7cfaa530},
    {"pclubol_ic30", 0x0A00000, 0x200000, 0xe1dd7854},
    {"pclubol_ic32", 0x0C00000, 0x200000, 0xf0a3ded7},
    {"pclubol_ic34", 0x0E00000, 0x200000, 0x53aa9821},
    {"pclubol_ic36", 0x1000000, 0x200000, 0x9a4109e5},
};
static const RomFile f_pclub2kc[] = {
    {"pclub2kc_ic22", 0x0200000, 0x200000, 0x9eb4cfd7},
    {"pclub2kc_ic24", 0x0400000, 0x200000, 0xcf3b4080},
    {"pclub2kc_ic26", 0x0600000, 0x200000, 0xdbdcb1d7},
    {"pclub2kc_ic28", 0x0800000, 0x200000, 0x3c330c9b},
    {"pclub2kc_ic30", 0x0A00000, 0x200000, 0x00a0c702},
};
static const RomFile f_pclubyo[] = {
    {"pclbyov1.ic22", 0x0200000, 0x200000, 0x769468d1},
    {"pclbyov1.ic24", 0x0400000, 0x200000, 0xb25885bf},
    {"pclbyov1.ic26", 0x0600000, 0x200000, 0xcefc697f},
    {"pclbyov1.ic28", 0x0800000, 0x200000, 0x3c330c9b},
    {"pclbyov1.ic30", 0x0A00000, 0x200000, 0x00a0c702},
};
static const RomFile f_pclubyo2[] = {
    {"pclbyov2.ic22", 0x0200000, 0x200000, 0x719a4d27},
    {"pclbyov2.ic24", 0x0400000, 0x200000, 0x790dc7b5},
    {"pclbyov2.ic26", 0x0600000, 0x200000, 0x12ae1606},
    {"pclbyov2.ic28", 0x0800000, 0x200000, 0xff9643ca},
    {"pclbyov2.ic30", 0x0A00000, 0x200000, 0x03b9eacf},
};
static const RomFile f_pclove[] = {
    {"pclblove.ic22", 0x0200000, 0x200000, 0x8cd25a0f},
    {"pclblove.ic24", 0x0400000, 0x200000, 0x85583e2c},
    {"pclblove.ic26", 0x0600000, 0x200000, 0x7efcabcc},
    {"pclblove.ic28", 0x0800000, 0x200000, 0xa1336da7},
    {"pclblove.ic30", 0x0A00000, 0x200000, 0xec5b5e28},
    {"pclblove.ic32", 0x0C00000, 0x200000, 0x9a4109e5},
};
static const RomFile f_pclove2[] = {
    {"ic22", 0x0200000, 0x200000, 0xd7d968d6},
    {"ic24", 0x0400000, 0x200000, 0x9c9b7e57},
    {"ic26", 0x0600000, 0x200000, 0x55eb859f},
    {"ic28", 0x0800000, 0x200000, 0x463604a6},
    {"ic30", 0x0A00000, 0x200000, 0xec5b5e28},
    {"ic32", 0x0C00000, 0x200000, 0x9a4109e5},
};
static const RomFile f_pcpooh2[] = {
    {"ic22.bin", 0x0200000, 0x200000, 0x2cb33332},
    {"ic24.bin", 0x0400000, 0x200000, 0x3c6fc10f},
    {"ic26.bin", 0x0600000, 0x200000, 0xb891c7ab},
    {"ic28.bin", 0x0800000, 0x200000, 0x1a1c74cb},
    {"ic30.bin", 0x0A00000, 0x200000, 0xb7b6fc61},
};
static const RomFile f_pcpooh3[] = {
    {"ic22.bin", 0x0200000, 0x200000, 0xefc83c4f},
    {"ic24.bin", 0x0400000, 0x200000, 0xe8753d0d},
    {"ic26.bin", 0x0600000, 0x200000, 0xdaf1a0d4},
    {"ic28.bin", 0x0800000, 0x200000, 0x3c0f040f},
    {"ic30.bin", 0x0A00000, 0x200000, 0x6006d785},
};
static const RomFile f_pclubsc5[] = {
    {"pclub2_ic22", 0x0200000, 0x200000, 0xa0e5d77f},
    {"pclub2_ic24", 0x0400000, 0x200000, 0x6abf081f},
    {"pclub2_ic26", 0x0600000, 0x200000, 0x5118a889},
    {"pclub2_ic28", 0x0800000, 0x200000, 0xf29f1ec9},
    {"pclub2_ic30", 0x0A00000, 0x200000, 0xa6dc82c8},
    {"pclub2_ic32", 0x0C00000, 0x200000, 0xf29f1ec9},
};
static const RomFile f_pclubsc6[] = {
    {"ic22.bin", 0x0200000, 0x200000, 0x754890c3},
    {"ic24.bin", 0x0400000, 0x200000, 0x9830393b},
    {"ic26.bin", 0x0600000, 0x200000, 0x6bec2559},
    {"ic28.bin", 0x0800000, 0x200000, 0x79a159e6},
    {"ic30.bin", 0x0A00000, 0x200000, 0x6533f7fc},
    {"ic32.bin", 0x0C00000, 0x200000, 0x048876e3},
};
static const RomFile f_pclubnbc[] = {
    {"lh28f016sut-10.ic22", 0x0200000, 0x200000, 0xb0207086},
    {"lh28f016sut-10.ic24", 0x0400000, 0x200000, 0x1241ae77},
    {"lh28f016sut-10.ic26", 0x0600000, 0x200000, 0xd7ff1134},
    {"lh28f016sut-10.ic28", 0x0800000, 0x200000, 0xde38b841},
    {"lh28f016sut-10.ic30", 0x0A00000, 0x200000, 0x499edabf},
    {"lh28f016sut-10.ic32", 0x0C00000, 0x200000, 0x9a4109e5},
};

const GameInfo kGameList[] = {
    {"pclub2", nullptr, "Print Club 2 Standard Ver1 (U 970921 V1.000)", "1997", Region::USA, "pclub2.nv", 0x00d0f04e, true, f_pclub2, 5},
    {"pclub2v3", nullptr, "Print Club 2 Vol. 3 (U 990310 V1.000)", "1999", Region::USA, "pclub2v3.nv", 0xa8a2d30c, true, f_pclub2v3, 5},
    {"pclubpok", nullptr, "Print Club Pokemon B (U 991126 V1.000)", "1999", Region::USA, "pclubpok.nv", 0x4ba3f21a, true, f_pclubpok, 5},
    {"pclub2fc", nullptr, "Print Club 2 Felix The Cat (Rev. A) (J 970415 V1.100)", "1999", Region::Japan, "pclub2fc.nv", 0xc8082326, true, f_pclub2fc, 5},
    {"pclub2pf", nullptr, "Print Club 2 Puffy (J V1.100)", "1998", Region::Japan, "pclub2pf.nv", 0x447bb3bd, true, f_pclub2pf, 5},
    {"pclub2mb", nullptr, "Print Club 2 Mr. Bean (J 980325 V1.000)", "1998", Region::Japan, nullptr, 0, true, f_pclub2mb, 5},
    {"pclub2pe", nullptr, "Print Club 2 Pepsiman (J 970618 V1.100)", "1997", Region::Japan, "pclub2pe.nv", 0x447bb3bd, true, f_pclub2pe, 5},
    {"pclub2wb", nullptr, "Print Club 2 Warner Bros (J 970228 V1.000)", "1997", Region::Japan, "pclub2wb.nv", 0x0d442eec, true, f_pclub2wb, 5},
    {"pclb2elk", nullptr, "Print Club 2 Earth Limited Kobe (Print Club Custom) (J 970808 V1.000)", "1997", Region::Japan, "pclb2elk.nv", 0x54c7564f, true, f_pclb2elk, 5},
    {"pckobe99", nullptr, "Print Club 2 Kobe Luminaire '99 (Print Club Custom 3) (J 991203 V1.000)", "1997", Region::Japan, "eeprom", 0xdbe305a9, true, f_pckobe99, 8},
    {"pclub2bb", nullptr, "Print Club 2 Banpresto Bono Bono (J 970925 V1.000)", "1997", Region::Japan, nullptr, 0, true, f_pclub2bb, 5},
    {"pclub2bu", nullptr, "Print Club 2 Banpresto Ultraman (J 970604 V1.000)", "1997", Region::Japan, nullptr, 0, true, f_pclub2bu, 5},
    {"pclub2ev", nullptr, "Print Club 2 Evangelion (J 970319 V1.000)", "1997", Region::Japan, nullptr, 0, true, f_pclub2ev, 5},
    {"pclub2ts", nullptr, "Print Club 2 Tsubuyaki Shiro (J 970708 V1.100)", "1997", Region::Japan, nullptr, 0, true, f_pclub2ts, 8},
    {"pclub26w", nullptr, "Print Club 2 Vol. 6 Winter (J 961210 V1.000)", "1997", Region::Japan, "pclub26w.nv", 0x448f770d, true, f_pclub26w, 5},
    {"pclub26wa", "pclub26w", "Print Club 2 Vol. 6 Winter (J 970121 V1.200)", "1997", Region::Japan, "pclub26w.nv", 0x448f770d, true, f_pclub26wa, 5},
    {"pclub27s", nullptr, "Print Club 2 Vol. 7 Spring (J 970313 V1.100)", "1997", Region::Japan, "pclub27s.nv", 0xe58c7167, true, f_pclub27s, 5},
    {"prc28su", nullptr, "Print Club 2 Vol. 8 '97 Summer (J 970616 V1.100)", "1997", Region::Japan, "eeprom", 0x447bb3bd, true, f_prc28su, 8},
    {"prc29au", nullptr, "Print Club 2 Vol. 9 Autumn (J V1.100)", "1997", Region::Japan, "eeprom", 0x447bb3bd, true, f_prc29au, 8},
    {"prc297wi", nullptr, "Print Club 2 '97 Winter Ver (J 971017 V1.100, set 1)", "1997", Region::Japan, "eeprom", 0x9ba58358, true, f_prc297wi, 11},
    {"prc297wia", "prc297wi", "Print Club 2 '97 Winter Ver (J 971017 V1.100, set 2)", "1997", Region::Japan, "eeprom", 0x9ba58358, true, f_prc297wia, 11},
    {"prc298sp", nullptr, "Print Club 2 '98 Spring Ver (J 971017 V1.100)", "1998", Region::Japan, "prc298sp.nv", 0xa23dd0f2, true, f_prc298sp, 8},
    {"prc298su", nullptr, "Print Club 2 '98 Summer Ver (J 980603 V1.100)", "1998", Region::Japan, "prc298su.nv", 0x6b81636a, true, f_prc298su, 5},
    {"prc298au", nullptr, "Print Club 2 '98 Autumn Ver (J 980827 V1.000)", "1998", Region::Japan, "prc298au.nv", 0xb4440ff0, true, f_prc298au, 8},
    {"pclub2sr", nullptr, "Showa Retro Print Club 2 (J 980217 V1.000)", "1998", Region::Japan, nullptr, 0, true, f_pclub2sr, 5},
    {"pclub2lc", nullptr, "Print Club 2 Lamb Chop and Friends (J 990520 V1.000)", "1999", Region::Japan, nullptr, 0, true, f_pclub2lc, 8},
    {"prc2ksu", nullptr, "Print Club 2 2000 Summer (J 000509 V1.000)", "2000", Region::Japan, "prc2ksu.nv", 0xee7ffdc5, true, f_prc2ksu, 5},
    {"pclubor", nullptr, "Print Club Goukakenran (J 991104 V1.000)", "1999", Region::Japan, "pclubor.nv", 0x3ad918c0, true, f_pclubor, 8},
    {"pclubol", nullptr, "Print Club Olive (J 980717 V1.000)", "1999", Region::Japan, "eeprom", 0xa744ca03, true, f_pclubol, 8},
    {"pclub2kc", nullptr, "Print Club Kome Kome Club (J 970203 V1.000)", "1997", Region::Japan, "pclub2kc.nv", 0x064366fe, true, f_pclub2kc, 5},
    {"pclubyo", nullptr, "Print Club Yoshimoto V1 (J 970208 V1.000)", "1997", Region::Japan, "pclubyo.nv", 0x2021e0e5, true, f_pclubyo, 5},
    {"pclubyo2", nullptr, "Print Club Yoshimoto V2 (J 970422 V1.100)", "1997", Region::Japan, "pclubyo2.nv", 0x2b26a8f7, true, f_pclubyo2, 5},
    {"nclubv2", nullptr, "Name Club Ver.2 (J 960315 V1.000)", "1996", Region::Japan, nullptr, 0, true, f_nclubv2, 4},
    {"pclove", nullptr, "Print Club LoveLove (J 970421 V1.000)", "1997", Region::Japan, "pclove.nv", 0x3c78e3bd, false, f_pclove, 6},
    {"pclove2", nullptr, "Print Club LoveLove Ver 2 (J 970825 V1.000)", "1997", Region::Japan, "pclove2.nv", 0x93b30600, false, f_pclove2, 6},
    {"pcpooh2", nullptr, "Print Club Winnie-the-Pooh Vol. 2 (J 971218 V1.000)", "1997", Region::Japan, "eeprom", 0x5aee29d0, false, f_pcpooh2, 5},
    {"pcpooh3", nullptr, "Print Club Winnie-the-Pooh Vol. 3 (J 980406 V1.000)", "1998", Region::Japan, "eeprom", 0xe41d541b, false, f_pcpooh3, 5},
    {"pclubsc5", nullptr, "Print Club Sony Creative Ver.5 (J 980721 V1.000)", "1998", Region::Japan, "pclubsc5.nv", 0x5a01a17b, false, f_pclubsc5, 6},
    {"pclubsc6", nullptr, "Print Club Sony Creative Ver.6 (J 971006 V1.000)", "1997", Region::Japan, nullptr, 0, false, f_pclubsc6, 6},
    {"pclubnbc", nullptr, "Print Club Nightmare Before Christmas (J 980717 V1.000)", "1998", Region::Japan, nullptr, 0, false, f_pclubnbc, 6},
};
const int kGameCount = (int)(sizeof kGameList / sizeof kGameList[0]);

const GameInfo* findGameInfo(const char* id)
{
    if (!id) return nullptr;
    for (int i = 0; i < kGameCount; i++)
        if (std::strcmp(kGameList[i].id, id) == 0) return &kGameList[i];
    return nullptr;
}

// ST-V BIOS images (IC8), in order of preference within each region.
// EPR-17740 is the one PrintClubEmu2 was developed and tested with.
const BiosInfo kBiosList[] = {
    {"epr-17740.ic8",  0x5c5aa63d, Region::Japan, "Japan 95/01/31 (EPR-17740)"},
    {"epr-17740a.ic8", 0x3e23c81f, Region::Japan, "Japan 95/02/20 (EPR-17740A)"},
    {"epr-17951a.ic8", 0x2672f9d8, Region::Japan, "Japan 95/04/25 (EPR-17951A)"},
    {"epr-19730.ic8",  0xd0e0889d, Region::Japan, "Japan 97/02/17 (EPR-19730)"},
    {"epr-20091.ic8",  0x59ed40f4, Region::Japan, "Japan 97/08/21 (EPR-20091)"},
    {"epr-23603.ic8",  0xf688ae60, Region::Japan, "Japan 00/10/24 (EPR-23603)"},
    {"epr-17952a.ic8", 0xd1be2adf, Region::USA,   "USA 95/04/25 (EPR-17952A)"},
    {"epr-17741a.ic8", 0x4166c663, Region::USA,   "USA 95/02/20 (EPR-17741A)"},
    {"epr-17954a.ic8", 0xf7722da3, Region::Other, "Europe 95/04/25 (EPR-17954A)"},
    {"epr-19854.ic8",  0xe09d1f60, Region::Other, "Taiwan 97/05/15 (EPR-19854)"},
    {"epr-17953a.ic8", 0xa4c47570, Region::Other, "Taiwan 95/04/25 (EPR-17953A)"},
    {"epr-17742a.ic8", 0x02daf123, Region::Other, "Taiwan 95/02/20 (EPR-17742A)"},
};
const int kBiosCount = (int)(sizeof kBiosList / sizeof kBiosList[0]);

} // namespace pc2
