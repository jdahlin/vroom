#!/bin/sh
# The premerge test set, one job per argument (.github/workflows/*.yml run one
# each, in parallel).  The cheap suites only: no kernel tree, no PostgreSQL,
# no clang reference outputs (work/ is not needed).  Left out for that reason:
# vcc-driver.py (compares with the exact clang version string), vas-enc.py,
# gen-diagids.py --check, vcc-fpcheck.py (kernel tree / work/clang-td),
# vcc-builtins.py (Homebrew's clang).
#
#   ci/premerge.sh arm64    vcc build, the C suites under qemu, fast harnesses
#   ci/premerge.sh x86      x86-64 host: the steps needing one (x86 runner)
#   ci/premerge.sh asan     ASan+UBSan build: vcc suite, diag, stress, vccd, vlink-bad, fuzz-regress
#   ci/premerge.sh tsan     TSan build: vcc suite (threaded emitter), VIR x86
#   ci/premerge.sh tsan-vccd  TSan build: vccd service and stress
#   ci/premerge.sh musl     on Alpine (musl libc, ci/alpine.Dockerfile): vcc build, the C suites
#   ci/premerge.sh macos    macOS/arm64 host (ci/setup-macos.sh, no container):
#                           normal/ASan/TSan builds, vcc suite under each, self-host smoke
#   ci/premerge.sh win64    Windows x64 (MinGW-w64) under Wine: suites, vlink PE, libvccrt, var COFF;
#                           exports the programs for the native Windows job (doc/PLAN-win64.md WIN9)
#
# Locally (Debian arm64 container, as CI):  env/linux/run.sh ci/premerge.sh arm64
# Locally on macOS: ci/premerge.sh macos (no container; ci/setup-macos.sh installs Homebrew llvm)
# Each step's output goes to build/linux/ci-logs/STEP.log (macOS: build/ci-logs/STEP.log;
# CI uploads it on failure); the script runs every step and fails at the end if any failed.
set -u
JOB=${1:?usage: ci/premerge.sh arm64|x86|asan|tsan|tsan-vccd|musl|macos|win64}
cd "$(dirname "$0")/.."
J=${CI_JOBS:-$(nproc 2>/dev/null || sysctl -n hw.ncpu)}
# cxx-run's -O levels: -O0 (its symbols are compared with clang's) and -O2
# (VIR, the default) on PRs and premerge; all four with CI_FULL=1 (pushes to
# main, which also fill the caches).  A miscompile that only -O1 or -O3 showed
# has not happened so far: the ones found failed at -O2 as well.
CXX_RUN_LEVELS=02
[ -z "${CI_FULL:-}" ] || CXX_RUN_LEVELS=0123
BUILD=$(python3 -c 'import sys; sys.path.insert(0, "bench"); import hostenv; print(hostenv.BUILD)')
LOGS=$(dirname "$BUILD")/ci-logs
mkdir -p "$LOGS"
export UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1
FAILED=

step() {	# step NAME CMD...: run, log, report; keep going on failure
	name=$1; shift
	echo "::group::$name"
	t0=$(date +%s)
	"$@" > "$LOGS/$name.log" 2>&1
	rc=$?
	tail -n 25 "$LOGS/$name.log"
	echo "::endgroup::"
	if [ $rc -eq 0 ]; then
		echo "ok   $name ($(( $(date +%s) - t0 )) s)"
	else
		echo "FAIL $name (exit $rc, $(( $(date +%s) - t0 )) s): $LOGS/$name.log"
		[ -n "${GITHUB_ACTIONS:-}" ] && echo "::error title=$JOB: $name failed::$(tail -n 5 "$LOGS/$name.log" | tr '\n' ' ' | cut -c1-500)"
		FAILED="$FAILED $name"
	fi
	[ -n "${GITHUB_STEP_SUMMARY:-}" ] && echo "| $name | $([ $rc -eq 0 ] && echo pass || echo '**FAIL**') |" >> "$GITHUB_STEP_SUMMARY"
	return 0
}

skip() {	# skip NAME WHY: a guarded step whose feature is not in this tree
	echo "skip $1 ($2)"
	[ -n "${GITHUB_STEP_SUMMARY:-}" ] && echo "| $1 | skipped: $2 |" >> "$GITHUB_STEP_SUMMARY"
	return 0
}

has() {	# has FILE TEXT: FILE exists and contains TEXT (a feature guard)
	[ -f "$1" ] && grep -qF -- "$2" "$1"
}

