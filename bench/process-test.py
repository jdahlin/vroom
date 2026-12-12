#!/usr/bin/env python3
"""Build and exercise port::process_run on a POSIX host."""
import os
import pathlib
import shutil
import subprocess
import tempfile

root = pathlib.Path(__file__).resolve().parent.parent
compiler = os.environ.get('CXX') or shutil.which('clang++-23') or 'clang++'
with tempfile.TemporaryDirectory() as tmp:
    output = pathlib.Path(tmp) / 'process-test'
    subprocess.run([compiler, '-std=gnu++23', '-Wall', '-Wextra', '-Werror',
                    '-I' + str(root / 'src/include'),
                    '-I' + str(root / 'src/include/host-posix'),
                    str(root / 'src/test/port/process-test.cpp'),
                    '-o', str(output)], check=True)
    subprocess.run([str(output)], check=True)
