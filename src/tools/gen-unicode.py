#!/usr/bin/env python3
"""Writes src/runtime/cxx/unicode-data.h: what std::format needs to know of Unicode's characters.

Python's own tables are the source (unicodedata of Python 3.15 or later): python3 src/tools/gen-unicode.py
"""
import pathlib
import unicodedata as u

BREAKS = ['Other', 'CR', 'LF', 'Control', 'Extend', 'ZWJ', 'Regional_Indicator', 'Prepend', 'SpacingMark',
          'L', 'V', 'T', 'LV', 'LVT']
CONJUNCTS = ['None', 'Consonant', 'Extend', 'Linker']


def kind(c):
    if 0xac00 <= c <= 0xd7a3:  # Hangul's syllables are computed
        return 0
    x = chr(c)
    return (BREAKS.index(u.grapheme_cluster_break(x)) | u.extended_pictographic(x) << 4 |
            CONJUNCTS.index(u.indic_conjunct_break(x)) << 5)


def wide(c):
    # [format.string.std]: East_Asian_Width W and F, and these blocks
    return int(u.east_asian_width(chr(c)) in 'WF' or 0x4dc0 <= c <= 0x4dff or 0x1f300 <= c <= 0x1f5ff or
               0x1f900 <= c <= 0x1f9ff)


def ranges(of):
    out = []
    for c in range(0x110000):
        k = of(c)
        if k and out and out[-1][1] == c - 1 and out[-1][2] == k:
            out[-1][1] = c
        elif k:
            out.append([c, c, k])
    return out


def main():
    lines = [f'// Made by src/tools/gen-unicode.py from Unicode {u.unidata_version}: do not edit.', '#pragma once', '',
             'struct UnicodeRange {', '    char32_t first, last;', '    unsigned char kind;', '};', '',
             '// Grapheme_Cluster_Break, 16 for Extended_Pictographic, 32 times Indic_Conjunct_Break',
             'enum { ' + ', '.join(f'gcb_{b.lower()}' for b in BREAKS) + ' };']
    for name, of in (('graphemes', kind), ('wide', wide)):
        lines.append(f'static constexpr UnicodeRange {name}[] = {{')
        row = ''
        for a, b, k in ranges(of):
            item = f'{{{a:#x}, {b:#x}, {k}}},'
            if len(row) + len(item) > 74:
                lines.append('    ' + row)
                row = ''
            row += (' ' if row else '') + item
        lines += ['    ' + row, '};']
    path = pathlib.Path(__file__).resolve().parent.parent / 'runtime/cxx/unicode-data.h'
    path.write_text('// clang-format off\n' + '\n'.join(lines) + '\n')


main()
