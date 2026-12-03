#!/usr/bin/env python3
"""lsda.py: the LSDAs (.gcc_except_table) of an ELF64 relocatable object, per function, as structure.

  bench/lsda.py FILE.o            # print each function's call sites, actions and types

Used by `bench/vcc-eh.py --lsda` to compare vcc's tables with clang++'s.  Each FDE of .eh_frame whose CIE
has an 'L' augmentation points (through a relocation) at its function and its LSDA; the LSDA is read as
GCC's format (the Itanium C++ ABI's personality, LLVM's EHStreamer): the call-site table, the action
table, the type table (entries found by their relocations: a _ZTI symbol, DW.ref. stripped, or none
for catch (...)) and the exception specification table.  Nothing here depends on offsets: the result
is call sites as (landing pad or not, action chain), each chain a tuple of ('catch', type),
('filter', (types...)) and ('cleanup',).
"""
import struct
import sys

R_NONE = 0


class Elf:
    def __init__(self, path):
        with open(path, 'rb') as f:
            self.b = f.read()
        b = self.b
        if b[:4] != b'\x7fELF' or b[4] != 2 or b[5] != 1:
            raise ValueError(f'{path}: not a little-endian ELF64 file')
        shoff, = struct.unpack_from('<Q', b, 0x28)
        shentsize, shnum, shstrndx = struct.unpack_from('<HHH', b, 0x3a)
        self.sections = []
        for i in range(shnum):
            name, typ, flags, addr, off, size, link, info, align, entsize = struct.unpack_from(
                '<IIQQQQIIQQ', b, shoff + i * shentsize)
            self.sections.append(dict(name=name, type=typ, off=off, size=size, link=link, info=info,
                                      entsize=entsize))
        strtab = self.sections[shstrndx]
        for s in self.sections:
            s['name'] = self.cstr(strtab['off'] + s['name'])
        self.symbols = []
        for s in self.sections:
            if s['type'] == 2:  # SHT_SYMTAB
                names = self.sections[s['link']]
                for k in range(s['size'] // 24):
                    n, info, other, shndx, value, size = struct.unpack_from('<IBBHQQ', b, s['off'] + k * 24)
                    self.symbols.append(dict(name=self.cstr(names['off'] + n), type=info & 15,
                                             shndx=shndx, value=value))
        # relocations by the section they apply to: offset -> (symbol, addend)
        self.relocs = {}
        for s in self.sections:
            if s['type'] == 4:  # SHT_RELA
                m = self.relocs.setdefault(s['info'], {})
                for k in range(s['size'] // 24):
                    off, info, addend = struct.unpack_from('<QQq', b, s['off'] + k * 24)
                    if info & 0xffffffff != R_NONE:
                        m[off] = (info >> 32, addend)

    def cstr(self, at):
        return self.b[at:self.b.index(b'\0', at)].decode()

    def data(self, i):
        s = self.sections[i]
        return self.b[s['off']:s['off'] + s['size']]

    def target(self, sec, off):
        """(section index, offset) or a symbol name a relocation at sec+off refers to, or None"""
        r = self.relocs.get(sec, {}).get(off)
        if not r:
            return None
        sym = self.symbols[r[0]]
        if sym['type'] == 3:  # STT_SECTION
            return (sym['shndx'], sym['value'] + r[1])
        if sym['shndx'] and sym['type'] == 2:  # a defined function
            return (sym['shndx'], sym['value'] + r[1])
        return sym['name']

    def function_at(self, sec, off):
        """the name of a symbol defined at sec+off (a function first), else section+offset"""
        named = [s for s in self.symbols if s['shndx'] == sec and s['value'] == off and
                 s['type'] != 3 and s['name']]
        named.sort(key=lambda s: s['type'] != 2)
        if named:
            return named[0]['name']
        return f'{self.sections[sec]["name"]}+{off:#x}'

    def calls_from(self, sec, off, count):
        """the names the first count relocations of sec at or after off refer to"""
        out = []
        relocs = self.relocs.get(sec, {})
        for at in sorted(k for k in relocs if k >= off):
            # (by the symbol's name: a call's addend is -4 on x86-64)
            sym = self.symbols[relocs[at][0]]
            out.append(sym['name'])
            if len(out) == count:
                break
        return out


def uleb(b, p):
    v = shift = 0
    while True:
        c = b[p]
        p += 1
        v |= (c & 0x7f) << shift
        shift += 7
        if c < 0x80:
            return v, p


def sleb(b, p):
    v = shift = 0
    while True:
        c = b[p]
        p += 1
        v |= (c & 0x7f) << shift
        shift += 7
        if c < 0x80:
            if c & 0x40:
                v -= 1 << shift
            return v, p


def encoded(b, p, enc):
    """the value of a DW_EH_PE-encoded field at p, its size (relocated fields read as their bytes)"""
    if enc == 0xff:
        return None, p
    form = enc & 0x0f
    if form == 0x01:
        return uleb(b, p)
    if form == 0x09:
        return sleb(b, p)
    size = {0x00: 8, 0x02: 2, 0x03: 4, 0x04: 8, 0x0a: 2, 0x0b: 4, 0x0c: 8}[form]
    fmt = {2: '<H', 4: '<I', 8: '<Q'}[size]
    if form >= 0x09:
        fmt = fmt.lower()
    return struct.unpack_from(fmt, b, p)[0], p + size


def encoded_size(enc):
    return {0x00: 8, 0x02: 2, 0x03: 4, 0x04: 8, 0x0a: 2, 0x0b: 4, 0x0c: 8}[enc & 0x0f]


def fdes(elf):
    """(function, (LSDA section, offset)) per FDE that has an LSDA"""
    out = []
    for i, s in enumerate(elf.sections):
        if s['name'] != '.eh_frame':
            continue
        b = elf.data(i)
        cies = {}
        p = 0
        while p + 4 <= len(b):
            length, = struct.unpack_from('<I', b, p)
            if length == 0:
                break
            start = p + 4
            end = start + length
            cie_id, = struct.unpack_from('<I', b, start)
            if cie_id == 0:
                q = start + 5
                aug = b[q:b.index(b'\0', q)].decode()
                q += len(aug) + 1
                _, q = uleb(b, q)
                _, q = sleb(b, q)
                _, q = uleb(b, q)
                info = {'aug': aug, 'lsda': 0xff, 'fde': 0}
                if aug.startswith('z'):
                    _, q = uleb(b, q)
                    for ch in aug[1:]:
                        if ch == 'P':
                            penc = b[q]
                            q += 1 + encoded_size(penc)
                        elif ch == 'L':
                            info['lsda'] = b[q]
                            q += 1
                        elif ch == 'R':
                            info['fde'] = b[q]
                            q += 1
                cies[start - 4] = info
            else:
                cie = cies.get(start - cie_id)
                if cie and cie['lsda'] != 0xff:
                    q = start + 4
                    pc = elf.target(i, q)
                    q += 2 * encoded_size(cie['fde'])
                    _, q = uleb(b, q)
                    lsda = elf.target(i, q)
                    if lsda and pc and isinstance(pc, tuple) and isinstance(lsda, tuple):
                        out.append((elf.function_at(*pc), pc, lsda))
            p = end
    return out


def terminates(elf, fn_at, lp):
    """whether the landing pad at function + lp only terminates: catch (...) whose code calls
    std::terminate (after __cxa_begin_catch) or clang's __clang_call_terminate"""
    calls = elf.calls_from(fn_at[0], fn_at[1] + lp, 2)
    if calls[:1] == ['__clang_call_terminate']:
        return True
    return calls == ['__cxa_begin_catch', '_ZSt9terminatev']


def read_lsda(elf, sec, off, fn_at):
    b = elf.data(sec)
    p = off
    lpstart_enc = b[p]
    p += 1
    _, p = encoded(b, p, lpstart_enc)
    ttype_enc = b[p]
    p += 1
    base = None
    if ttype_enc != 0xff:
        o, p = uleb(b, p)
        base = p + o
    cs_enc = b[p]
    p += 1
    cs_len, p = uleb(b, p)
    cs_end = p + cs_len
    sites = []
    while p < cs_end:
        _, p = encoded(b, p, cs_enc)
        _, p = encoded(b, p, cs_enc)
        lp, p = encoded(b, p, cs_enc)
        action, p = uleb(b, p)
        sites.append((lp, action))
    actions_at = cs_end

    def type_entry(index):
        size = encoded_size(ttype_enc)
        at = base - index * size
        t = elf.target(sec, at)
        if t is None:
            return None
        if isinstance(t, tuple) and ttype_enc & 0x80:
            # DW_EH_PE_indirect: a local slot holding the type_info's address
            t = elf.target(*t)
        if t is None:
            return None
        if isinstance(t, tuple):
            return elf.function_at(*t)
        return t.removeprefix('DW.ref.')

    def spec(offset):
        q = base + offset
        types = []
        while True:
            k, q = uleb(b, q)
            if k == 0:
                return tuple(types)
            types.append(type_entry(k))

    def chain(action):
        out = []
        q = actions_at + action - 1
        while True:
            filt, q2 = sleb(b, q)
            nxt, _ = sleb(b, q2)
            if filt > 0:
                out.append(('catch', type_entry(filt)))
            elif filt < 0:
                out.append(('filter', spec(-filt - 1)))
            else:
                out.append(('cleanup',))
            if nxt == 0:
                return tuple(out)
            q = q2 + nxt

    result = []
    for lp, action in sites:
        pad = lp != 0
        ch = ()
        if action:
            ch = chain(action)
        if pad and ch == (('catch', None),) and terminates(elf, fn_at, lp):
            ch = (('terminate',),)
        result.append((pad, ch))
    return {'sites': result, 'encodings': (lpstart_enc, ttype_enc, cs_enc)}


def object_lsdas(path):
    """{function: LSDA structure} of an object file"""
    elf = Elf(path)
    out = {}
    for fn, pc, (sec, off) in fdes(elf):
        out[fn] = read_lsda(elf, sec, off, pc)
    return out


def summary(l):
    """what the comparison looks at: the action chains of the call sites with a landing pad, in order,
    a run of equal ones as one (how many call sites a region has is the code generator's), and whether
    any call site has none (a call that may throw out of the function without a pad)"""
    chains = []
    for pad, ch in l['sites']:
        if not pad:
            continue
        if not chains or chains[-1] != ch:
            chains.append(ch)
    return chains


def clauses(chains):
    """the handlers a function's chains reach: 'catch T', 'catch ...', 'filter(T, ...)' (a set, sorted)"""
    out = set()
    for ch in chains:
        for a in ch:
            if a[0] == 'catch':
                out.add(f'catch {a[1] or "..."}')
            elif a[0] == 'filter':
                out.add('filter(' + ', '.join(sorted(t or '?' for t in a[1])) + ')')
    return out


def describe(chain):
    if not chain:
        return 'cleanup-only pad (no action)'
    parts = []
    for a in chain:
        if a[0] == 'catch':
            parts.append(f'catch {a[1] or "..."}')
        elif a[0] == 'filter':
            parts.append('filter(' + ', '.join(t or '?' for t in a[1]) + ')')
        elif a[0] == 'terminate':
            parts.append('terminate')
        else:
            parts.append('cleanup')
    return ' -> '.join(parts)


def main():
    for path in sys.argv[1:]:
        for fn, l in sorted(object_lsdas(path).items()):
            print(f'{fn}: encodings {" ".join(f"{e:#x}" for e in l["encodings"])}')
            for pad, ch in l['sites']:
                print(f'  {"pad" if pad else "no pad":7} {describe(ch) if ch or pad else "-"}')


if __name__ == '__main__':
    main()
