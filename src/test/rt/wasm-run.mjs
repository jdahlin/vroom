// vtest's launcher for the WebAssembly targets (wasm32|wasm64-unknown-emscripten, doc/PLAN-wasm.md W3):
// many modules in one node process, each judged by its exit status and what it wrote.
//
//   node wasm-run.mjs [--wasm64] [--pthread-layout STACK,SIZE] --results FILE MANIFEST
//
// MANIFEST has one case per line, fields apart by \x1f:
//   ID  MODULE  STDOUT-FILE  STDERR-FILE  STDIN-FILE|""  TIMEOUT-MS  ARGV0  ARG...
// FILE gets one line per case as it ends: ID \t STATUS \t CODE \t MILLISECONDS, where STATUS is
//   ok       CODE is the exit status
//   signal   the module trapped: CODE 4 (unreachable, abort), 11 (out of bounds, stack exhausted) or 8 (division)
//   timeout  it ran past its limit and was stopped
//   load     it could not be compiled or instantiated (the reason is in STDERR-FILE)
//
// The modules are emscripten's standalone ones (-sSTANDALONE_WASM: `_start`, WASI imports), so no
// JavaScript of emscripten's is needed; what is here is those imports and, for a module linked with
// -pthread (shared memory), the few `env` imports that start a thread: a thread is a worker with the
// same module and memory.  A case runs in a worker of its own thread so that a loop can be stopped:
// the worker is reused until a case has to be killed.
import { Worker, isMainThread, parentPort, workerData } from 'node:worker_threads';
import fs from 'node:fs';
import crypto from 'node:crypto';

const self_url = new URL(import.meta.url);

// --- WASI errno values the imports return
const ESUCCESS = 0, EBADF = 8, EINVAL = 28, ENOSYS = 52, ESPIPE = 70;

// control block shared by the launcher, the case's worker and its threads
const CTL_STATE = 0, CTL_CODE = 1; // state: 0 running, 1 exited (code), 2 trapped (code: the signal)

const thread_stack_bytes = 2 * 1024 * 1024; // of a thread made without a size of its own

class ExitNow {
    constructor(code) { this.code = code; }
}

function park() {
    // never returns: the launcher ends this worker
    const quiet = new Int32Array(new SharedArrayBuffer(4));
    for (;;) Atomics.wait(quiet, 0, 0);
}

function trap_signal(error) {
    const text = String(error && error.message);
    if (error instanceof RangeError || /out of bounds|null function|table index|signature mismatch|stack/i.test(text))
        return 11;
    if (/divide by zero|integer overflow|unrepresentable/i.test(text))
        return 8;
    return 4;
}