build() {	# build TARGET [-D VAR=VALUE]: bench/vccbuild.py (CMake); a build failure ends the job
	echo "::group::build $1"
	if ! python3 bench/vccbuild.py -j "$J" "$@" > "$LOGS/build-$1.log" 2>&1; then
		tail -n 60 "$LOGS/build-$1.log"; echo "::endgroup::"
		echo "FAIL build $1"; exit 1
	fi
	tail -n 3 "$LOGS/build-$1.log"; echo "::endgroup::"
}

[ -n "${GITHUB_STEP_SUMMARY:-}" ] && printf '### %s\n| step | result |\n|---|---|\n' "$JOB" >> "$GITHUB_STEP_SUMMARY"
case $JOB in
arm64)
	build vcc
	build vref
	step vref python3 bench/vref-test.py --bin-dir "$BUILD"
	step vref-bindings python3 bench/vref-bindings.py --bin-dir "$BUILD"
	step runtime-exceptions python3 bench/test-runtime-exceptions.py
	# __has_builtin, typed calls, -c and constant folding per language and target against the known list
	step builtin-consistency python3 bench/vcc-builtins.py --check-consistency --vpp "$BUILD/vpp"
	# builtins with a C body leave no helper call at any level
	step builtin-bodies python3 bench/vcc-builtin-bodies.py --vpp "$BUILD/vpp"
	# VIR's interpreter against the compiled functions (natively on an arm64 runner)
	step vir-run-check-a64 python3 bench/vir-run-check.py -j "$J" --target aarch64-linux-gnu --bin-dir "$BUILD"
	# C++ programs lowered to C's AST (vpp -c, -O0..-O3) run as clang++'s under qemu
	step cxx-run      python3 bench/cxx-run.py -j "$J" -O "$CXX_RUN_LEVELS"
	step cxx-reuse    python3 bench/cxx-reuse.py -j "$J"
	# code the C++ front end has no rules for yet: each refused at the construct, as its .stderr
	step cxx-unsupported python3 bench/cxx-unsupported.py --bin-dir "$BUILD"
	# programs using libc++ headers: OK or a clean refusal, never a crash (needs libc++ headers; skipped without)
	[ -d "${LIBCXX_INC:-/usr/lib/llvm-23/include/c++/v1}" ] && step cxx-libcxx-apps python3 bench/cxx-libcxx-apps.py -j "$J" --bin-dir "$BUILD"
	# Cover VIR at -O0, -O2 and -O3, and the direct emitter at -O1; the verifier after
	# every builder pass too (-fvir-passes=verify, doc/PLAN-vir-passes.md)
	step ctests       python3 bench/vcc-ctests.py -j "$J" --vflags "-fvir-verify -fvir-check -fvir-passes=verify"
	step ctests-O0    python3 bench/vcc-ctests.py -j "$J" --suite vcc -O0 --vflags "-fvir-verify -fvir-check -fvir-passes=verify"
	step ctests-O1    python3 bench/vcc-ctests.py -j "$J" -O1 --vflags "-fvir-verify -fvir-check -fvir-passes=verify"
	step ctests-O3    python3 bench/vcc-ctests.py -j "$J" -O3 --vflags "-fvir-verify -fvir-check -fvir-passes=verify"
	step switch-plan python3 bench/vcc-switch-plan.py --sanitize
	step udivconst python3 bench/vcc-udivconst.py --sanitize
	step sdivconst python3 bench/vcc-sdivconst.py --sanitize
	step rec-effects  python3 bench/vcc-rec-effects.py
	step rec-slots python3 bench/vcc-rec-slots.py --sanitize
	step rec-slot-values python3 bench/vcc-rec-slot-values.py --sanitize
	step rec-mulconst python3 bench/vcc-rec-mulconst.py --sanitize --check-mutation
	step flow-contracts python3 bench/vcc-flow.py --sanitize
	step flow-values python3 bench/vcc-flow-values.py --sanitize
	step rec-dead python3 bench/vcc-rec-dead.py --sanitize
	step emit-names python3 bench/vcc-emit-names.py --sanitize
	step unused-init-contracts python3 bench/vcc-unused-init.py --sanitize
	step slot-observable python3 bench/vcc-slot-observable.py --check-mutation
	step rec-copies python3 bench/vcc-rec-copies.py
	step switch-bitsets-arm64 python3 bench/vcc-switch-bitsets.py --target aarch64-linux-gnu --run
	step opt-rules-arm64 python3 bench/vcc-opt-rules.py --target aarch64-linux-gnu
	step switch-values-arm64 python3 bench/vcc-opt-rules.py --target aarch64-linux-gnu --rule switchvalues --run
	step tail-controls python3 bench/vcc-tail-controls.py
	step tail-object-arm64 python3 bench/vcc-opt-rules.py --target aarch64-linux-gnu --rule tails --run --tail-obj --cfi
	step const-control-arm64 python3 bench/vcc-constant-control.py --target aarch64-linux-gnu
	step stress       python3 bench/vcc-stress.py
	step stress-vccd  python3 bench/vcc-stress.py --vccd
	step vccd         python3 bench/vccd-test.py
	step abi          python3 bench/vcc-abi.py
	# every C++ half built straight to VIR (empty classes, __int128 and quad members)
	step abi-cxx-vir  python3 bench/vcc-abi.py --vflags -fvir-cxx=only cxx
	# exceptions through vcc's C frames (doc/PLAN-vir-eh.md): hosted glibc, a target without clang++'s C++ run time is skipped
	step eh           python3 bench/vcc-eh.py -j "$J" --target aarch64
	step eh-lsda      python3 bench/vcc-eh.py -j "$J" --lsda --target aarch64
	step atomic       python3 bench/vcc-atomic.py --bin-dir "$BUILD" --target aarch64-linux-gnu
	step bitint-ops   python3 bench/vcc-bitint.py --target aarch64 --bin-dir "$BUILD" --output "$LOGS/bitint-ops" -j "$J"
	step bitint-abi   python3 bench/vcc-bitint-abi.py --target aarch64 --bin-dir "$BUILD" --output "$LOGS/bitint-abi" -j "$J"
	step c90-modes    python3 bench/vcc-c90.py --target aarch64-linux-gnu --bin-dir "$BUILD" --output "$LOGS/c90-modes"
	step extint-alias python3 bench/vcc-extint.py --target aarch64-linux-gnu --bin-dir "$BUILD" --output "$LOGS/extint-alias"
	step bitint-constants python3 bench/vcc-bitint-constants.py --target aarch64-linux-gnu --bin-dir "$BUILD" --output "$LOGS/bitint-constants"
	step bitint-float python3 bench/vcc-bitint-float.py --target aarch64-linux-gnu --bin-dir "$BUILD" --output "$LOGS/bitint-float" --cflag=-O3
	step pic          python3 bench/vcc-pic.py
	step vas-obj      python3 bench/vas-obj.py
	step vlink-opts   python3 bench/vlink-opts.py
	step onboarding   python3 bench/vcc-onboarding.py --target aarch64-linux-gnu --baseline
	step bflayout     python3 bench/vcc-bflayout.py
	step ldconst      python3 bench/vcc-ldconst.py
	step cfi          python3 bench/vcc-cfi.py -j "$J"
	step dwarf        python3 bench/vcc-dwarf.py -j "$J"
	;;
