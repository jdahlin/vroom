#!/usr/bin/env python3
"""Check Microsoft x64 mangling fixtures against a compiler's COFF output.

The MSVC expectations in the fixtures were checked with cl 19.52.37025.
Use --compiler to select a clang-compatible driver; the default is clang++.
The MSVC target permits syntax analysis; C++ object emission is refused until
the full object model is implemented.
"""
import argparse
import pathlib
import re
import subprocess
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
TESTS = ROOT / 'src/test/cxx/mangle-ms'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--compiler', default='clang++')
    parser.add_argument('--nm', default='llvm-nm')
    parser.add_argument('--vpp', default=str(ROOT / 'build/linux/src/vpp'))
    args = parser.parse_args()
    failures = 0
    all_expected = set()
    sources = sorted(TESTS.glob('*.cpp'))
    if not sources:
        print(f'FAIL no fixtures in {TESTS}')
        return True
    triple = 'x86_64-pc-windows-msvc'
    for target in (['--target=' + triple], ['-target', triple]):
        result = subprocess.run([args.vpp] + target + ['-x', 'c++',
                                '-c', '-o', '/dev/null', '-'], input='',
                                capture_output=True, text=True)
        if result.returncode == 0 or triple not in result.stderr:
            print(f'FAIL unsupported target {target}: {result.stderr.strip()}')
            failures += 1
    for source in sources:
        source_text = source.read_text()
        expected = set(re.findall(r'^// MSVC: (\S+)$', source_text, re.M))
        all_expected.update(expected)
        refusal = re.search(r'^// MSVC-UNSUPPORTED: (\d+)$', source_text, re.M)
        refusal_count = int(refusal.group(1)) if refusal else 0
        with tempfile.TemporaryDirectory() as tmp:
            obj = pathlib.Path(tmp) / 'test.obj'
            result = subprocess.run([args.compiler, '--target=x86_64-pc-windows-msvc',
                                     '-std=c++20', '-c', str(source), '-o', str(obj)],
                                    capture_output=True, text=True)
            if result.returncode:
                print(f'FAIL {source.name}: {result.stderr.strip()}')
                failures += 1
                continue
            result = subprocess.run([args.nm, '--defined-only', str(obj)],
                                    capture_output=True, text=True)
            if result.returncode:
                print(f'FAIL {source.name}: {result.stderr.strip()}')
                failures += 1
                continue
            actual = {line.split()[-1] for line in result.stdout.splitlines() if line.split()}
            missing = expected - actual
            if missing or (not expected and not refusal_count):
                print(f'FAIL {source.name}: missing {sorted(missing)}' if missing
                      else f'FAIL {source.name}: no expectations')
                failures += 1
            else:
                dump = subprocess.run([args.vpp, '-x', 'c++', '-std=c++20',
                                       '-nostdinc', '-fsyntax-only',
                                       '-fcxx-dump=microsoft-symbols', str(source)],
                                      capture_output=True, text=True)
                if dump.returncode:
                    print(f'FAIL {source.name}: vpp: {dump.stderr.strip()}')
                    failures += 1
                    continue
                lines = [line.split('\t')[0] for line in dump.stdout.splitlines()]
                refusals = lines.count('unsupported')
                names = set(lines) - {'unsupported'}
                missing = expected - names
                unexpected = names - expected
                if missing or unexpected or refusals != refusal_count:
                    print(f'FAIL {source.name}: missing {sorted(missing)}, '
                          f'unexpected {sorted(unexpected)}, '
                          f'refusals {refusals}, expected {refusal_count}')
                    failures += 1
                else:
                    print(f'ok {source.name}: {len(expected)} symbols')
    # The normal symbol dump must select Microsoft names on the MSVC target.
    for stem in ('basics', 'fundamental-single', 'pointers'):
        source = TESTS / (stem + '.cpp')
        expected = set(re.findall(r'^// MSVC: (\S+)$', source.read_text(), re.M))
        dump = subprocess.run([args.vpp, '--target=x86_64-pc-windows-msvc',
                               '-x', 'c++', '-std=c++20', '-nostdinc',
                               '-fsyntax-only', '-fcxx-dump=symbols', str(source)],
                              capture_output=True, text=True)
        names = {line.split('\t')[0] for line in dump.stdout.splitlines()}
        if dump.returncode or dump.stderr or names != expected:
            print(f'FAIL {stem}: MSVC target symbols differ: {dump.stderr}')
            failures += 1
        # Every implemented fundamental and operator code needs a fixture checked
    # by both oracles. The single-type fixture gives each fundamental a unique
    # function name so a different code cannot accidentally satisfy the check.
    mangler = (ROOT / 'src/frontend/cplusplus/abi/microsoft/mangling.cpp').read_text()
    fundamental_table = mangler.split('static const char *microsoft_fundamental', 1)[1]
    fundamental_table = fundamental_table.split('static const char *microsoft_operator', 1)[0]
    fundamentals = re.findall(r'case FundamentalType::(\w+):\s*return "(\w+)";',
                              fundamental_table)
    missing_types = []
    for name, code in fundamentals:
        signature = 'XZ' if name == 'Void' else code + '@Z'
        if '?t_' + name + '@@YAX' + signature not in all_expected:
            missing_types.append(name)
    if not fundamentals or missing_types:
        print(f'FAIL untested fundamental types: {missing_types}')
        failures += 1
    operator_table = mangler.split('static const char *microsoft_operator', 1)[1]
    operator_table = operator_table.split('struct MicrosoftNames', 1)[0]
    codes = re.findall(r'case PreprocessingOpOrPunc::\w+:\s*return "(\?\w+)";',
                       operator_table)
    missing_codes = [code for code in codes
                     if not any(symbol.startswith('?' + code) for symbol in all_expected)]
    if not codes or missing_codes:
        print(f'FAIL untested operator codes: {missing_codes}')
        failures += 1
    return bool(failures)


if __name__ == '__main__':
    raise SystemExit(main())