// the imports of one instance.  `wide`: a wasm64 module, whose pointers and sizes are i64 (BigInt here)
function make_imports(module, job, ctl, memory_box, thread) {
    const wide = job.wide;
    const pointer_size = wide ? 8 : 4;
    const num = (v) => Number(v);
    const view = () => new DataView(memory_box.memory.buffer);
    const bytes = (at, length) => new Uint8Array(memory_box.memory.buffer, at, length);
    const read_pointer = (v, at) => (wide ? Number(v.getBigUint64(at, true)) : v.getUint32(at, true));
    const write_size = (v, at, value) => {
        if (wide) v.setBigUint64(at, BigInt(value), true);
        else v.setUint32(at, value, true);
    };
    const encoder = new TextEncoder();
    const argv = job.argv.map((a) => encoder.encode(a + '\0'));

    function leave(code) {
        // `exit` under the program's own frames, or in a thread: unwinding them here would run their
        // cleanups (wasm's catch_all sees a JavaScript exception), which exit() does not do
        Atomics.store(ctl, CTL_CODE, code);
        Atomics.store(ctl, CTL_STATE, 1);
        Atomics.notify(ctl, CTL_STATE);
        park();
    }

    const wasi = {
        args_sizes_get(pcount, psize) {
            const v = view();
            write_size(v, num(pcount), argv.length);
            write_size(v, num(psize), argv.reduce((n, a) => n + a.length, 0));
            return ESUCCESS;
        },
        args_get(pargv, pbuffer) {
            let at = num(pbuffer);
            const v = view();
            argv.forEach((a, i) => {
                write_size(v, num(pargv) + i * pointer_size, at);
                bytes(at, a.length).set(a);
                at += a.length;
            });
            return ESUCCESS;
        },
        environ_sizes_get(pcount, psize) {
            const v = view();
            write_size(v, num(pcount), 0);
            write_size(v, num(psize), 0);
            return ESUCCESS;
        },
        environ_get() { return ESUCCESS; },
        fd_write(fd, iovs, count, pwritten) {
            const out = fd === 1 ? job.out_fd : fd === 2 ? job.err_fd : -1;
            if (out < 0) return EBADF;
            let total = 0;
            for (let i = 0; i < num(count); i++) {
                const v = view();
                const at = read_pointer(v, num(iovs) + i * 2 * pointer_size);
                const length = read_pointer(v, num(iovs) + i * 2 * pointer_size + pointer_size);
                // (a copy: the memory may be shared, and a write takes a plain buffer)
                const chunk = Buffer.from(bytes(at, length));
                for (let done = 0; done < length;) done += fs.writeSync(out, chunk, done, length - done);
                total += length;
            }
            write_size(view(), num(pwritten), total);
            return ESUCCESS;
        },
        fd_read(fd, iovs, count, pread) {
            if (fd !== 0) return EBADF;
            let total = 0;
            for (let i = 0; i < num(count) && job.in_fd >= 0; i++) {
                const v = view();
                const at = read_pointer(v, num(iovs) + i * 2 * pointer_size);
                const length = read_pointer(v, num(iovs) + i * 2 * pointer_size + pointer_size);
                const chunk = Buffer.alloc(length);
                const got = fs.readSync(job.in_fd, chunk, 0, length, null);
                bytes(at, got).set(chunk.subarray(0, got));
                total += got;
                if (got < length) break;
            }
            write_size(view(), num(pread), total);
            return ESUCCESS;
        },
        fd_close() { return ESUCCESS; },
        fd_sync() { return ESUCCESS; },
        fd_seek() { return ESPIPE; },
        fd_fdstat_get(fd, pstat) {
            if (fd > 2) return EBADF;
            const v = view();
            const at = num(pstat);
            for (let i = 0; i < 24; i++) v.setUint8(at + i, 0);
            v.setUint8(at, 0); // filetype unknown: a pipe or a file, never a terminal
            return ESUCCESS;
        },
        clock_time_get(id, precision, ptime) {
            let now = process.hrtime.bigint();
            if (id === 0) now = BigInt(Date.now()) * 1000000n;
            view().setBigUint64(num(ptime), now, true);
            return ESUCCESS;
        },
        clock_res_get(id, pres) {
            view().setBigUint64(num(pres), 1000n, true);
            return ESUCCESS;
        },
        random_get(buffer, length) {
            const chunk = Buffer.alloc(num(length));
            crypto.randomFillSync(chunk);
            bytes(num(buffer), num(length)).set(chunk);
            return ESUCCESS;
        },
        sched_yield() { return ESUCCESS; },
        proc_exit(code) {
            if (thread || /\b(__main_void|__main_argc_argv|__original_main|main)\b/.test(new Error().stack))
                leave(code);
            throw new ExitNow(code);
        },
    };

    const env = {
        emscripten_notify_memory_growth() {},
        // --- threads (emscripten's libpthread.js, cut down to what a worker per thread needs)
        _emscripten_init_main_thread_js(self) {
            memory_box.instance.exports._emscripten_thread_init(self, 0, 1, 1, thread_stack_bytes, 0);
            memory_box.instance.exports._emscripten_tls_init();
        },
        __pthread_create_js(self, attributes, start, argument) {
            const worker = new Worker(self_url, {
                workerData: {
                    role: 'thread', module, memory: memory_box.memory, ctl: ctl.buffer,
                    job, self, start, argument,
                },
            });
            worker.unref();
            return 0;
        },
        _emscripten_thread_cleanup() {},
        _emscripten_thread_set_strongref() {},
        _emscripten_thread_mailbox_await() {},
        _emscripten_notify_mailbox_postmessage() {},
        _emscripten_receive_on_main_thread_js() { return 0; },
        emscripten_check_blocking_allowed() {},
        emscripten_exit_with_live_runtime() { park(); },
    };

    const imports = { wasi_snapshot_preview1: {}, env: {} };
    for (const want of WebAssembly.Module.imports(module)) {
        if (want.kind === 'memory') {
            imports[want.module] ??= {};
            imports[want.module][want.name] = memory_box.memory;
            continue;
        }
        if (want.kind !== 'function') continue;
        const table = want.module === 'wasi_snapshot_preview1' ? wasi : want.module === 'env' ? env : {};
        let found = table[want.name];
        if (!found && want.module === 'wasi_snapshot_preview1') found = () => ENOSYS;
        if (!found)
            found = () => {
                throw new WebAssembly.RuntimeError(`the launcher has no import ${want.module}.${want.name}`);
            };
        imports[want.module] ??= {};
        imports[want.module][want.name] = found;
    }
    return imports;
}

