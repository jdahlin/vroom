// Smoke test for a d8 built partly by vcc (bench/v8/link.py): the output must
// equal the clang build's.
print("hello", 1 + 2, 0.1 + 0.2, 1e21, -0, 2 ** 53, 123456789n ** 3n);

function counter() { let n = 0; return () => ++n; }
const next = counter();
next(); next();
print("closure", next());

const data = {a: [1, 2.5, "three", null, true], b: {c: "å中"}};
const text = JSON.stringify(data);
print(text, JSON.stringify(JSON.parse(text)) === text);
print(JSON.stringify(data, null, 2));

const re = /(?<year>\d{4})-(\d\d)-(\d\d)/g;
for (const m of "2024-01-31 and 1999-12-01".matchAll(re))
  print(m.groups.year, m[2], m[3], m.index);
print("aaa123bbb".replace(/\d+/, (d) => d * 2), /(a+)+b$/.test("aaaaaaaaac"));

// Hot loops, so that the baseline and optimizing compilers run.
function fib(n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
print("fib", fib(27));
function sum(a) { let s = 0; for (let i = 0; i < a.length; i++) s += a[i]; return s; }
const ints = Array.from({length: 1000}, (_, i) => i);
const doubles = ints.map((x) => x / 7);
let r = 0;
for (let i = 0; i < 2000; i++) r = sum(ints) + sum(doubles);
print("sum", r);

class A { #x; constructor(x) { this.#x = x; } get x() { return this.#x; } }
print(new A(42).x, [...new Map([[1, 2], [3, 4]])].join(";"));
print([5, 1, 4, 2, 3].sort().join(), Math.sin(1e6), Math.pow(2, 0.5));
print(parseFloat("3.14159e2"), (1234.5678).toFixed(2), (255).toString(16));
print(new Date(0).toISOString(), String(Symbol("s")), typeof null);

let keep = [];
for (let i = 0; i < 200000; i++) {
  const o = {i, s: "s" + i, a: [i]};
  if (i % 1000 === 0) keep.push(o);
}
gc_done = keep.reduce((s, o) => s + o.a[0], 0);
print("alloc", gc_done);

function* gen() { yield 1; yield 2; }
print([...gen()].join());
(async () => { await null; print("async done"); })();
try { null.f(); } catch (e) { print(e.constructor.name, e.message); }

// (func (export "add") (param i32 i32) (result i32) local.get 0 local.get 1 i32.add)
const wasm = new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0, 1, 7, 1, 96, 2, 127,
  127, 1, 127, 3, 2, 1, 0, 7, 7, 1, 3, 97, 100, 100, 0, 0, 10, 9, 1, 7, 0, 32,
  0, 32, 1, 106, 11]);
const add = new WebAssembly.Instance(new WebAssembly.Module(wasm)).exports.add;
let w = 0;
for (let i = 0; i < 100000; i++) w = add(w, i);
print("wasm", w);
