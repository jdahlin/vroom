"""The flags src/test/cxx/run's programs are compiled with (arm64 Linux, the C suites' run time), for the
harnesses that compile them for another purpose (cxx-prefix.py, cxx-mangle-same.py).  `vtest suite cxx-run`
builds and runs the programs themselves."""
import importlib.util, os

B = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('ct', f'{B}/vcc-ctests.py')
ct = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ct)

R = os.path.dirname(B)
TESTS = f'{R}/src/test/cxx/run'
TARGET = ['--target=aarch64-linux-gnu', '-nostdinc', '-fno-PIE',
          '-fno-asynchronous-unwind-tables', '-fno-stack-protector',
          '-mno-outline-atomics']
# the C run time's headers (src/test/rt/include, extern "C" for C++)
CXX = TARGET + ['-I', f'{ct.RT}/include', '-isystem', ct.RES,
                '-x', 'c++', '-std=c++20', '-fno-exceptions', '-fno-rtti', '-w']