// the memory a module linked with --import-memory --shared-memory wants (its limits are in the import section,
// which the JavaScript API does not show: read them there)
function imported_memory(binary, wide) {
    let at = 8;
    const leb = () => {
        let value = 0n, shift = 0n;
        for (;;) {
            const b = binary[at++];
            value |= BigInt(b & 0x7f) << shift;
            shift += 7n;
            if (!(b & 0x80)) return value;
        }
    };
    while (at < binary.length) {
        const id = binary[at++];
        const size = Number(leb());
        const end = at + size;
        if (id !== 2) { at = end; continue; }
        for (let n = Number(leb()); n > 0; n--) {
            for (let name = 0; name < 2; name++) { // the module's name, the field's
                const length = Number(leb());
                at += length;
            }
            const kind = binary[at++];
            if (kind === 0) leb(); // a function: its type
            else if (kind === 1) { // a table: element type, limits
                at++;
                const flags = Number(leb());
                leb();
                if (flags & 1) leb();
            } else if (kind === 3) at += 2; // a global: type, mutability
            else if (kind === 4) { // a tag: attribute, type
                at++;
                leb();
            } else if (kind === 2) {
                const flags = Number(leb());
                const initial = leb();
                const maximum = flags & 1 ? leb() : undefined;
                const description = { shared: (flags & 2) !== 0 };
                if (wide) {
                    description.address = 'i64';
                    description.initial = initial;
                    if (maximum !== undefined) description.maximum = maximum;
                } else {
                    description.initial = Number(initial);
                    if (maximum !== undefined) description.maximum = Number(maximum);
                }
                return new WebAssembly.Memory(description);
            }
        }
        return null;
    }
    return null;
}

function report_trap(job, error) {
    try {
        fs.writeSync(job.err_fd, `wasm trap: ${error && error.stack ? error.stack : error}\n`);
    } catch { /* (the file is the launcher's to close) */ }
}

// --- a thread of a case: the same module and memory, its entry point, then the thread's exit
function thread_main() {
    const { module, memory, job, self, start, argument } = workerData;
    const ctl = new Int32Array(workerData.ctl);
    const box = { memory, instance: null };
    try {
        box.instance = new WebAssembly.Instance(module, make_imports(module, job, ctl, box, true));
        const x = box.instance.exports;
        const v = new DataView(memory.buffer);
        const [stack_at, size_at] = job.pthread_layout;
        const here = Number(self);
        const high = job.wide ? v.getBigUint64(here + stack_at, true) : v.getUint32(here + stack_at, true);
        const size = job.wide ? v.getBigUint64(here + size_at, true) : v.getUint32(here + size_at, true);
        x.emscripten_stack_set_limits(high, high - size);
        x._emscripten_stack_restore(high);
        x._emscripten_thread_init(self, 0, 0, 1, 0, 0);
        x._emscripten_tls_init();
        const result = x.__indirect_function_table.get(job.wide ? BigInt(start) : start)(argument);
        x._emscripten_thread_exit(result);
    } catch (error) {
        report_trap(job, error);
        Atomics.store(ctl, CTL_CODE, trap_signal(error));
        Atomics.store(ctl, CTL_STATE, 2);
        Atomics.notify(ctl, CTL_STATE);
        park();
    }
}