generic)
	# target-independent: the front ends, generated tables, harness self-tests;
	# on a cheap x86-64 runner, once (the platform jobs run only what depends on a target)
	build vcc
	# the style's checks (.clang-tidy) against bench/cxx-lint-baseline.json:
	# what a migration fixed stays fixed (doc/PLAN-cxx-style.md C1)
	step cxx-lint python3 bench/cxx-lint.py -j "$J"
	step pg-cc-contract python3 bench/pg/test-cc.py
	step pg-speed-accounting python3 bench/pg/test-speed.py
	step builtin-tests-generated python3 src/tools/gen-builtin-tests.py --check \
		--registry "$BUILD/generated/include/frontend/integer-builtins.inc"
	step builtin-integer-arity python3 bench/vcc-builtins.py --check-integer-arity --vpp "$BUILD/vpp"
	step builtin-stubs python3 bench/vcc-builtins.py --check-stubs --vpp "$BUILD/vpp"
	step clang-builtin-reader python3 bench/vccbuild.py -j "$J" --out "$BUILD" clang-builtin-reader-check
	step builtin-typed-samples python3 bench/vcc-builtins.py --clang-vendored --sample-calls \
		--clang-reader "$BUILD/clang-builtin-reader" --vpp "$BUILD/vpp"
	step memory-cells-generated python3 src/tools/gen-memory-cells.py --check
	# the C++ draft and the Itanium ABI's tables, generated into work/spec
	# (not in the tree: no licence to redistribute them); the steps to
	# cxx-syntax-conformance read them
	step spec sh bench/fetch-testsuites.sh spec
	# the parser's tests from the standard's examples: the table still applies
	step spec-examples python3 bench/cxx-spec-examples.py --check
	# the C++ front end's citations and quoted grammar against work/spec/cxx-spec
	step cxx-spec-refs python3 bench/cxx-spec-refs.py
	step cxx-mangle-unit python3 bench/cxx-mangle-unit.py --clang -j "$J"
	step cxx-mangle-ms python3 bench/cxx-mangle-ms.py --vpp "$BUILD/vpp" \
		--compiler /usr/lib/llvm-23/bin/clang++ --nm /usr/lib/llvm-23/bin/llvm-nm
	step cxx-layout-ms python3 bench/cxx-layout-ms.py --vpp "$BUILD/vpp"
	step cxx-layout-ms-random python3 bench/cxx-layout-ms-random.py --vpp "$BUILD/vpp" --seeds 2
	step cxx-win64-model python3 bench/cxx-win64-model.py --vpp "$BUILD/vpp"
	step c-msvc-model python3 bench/vcc-msvc-model.py --vpp "$BUILD/vpp"
	# no new analysis function without a citation, no unmarked "as clang"
	step cxx-spec-anchors python3 bench/cxx-spec-anchors.py --check
	step cxx-nullptr python3 bench/cxx-nullptr.py --check
	step cxx-nullptr-selftest python3 bench/cxx-nullptr.py --selftest
	step cxx-layering python3 bench/cxx-layering.py
	# every reinterpret_cast and const_cast of the front end says why it is safe
	step cxx-casts python3 bench/cxx-syntax-audit.py --casts
	# the mangler reads the syntax tree only through the views: no child by
	# its position (clang-tidy's custom check, syntax-audit.clang-tidy)
	step cxx-mangler-views python3 bench/cxx-syntax-audit.py src/frontend/cplusplus/abi/itanium/mangling/*.cpp
	# the analysis moves onto the views: no sema/ file reads more children by
	# position than bench/cxx-syntax-audit.baseline holds
	step cxx-sema-views python3 bench/cxx-syntax-audit.py $(find src/frontend/cplusplus/sema -name '*.cpp')
	# the standard's examples (work/spec/conformance-examples from src/test/cxx/spec's
	# manifest): no line that passed fails, none failing passes
	step cxx-spec-render python3 src/tools/gen-spec-examples.py --render
	step cxx-spec-conformance env LIBCXX_INC="${LLVM:-/usr/lib/llvm-23}/include/c++/v1" \
		python3 bench/cxx-spec-conformance.py -j "$J" --bin-dir "$BUILD" --check
	# the syntax views generated from the grammar (syntax-views.inc)
	step cxx-syntax-views python3 src/tools/gen-syntax-views.py --check
	step cxx-semantic-views python3 src/tools/gen-semantic-views.py --check
	step cxx-syntax-conformance python3 bench/cxx-syntax-conformance.py -j "$J" --bin-dir "$BUILD"
	# no C++ library header outside the allowlist (doc/RESEARCH-std-freestanding.md)
	step std-headers python3 bench/std-headers.py
	step process-test python3 bench/process-test.py
	step host-portability python3 bench/host-portability.py --check
	step type-names python3 bench/type-names.py
	# each file of the C++ front end alone, with its flags (no RTTI, no C++ library, -Werror)
	step cxx-files-alone python3 bench/vccbuild.py -k -j "$J" cplusplus-check
	# no lambda that captures by reference is kept, returned or erased (rule 15)
	step cxx-lambda-escape-cases env PATH="${LLVM:-/usr/lib/llvm-23}/bin:$PATH" python3 bench/cxx-lambda-escape.py --require --selftest
	step cxx-lambda-escape env PATH="${LLVM:-/usr/lib/llvm-23}/bin:$PATH" python3 bench/cxx-lambda-escape.py -j "$J" --require --generated "$BUILD/generated/include"
	# the C++ front end's tables and the claims' encoding (-fcxx-dump=selftest, dump/dump.h)
	: >"$BUILD/empty.cpp"
	step cxx-selftest "$BUILD/vpp" -x c++ -fsyntax-only -fcxx-dump=selftest "$BUILD/empty.cpp"
	# the type claims' path through clang, on claims written by hand (doc/PLAN-cxx-sema.md C4)
	step cxx-sema-claims env PATH="${LLVM:-/usr/lib/llvm-23}/bin:$PATH" python3 bench/cxx-sema.py selftest
	# the multiple-include guard skip: text and diagnostics as clang -E -P (src/test/cxx/include-guard)
	step cxx-include-guard env PATH="${LLVM:-/usr/lib/llvm-23}/bin:$PATH" python3 bench/cxx-include-guard.py --bin-dir "$BUILD"
	# -g line tables of C++ against clang's (src/test/cxx/debug-lines)
	step cxx-debug-lines env PATH="${LLVM:-/usr/lib/llvm-23}/bin:$PATH" python3 bench/cxx-debug-lines.py --bin-dir "$BUILD"
	# -g's function signatures and types against clang's (src/test/debug-info)
	step debug-info env PATH="${LLVM:-/usr/lib/llvm-23}/bin:$PATH" python3 bench/debug-info.py --bin-dir "$BUILD"
	# ... and the values gdb or lldb reads at -O0 (CI has gdb: required there)
	step debug-values env PATH="${LLVM:-/usr/lib/llvm-23}/bin:$PATH" python3 bench/debug-values.py ${CI:+--require} --bin-dir "$BUILD"
	# how much of a function -g -O2 locates each variable for (src/test/debug-coverage)
	step debug-coverage env PATH="${LLVM:-/usr/lib/llvm-23}/bin:$PATH" python3 bench/debug-coverage.py --bin-dir "$BUILD"
	step cxx-depfile env PATH="${LLVM:-/usr/lib/llvm-23}/bin:$PATH" python3 bench/cxx-depfile.py --bin-dir "$BUILD"
	step cxx-prefix   python3 bench/cxx-prefix.py -j "$J" --bin-dir "$BUILD"
	# semantic analysis vs clang on clang's own C++ tests (CXX, SemaCXX, SemaTemplate; fetched, pinned):
	# no failure beyond src/test/cxx/sema/clang-failures.txt, no we-accept beyond clang-accepted.txt, and none of their lines gone
	step cxx-sema-clang sh -c 'sh bench/fetch-testsuites.sh llvm && env PATH="${LLVM:-/usr/lib/llvm-23}/bin:$PATH" python3 bench/cxx-sema.py -j "$1" --bin-dir "$2" --check' sh "$J" "$BUILD"
	step vperf-lifecycle python3 bench/vperf-test.py
	step vir-tests python3 bench/vir-test.py -j "$J" --bin-dir "$BUILD"
	step vir-exposure python3 bench/vir-exposure.py --bin-dir "$BUILD"
	step vir-dump python3 bench/vir-dump.py -j "$J" --equiv compact,redundant-extensions --bin-dir "$BUILD"
	step vir-shape python3 bench/vir-shape.py -j "$J" --bin-dir "$BUILD"
	step cxx-apple python3 bench/cxx-apple.py --bin-dir "$BUILD"
	step vir-dump-x86 python3 bench/vir-dump.py -j "$J" --target x86_64-linux-gnu --equiv compact,redundant-extensions --bin-dir "$BUILD"
	step asm-shape    python3 bench/asm-shape.py --bin-dir "$BUILD"
	step vir-vectorize python3 bench/vir-vectorize.py --bin-dir "$BUILD"
	step c2y-cache    python3 bench/vcc-c2y-cache.py
	step embed-search python3 bench/vcc-embed-search.py
	step diag         python3 bench/vcc-diag.py -j "$J"
	step field-uses   python3 bench/vcc-field-uses.py -j "$J"
	step x86-features python3 bench/vcc-x86features.py --clang "${LLVM:-/usr/lib/llvm-23}/bin/clang" --vpp "$BUILD/vpp"
	step x86-targets  python3 bench/vcc-x86target.py --clang "${LLVM:-/usr/lib/llvm-23}/bin/clang" --vpp "$BUILD/vpp"
	step task-test    "$BUILD/task-test"
	step common-test  env CC="${LLVM:-/usr/lib/llvm-23}/bin/clang" python3 bench/common-test.py -j "$J"
	step vsh          python3 bench/vsh-test.py
	step torture-dg   python3 bench/test-torture-directives.py
	step gcc-dg       python3 bench/test-gcc-dg.py
	step libc-test-harness python3 bench/test-libc-test.py
	step kefir-harness python3 bench/test-kefir.py
	step runtime-oracle-harness python3 bench/test-runtime-oracle.py
	step verify-contract python3 bench/test-verify.py
	step onboarding-verifier python3 bench/test-onboarding.py
	;;
x86)
	# vcc as an x86-64 program on an x86-64 host: the steps that need one
	build vcc
	step host-dispatch python3 bench/vcc-host-dispatch.py --bin-dir "$BUILD"
	step vlink-dyn python3 bench/vlink-dyn.py
	step vtest python3 bench/vtest-test.py --bin-dir "$BUILD"
	step x86-direct-objects python3 bench/vcc-x86.py --suite vcc --objcmp -j "$J"
	# (VIR's verifier and allocation check on our own tests, natively)
	step x86-vir-verify python3 bench/vcc-x86.py --suite vcc -j "$J" --vflags "-fvir-verify -fvir-check"
	step x86-intrinsics python3 bench/vcc-x86intrinsics.py -j "$J" -O 0 --bin-dir "$BUILD"
	# (C++ differs in the front end only: a tenth of the builtins)
	step x86-intrinsics-cxx python3 bench/vcc-x86intrinsics.py -j "$J" -O 0 --cxx --stride 10 --bin-dir "$BUILD"
	step x86-eh       python3 bench/vcc-eh.py -j "$J" --target x86_64
	step x86-eh-lsda  python3 bench/vcc-eh.py -j "$J" --lsda --target x86_64
	# (C++ calls clang x vcc natively: trivial_abi's convention, the direct
	# VIR builder's stack arguments)
	step abi-cxx-x86  python3 bench/vcc-abi.py --target x86_64 'cxx/(trivial_abi|vir_direct|half_union)'
	step interrupt python3 bench/vcc-interrupt.py
	step vir-x86 python3 bench/vcc-vir-x86.py --bin-dir "$BUILD"
	# (VIR's interpreter against the compiled functions, natively)
	step vir-run-check python3 bench/vir-run-check.py -j "$J" --bin-dir "$BUILD"
	step opt-debug-x86 python3 bench/vcc-opt-debug.py
	step x86-leaf-frame python3 bench/vcc-x86-leaf-frame.py --no-run
	step switch-bitsets-x86 python3 bench/vcc-switch-bitsets.py --target x86_64-linux-gnu --run
	step opt-rules-x86 python3 bench/vcc-opt-rules.py --target x86_64-linux-gnu --run
	step const-control-x86 python3 bench/vcc-constant-control.py --target x86_64-linux-gnu
	step bitint-float-x86 python3 bench/vcc-bitint-float.py --bin-dir "$BUILD" --output "$LOGS/bitint-float-x86" --cflag=-O3
	;;
asan)
	build vcc-asan
	B=$(dirname "$BUILD")/src-asan
	# LeakSanitizer is on by default on Linux (not on macOS): vcc exits with
	# its arenas and caches mapped, by design, so every compile would "leak"
	export ASAN_OPTIONS=${ASAN_OPTIONS:+$ASAN_OPTIONS:}detect_leaks=0
	# Explicit vcc-timeout limits measure the normal compiler. ASan/UBSan
	# makes init_large about 7x slower; allow sanitizer overhead as for TSan.
	step ctests-vcc   env VCC_BIN="$B" VCC_TIMEOUT_SCALE=6 python3 bench/vcc-ctests.py -j "$J" --suite vcc
	step ctests-vcc-O1 env VCC_BIN="$B" VCC_TIMEOUT_SCALE=6 python3 bench/vcc-ctests.py -j "$J" --suite vcc -O1
	step vir-tests-asan python3 bench/vir-test.py -j "$J" --bin-dir "$B"
	step vir-exposure-asan python3 bench/vir-exposure.py --bin-dir "$B"
	# Hosted atomics use the runner's native libc/libatomic; arm64 is covered above.
	step atomic       python3 bench/vcc-atomic.py --bin-dir "$B" --target x86_64-linux-gnu
	step virgen       python3 bench/virgen-test.py --bin-dir "$B"
	step bitint-replay python3 bench/vcc-bitint-replay.py --bin-dir "$B" --output "$LOGS/bitint-replay-asan"
	step diag         python3 bench/vcc-diag.py -j "$J" --bin-dir "$B"
	step field-uses   python3 bench/vcc-field-uses.py -j "$J" --bin-dir "$B"
	# the C++ front end compiling its run tests: its own memory errors
	step cxx-run      env VCC_BIN="$B" python3 bench/cxx-run.py -j "$J" -O "$CXX_RUN_LEVELS"
	step stress       python3 bench/vcc-stress.py --bin-dir "$B"
	step vccd         python3 bench/vccd-test.py --bin-dir "$B"
	step vlink-bad    python3 bench/vlink-bad.py --bin-dir "$B"
	step vlink-pe-bad python3 bench/vlink-pe-bad.py --bin-dir "$B"
	# the fuzz targets (ASan+UBSan, libFuzzer from libclang-rt-N-dev when present, else test/fuzz/driver.c)
	# build and replay test/fuzz/regress: replay only, no fuzzing; a build break or a failing input fails the job
	step fuzz-regress python3 bench/vccbuild.py -j "$J" fuzz-regress
	;;
tsan)
	build vcc-tsan
	B=$(dirname "$BUILD")/src-tsan
	if [ "$(uname -s)/$(uname -m)" = Linux/x86_64 ]; then
		step vir-x86-tsan python3 bench/vcc-vir-x86.py --bin-dir "$B"
	fi
	# a test's vcc-timeout bounds the normal build; TSan's is 15-20x slower
	# (init_large: 10 s was not enough on the x86-64 runner)
	step ctests-vcc   env VCC_BIN="$B" VCC_TIMEOUT_SCALE=6 python3 bench/vcc-ctests.py -j "$J" --suite vcc
	step task-test    "$B/task-test"
	;;
tsan-vccd)
	# split from tsan for wall time: these two are ~325 s of TSan's ~490 s
	build vcc-tsan
	B=$(dirname "$BUILD")/src-tsan
	step vccd         python3 bench/vccd-test.py --bin-dir "$B"
	step stress-vccd  python3 bench/vcc-stress.py --vccd --bin-dir "$B"
	;;
macos)
	# macOS/arm64 (ci/setup-macos.sh, macos-15 runner, no container): the
	# normal, ASan and TSan builds, vcc's own suite under each, and a
	# self-host smoke test (vcc compiling and linking itself, including a
	# thread_local program: doc/review/vroom PR #1297's Mach-O TLS work).
	step common-test python3 bench/common-test.py -j "$J"
	build vcc
	step task-test "$BUILD/task-test"
	step ctests python3 bench/vcc-ctests.py -j "$J" --suite vcc
	build vcc-asan
	step ctests-asan env VCC_BIN="$(dirname "$BUILD")/src-asan" VCC_TIMEOUT_SCALE=6 python3 bench/vcc-ctests.py -j "$J" --suite vcc
	build vcc-tsan
	step ctests-tsan env VCC_BIN="$(dirname "$BUILD")/src-tsan" VCC_TIMEOUT_SCALE=6 python3 bench/vcc-ctests.py -j "$J" --suite vcc
	step vlink-macho python3 bench/vlink-macho.py --base "$BUILD"
	SEED=$(dirname "$BUILD")/self-seed
	step self-host python3 bench/vccbuild.py -j "$J" --out "$SEED" \
		-D CMAKE_CXX_COMPILER="$BUILD/vcc" -D CMAKE_C_COMPILER="$BUILD/vcc" \
		-D CMAKE_C_COMPILER_WORKS=1 -D CMAKE_CXX_COMPILER_WORKS=1 \
		-D VCC_BUILTIN_READER_CXX=clang++ vcc
	# the shim's vcc/vccd pair is keyed on $UID only (protocol.h
	# vccd_socket_default): a vccd left running from an earlier build (the
	# just-built host vcc, above) would otherwise silently mismatch the
	# self-hosted client's protocol, so stop it first and let the
	# self-hosted vcc start its own
	pkill -f /vccd 2>/dev/null; sleep 1
	step self-host-run sh -c '
		for b in vcc vpp vasm vlink virtest viralloc task-test; do
			# a usage exit is fine; a crash or a missing binary (>= 126) is not
			"$1/$b" --help >/dev/null 2>&1
			rc=$?
			[ "$rc" -lt 126 ] || { echo "$b: exit $rc" >&2; exit 1; }
		done
		"$1/task-test" || exit 1
		printf "#include <cstdio>\nstatic thread_local int x = 42;\nint main() { x++; return x == 43 ? 0 : 1; }\n" > "$2/tls-smoke.cpp"
		"$1/vcc" -c "$2/tls-smoke.cpp" -o "$2/tls-smoke.o" || exit 1
		"$1/vlink" "$2/tls-smoke.o" -o "$2/tls-smoke" -lSystem \
			-syslibroot "$(xcrun --sdk macosx --show-sdk-path)" || exit 1
		"$2/tls-smoke"' sh "$SEED" "$LOGS"
	;;
win64)
	# switched off since 2026-12-03: VIR, the only code generator, has no
	# Windows long double yet (src/codegen/vir/lower-soft-float.cpp)
	skip win64 "Windows is switched off"
	exit 0
	# Windows x64 (doc/PLAN-win64.md WIN9): x86-64 Linux with Wine and the
	# llvm-mingw sysroot (ci/setup-debian.sh win64).  Clang and lld are the
	# oracle only.  The programs that pass are exported with a manifest for
	# the `native` job (bench/win64-native.py on windows-latest).
	build vcc
	X=${CI_WIN64_EXPORT:-$(dirname "$BUILD")/win64-exes}
	rm -rf "$X" "$X.tar.xz"
	step win64-ref     python3 bench/vcc-win64.py --ref-only -j "$J"
	step win64-vlink   python3 bench/vcc-win64.py --vlink-ref -j "$J"
	# GUARD own: vcc's code generator, COFF assembler and own-toolchain mode
	# (vcc compiles, vlink links with libvccrt.a, Wine runs), from the
	# WIN1-WIN5 branch.  Until it is here, the exported programs are clang's
	# objects linked by vlink with libvccrt.a (--vccrt-ref); after, vcc's.
	if has bench/vcc-win64.py "'--own'"; then
		step win64-vccrt python3 bench/vcc-win64.py --vccrt-ref -j "$J"
		step win64-own   python3 bench/vcc-win64.py --own -j "$J" --export "$X"
		# GUARD own+vir: the same through VIR (-O2's SSA path)
		if has bench/vcc-win64.py "'--vir'"; then
			step win64-own-vir python3 bench/vcc-win64.py --own --vir -j "$J"
		else
			skip win64-own-vir "no --vir in bench/vcc-win64.py"
		fi
	else
		step win64-vccrt python3 bench/vcc-win64.py --vccrt-ref -j "$J" --export "$X"
		skip win64-own "no --own in bench/vcc-win64.py (WIN1-WIN5 not merged)"
		skip win64-own-vir "no --own in bench/vcc-win64.py"
	fi
	step vlink-pe-msvc python3 bench/vlink-msvc-directives.py --vlink "$BUILD/vlink"
	step vlink-pe      python3 bench/vlink-pe.py --run
	step vccrt-diff    python3 bench/vccrt-test.py diff --export "$X"
	step vccrt-chkstk  python3 bench/vccrt-test.py chkstk --export "$X"
	step var-coff      python3 bench/var-cmp.py coff -j "$J" -n 300 --bin-dir "$BUILD"
	step vnm-coff      python3 bench/vnm-coff.py -j "$J" --bin-dir "$BUILD"
	# GUARD abi: cross-compiler calls clang/vcc x caller/callee under Wine (WIN2)
	if has bench/vcc-abi.py win64; then
		step abi-win64 python3 bench/vcc-abi.py --target win64
	else
		skip abi-win64 "no --target win64 in bench/vcc-abi.py (WIN2)"
	fi
	# GUARD vas-obj: vasm's COFF cases (WIN4), src/test/vas-obj/{win64,coff}-*.s
	if ls src/test/vas-obj | grep -qE '^(win64|coff)-.*[.]s$'; then
		step vas-obj-coff python3 bench/vas-obj.py
	else
		skip vas-obj-coff "no COFF cases in src/test/vas-obj (WIN4)"
	fi
	# WIN8: zlib and SQLite built by vcc for the target (and zlib's own
	# configure through the vcc shim and vccd), their own tests under Wine
	# against clang's cross build; each skips cleanly without its source.
	if has bench/zlib/run.py win64; then
		step zlib-win64 python3 bench/zlib/run.py --target win64 all
	else
		skip zlib-win64 "WIN8: no win64 in bench/zlib/run.py"
	fi
	if has bench/sqlite/run.py win64; then
		step sqlite-win64 python3 bench/sqlite/run.py --target win64 all
	else
		skip sqlite-win64 "WIN8: no win64 in bench/sqlite/run.py"
	fi
	# the artifact for the native job: one tar.xz (the programs share the
	# CRT, so a solid archive is a fraction of a zip of each)
	step win64-pack    sh -c 'for m in vcc-win64 vccrt-diff vccrt-chkstk; do
		[ -f "$1/$m.manifest.json" ] || { echo "no $m.manifest.json: its step failed"; exit 1; }; done
		tar -C "$(dirname "$1")" -cJf "$1.tar.xz" "$(basename "$1")"' pack "$X"
	[ -f "$X.tar.xz" ] && echo "win64-exes: $(ls "$X"/*.manifest.json | wc -l) manifests, $(find "$X/exe" -name '*.exe' | wc -l) programs, $(du -k "$X.tar.xz" | cut -f1) KiB packed"
	;;
musl)
	# musl as the host (.github/workflows/musl.yml): no __data_start or
	# __libc_malloc (no image zone), musl's CMSG_NXTHDR under -Werror
	build vcc
	step ctests    python3 bench/vcc-ctests.py -j "$J" --vflags "-fvir-verify -fvir-check"
	step ctests-O0 python3 bench/vcc-ctests.py -j "$J" --suite vcc -O0
	;;
*)
	echo "unknown job $JOB"; exit 2;;
esac

if [ -n "$FAILED" ]; then
	echo "$JOB: failed:$FAILED"
	exit 1
fi
echo "$JOB: all passed"
