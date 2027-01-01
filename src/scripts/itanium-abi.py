#!/usr/bin/env python3
"""The Itanium C++ ABI as the C++ front end cites it: `[abi:LABEL]`, one label per section.

The ABI's text has no licence that lets it be copied into the tree, so it
is fetched (src/scripts/fetch-testsuites.sh itanium-abi: abi.html and
abi-eh.html at a pinned commit), and so is the index made from it:
WORK/spec/itanium-abi-index.md, a line per section

    - LABEL: FILE NUMBER TITLE

which vtest --check spec-refs checks citations against, and
WORK/spec/itanium-abi-grammar.md, the mangling grammar: a heading
per section, a line per alternative

    ## LABEL
    - NONTERMINAL ::= ALTERNATIVE

(the section that gives the production, `<encoding>`, `<function name>
<bare-function-type>`; spaces collapsed, the `# ...` remark after an
alternative left out), which cxx-spec-refs.py checks the productions a
comment quotes against and counts coverage on.  Neither is
committed: code cites a section by its label and says its
rules in its own words.  A section of
abi.html is labelled by its HTML anchor (`vtable-components` is 2.5.2); one
of abi-eh.html, which has no anchors, by `eh-` and its number, or its title
when it has none (`eh-1.6.1`, `eh-unwind-raiseexception`).  A heading of
abi.html without an anchor (the four parts of 2.4's layout procedure) does
not start a section: its text is the section's it is in.

  src/scripts/itanium-abi.py           rewrite the index, and write each section's
                                 text to work/itanium-abi/LABEL.txt to read
  src/scripts/itanium-abi.py --check   the index and the grammar are what the
                                 fetched files give
  --out DIR                      where these two are (default WORK/spec)
"""
import argparse
import html
import os
import re
import subprocess
import sys

R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def work_dir():
    """work/ of this checkout, or of the main checkout from a git worktree
    (as src/scripts/cxx-pp.py)"""
    w = os.path.join(R, 'work')
    if os.path.isdir(os.path.join(w, 'testsuites', 'itanium-abi')):
        return w
    common = subprocess.run(['git', '-C', R, 'rev-parse', '--git-common-dir'], capture_output=True,
                            text=True).stdout.strip()
    if not common:
        return w
    return os.path.join(os.path.dirname(os.path.abspath(os.path.join(R, common))), 'work')


SOURCE = os.path.join(work_dir(), 'testsuites', 'itanium-abi')
TEXT = os.path.join(work_dir(), 'itanium-abi')
HEADING = re.compile(r'<h([1-5])>(.*?)</h\1>', re.S | re.I)


def text_of(fragment):
    fragment = re.sub(r'<(br|p|li|tr|pre|h\d)\b[^>]*>', '\n', fragment, flags=re.I)
    fragment = re.sub(r'<[^>]+>', '', fragment)
    lines = [' '.join(html.unescape(line).split()) for line in fragment.split('\n')]
    return re.sub(r'\n{3,}', '\n\n', '\n'.join(lines)).strip()


def slug(title):
    return re.sub(r'[^a-z0-9]+', '-', title.lower()).strip('-')


def sections():
    """(label, file, number, title, text) per section, in order"""
    found = []
    for name in ('abi.html', 'abi-eh.html'):
        page = open(os.path.join(SOURCE, name), encoding='utf-8', errors='replace').read()
        heads = list(HEADING.finditer(page))
        if name == 'abi.html':
            heads = [m for m in heads if re.search(r'href="?#([\w.-]+)', m.group(2))]
        for k, m in enumerate(heads):
            inner = m.group(2)
            title = text_of(inner).split("\n")[0].strip()
            anchor = re.search(r'href="?#([\w.-]+)', inner)
            number = re.match(r'^((?:\d+\.)*\d+)\.?\s+(.*)$', title)
            if number:
                number, title = number.group(1), number.group(2)
            else:
                number = ''
            if name == 'abi.html':
                if not anchor:
                    continue
                label = anchor.group(1).lower()
            else:
                label = 'eh-' + (number or slug(title))
            end = heads[k + 1].start() if k + 1 < len(heads) else len(page)
            found.append((label, name, number, title, text_of(page[m.end():end])))
    return found


def index_text(found):
    out = ['# The Itanium C++ ABI\'s sections: src/scripts/itanium-abi.py from the files',
           '# src/scripts/fetch-testsuites.sh itanium-abi fetches.']
    seen = set()
    for label, name, number, title, _ in found:
        if label in seen:
            continue
        seen.add(label)
        out.append(' '.join(f'- {label}: {name} {number} {title}'.split()))
    return '\n'.join(out) + '\n'


def normalize_alternative(alternative):
    """an alternative as the grammar file keeps it, and as a quote of it is
    compared: the remark after # left out, spaces collapsed"""
    return ' '.join(alternative.split('#', 1)[0].split())


def grammar_text(found):
    """the productions of every section: `<x> ::= a` starts a nonterminal's
    production, `::= b` is another alternative of the last one"""
    out = ['# The Itanium C++ ABI\'s mangling grammar: src/scripts/itanium-abi.py from the',
           '# files src/scripts/fetch-testsuites.sh itanium-abi fetches.']
    seen = set()
    headed = None
    for label, _, _, _, body in found:
        nonterminal = None
        for line in body.split('\n'):
            m = re.match(r'^(<[^>]+>)\s*::=(.*)$', line)
            if m:
                nonterminal, alternative = m.group(1), m.group(2)
            elif line.startswith('::=') and nonterminal:
                alternative = line[3:]
            else:
                continue
            alternative = normalize_alternative(alternative)
            key = (label, nonterminal, alternative)
            if alternative and key not in seen:
                seen.add(key)
                if headed != label:
                    headed = label
                    out.append(f'\n## {label}')
                out.append(f'- {nonterminal} ::= {alternative}')
    return '\n'.join(out) + '\n'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--check', action='store_true')
    ap.add_argument('--out', default=os.path.join(work_dir(), 'spec'))
    a = ap.parse_args()
    if not os.path.isdir(SOURCE):
        sys.exit('itanium-abi: no work/testsuites/itanium-abi; src/scripts/fetch-testsuites.sh itanium-abi')
    found = sections()
    text = index_text(found)
    grammar = grammar_text(found)
    index_path = os.path.join(a.out, 'itanium-abi-index.md')
    grammar_path = os.path.join(a.out, 'itanium-abi-grammar.md')
    if a.check:
        for path, want in ((index_path, text), (grammar_path, grammar)):
            if not os.path.exists(path) or open(path, encoding='utf-8').read() != want:
                print(f'itanium-abi: {path} is not what the fetched files give')
                return 1
        print(f'itanium-abi: {len(text.splitlines()) - 2} sections, '
              f'{grammar.count(' ::= ')} alternatives, index and grammar current')
        return 0
    os.makedirs(a.out, exist_ok=True)
    open(index_path, 'w', encoding='utf-8').write(text)
    open(grammar_path, 'w', encoding='utf-8').write(grammar)
    os.makedirs(TEXT, exist_ok=True)
    for label, name, number, title, body in found:
        with open(os.path.join(TEXT, label + '.txt'), 'w', encoding='utf-8') as f:
            f.write(f'{number} {title} [abi:{label}] ({name})\n\n{body}\n')
    print(f'itanium-abi: {len(text.splitlines()) - 2} sections -> {index_path}, '
          f'{grammar.count(' ::= ')} alternatives -> {grammar_path}, '
          f'text in {os.path.relpath(TEXT, R)}/')
    return 0


if __name__ == '__main__':
    sys.exit(main())