// --- the worker that runs cases, one after another
function runner_main() {
    parentPort.on('message', (job) => {
        const ctl = new Int32Array(job.ctl);
        let result = { status: 'ok', code: 0 };
        try {
            const binary = fs.readFileSync(job.module);
            const module = new WebAssembly.Module(binary);
            const box = { memory: imported_memory(binary, job.wide), instance: null };
            const imports = make_imports(module, job, ctl, box, false);
            box.instance = new WebAssembly.Instance(module, imports);
            if (!box.memory) box.memory = box.instance.exports.memory;
            const start = box.instance.exports._start;
            if (!start) throw new Error('the module exports no _start');
            job.loaded = true;
            try {
                start();
            } catch (error) {
                if (error instanceof ExitNow) result.code = error.code;
                else {
                    report_trap(job, error);
                    result = { status: 'signal', code: trap_signal(error) };
                }
            }
            result.threads = box.memory.buffer instanceof SharedArrayBuffer;
        } catch (error) {
            if (job.loaded) {
                report_trap(job, error);
                result = { status: 'signal', code: trap_signal(error) };
            } else {
                try { fs.writeSync(job.err_fd, `wasm load: ${error}\n`); } catch { /* */ }
                result = { status: 'load', code: 1 };
            }
        }
        parentPort.postMessage(result);
    });
}

// --- the launcher
async function launcher_main() {
    let wide = false, results_path = null, manifest_path = null, pthread_layout = [0, 0];
    const args = process.argv.slice(2);
    for (let i = 0; i < args.length; i++) {
        if (args[i] === '--wasm64') wide = true;
        else if (args[i] === '--results') results_path = args[++i];
        else if (args[i] === '--pthread-layout') pthread_layout = args[++i].split(',').map(Number);
        else manifest_path = args[i];
    }
    if (!results_path || !manifest_path) {
        process.stderr.write('usage: node wasm-run.mjs [--wasm64] [--pthread-layout A,B] --results FILE MANIFEST\n');
        process.exit(2);
    }
    const results = fs.openSync(results_path, 'w');
    const lines = fs.readFileSync(manifest_path, 'utf8').split('\n').filter((l) => l.length);
    let runner = null;
    for (const line of lines) {
        const [id, module, out_path, err_path, in_path, limit, ...argv] = line.split('\x1f');
        const job = {
            module, wide, pthread_layout, argv,
            out_fd: fs.openSync(out_path, 'w'),
            err_fd: fs.openSync(err_path, 'w'),
            in_fd: in_path ? fs.openSync(in_path, 'r') : -1,
            ctl: new SharedArrayBuffer(8),
        };
        const ctl = new Int32Array(job.ctl);
        const started = process.hrtime.bigint();
        if (!runner) runner = new Worker(self_url, { workerData: { role: 'runner' } });
        const worker = runner;
        const result = await new Promise((resolve) => {
            let timer = null, settled = false;
            const done = (r) => {
                if (settled) return;
                settled = true;
                clearTimeout(timer);
                worker.removeAllListeners('message');
                worker.removeAllListeners('error');
                worker.removeAllListeners('exit');
                resolve(r);
            };
            timer = setTimeout(() => done({ status: 'timeout', code: 0, kill: true }), Number(limit) || 20000);
            worker.on('message', (r) => done(r));
            worker.on('error', (e) => {
                try { fs.writeSync(job.err_fd, `wasm launcher: ${e && e.stack ? e.stack : e}\n`); } catch { /* */ }
                done({ status: 'signal', code: e instanceof RangeError ? 11 : 4, kill: true });
            });
            worker.on('exit', () => done({ status: 'signal', code: 9, kill: true }));
            // exit() below the program's frames or a thread's trap: the control block says so
            Atomics.waitAsync(ctl, CTL_STATE, 0).value.then(() => {
                const state = Atomics.load(ctl, CTL_STATE);
                if (state === 1) done({ status: 'ok', code: Atomics.load(ctl, CTL_CODE), kill: true });
                else if (state === 2) done({ status: 'signal', code: Atomics.load(ctl, CTL_CODE), kill: true });
            });
            worker.postMessage(job);
        });
        if (result.kill || result.threads) {
            // (a module with threads: its workers go with the one that made them)
            await worker.terminate();
            runner = null;
        }
        // (release a waitAsync nobody will settle)
        Atomics.store(ctl, CTL_STATE, 3);
        Atomics.notify(ctl, CTL_STATE);
        fs.closeSync(job.out_fd);
        fs.closeSync(job.err_fd);
        if (job.in_fd >= 0) fs.closeSync(job.in_fd);
        const milliseconds = Number(process.hrtime.bigint() - started) / 1e6;
        const code = result.status === 'ok' ? result.code & 0xff : result.code;
        fs.writeSync(results, `${id}\t${result.status}\t${code}\t${milliseconds.toFixed(1)}\n`);
    }
    fs.closeSync(results);
    process.exit(0);
}

if (isMainThread) launcher_main();
else if (workerData.role === 'thread') thread_main();
else runner_main();
