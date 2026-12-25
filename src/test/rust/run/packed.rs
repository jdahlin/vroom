/* reference.type-layout.repr.alignment.packed: fields that are not aligned,
   and what is made of copies of them */
use std::mem::{align_of, size_of};
#[derive(Clone, Copy, Default, Debug, PartialEq, Eq, PartialOrd, Ord)]
#[repr(packed)]
struct Transition { byte: u8, next: u32, link: u32 }
#[derive(Clone, Copy, Debug, PartialEq)]
#[repr(C, packed(2))]
struct Two { a: u8, b: u64, c: f64, d: u16 }
#[derive(Clone, Copy, Debug, PartialEq)]
struct Pair { a: u32, b: u64 }
#[derive(Clone, Copy, Debug)]
#[repr(C, packed)]
struct Holds { tag: u8, pair: Pair, all: [u32; 3], s: &'static str }
#[repr(packed)]
struct Generic<T> { a: u8, t: T }
impl<T: Copy> Generic<T> { fn get(&self) -> T { self.t } fn set(&mut self, t: T) { self.t = t; } }
fn sum(p: Pair) -> u64 { p.a as u64 + p.b }
struct Loud(u64);
impl Drop for Loud { fn drop(&mut self) { println!("drop {} {}", self.0, &raw const self.0 as usize % 8); } }
#[repr(packed)]
struct Drops { a: u8, x: Loud, b: u8, y: Loud }
#[derive(Clone, Debug, PartialEq, PartialOrd, Default)]
#[repr(packed)]
struct NotCopy(u8, u32, i64);
#[derive(Clone, Copy)]
#[repr(packed)]
union Either { a: u8, b: u64 }
#[derive(Clone, Copy, Debug, PartialEq)]
#[repr(align(16))]
struct Wide([u64; 2]);
fn wide(n: u64) -> Wide { Wide([n, n + 1]) }
struct Outer { n: u64, inner: Transition, m: u64 }
static TABLE: [Transition; 2] = [Transition { byte: 1, next: 2, link: 3 }, Transition { byte: 4, next: 5, link: 6 }];
fn main() {
    println!("{} {} {} {}", size_of::<Transition>(), align_of::<Transition>(), size_of::<Two>(), align_of::<Two>());
    println!("{} {}", size_of::<Holds>(), size_of::<Generic<u64>>());
    let mut all = [Transition::default(); 5];
    for (i, t) in all.iter_mut().enumerate() { t.byte = i as u8; t.next = i as u32 * 1000; t.link += 7; t.link *= i as u32; }
    println!("{:?}", all);
    let t = all[3];
    let Transition { byte, next, link } = t;
    println!("{} {} {} {}", byte, next, link, { t.next });
    println!("{} {}", all[3] == t, all[2] < t);
    let mut two = Two { a: 1, b: u64::MAX - 1, c: 2.5, d: 9 };
    two.b += 1; two.c = two.c * 2.0;
    println!("{:?} {}", two, two == two.clone());
    let mut h = Holds { tag: 1, pair: Pair { a: 2, b: 3 }, all: [4, 5, 6], s: "text" };
    h.pair.b = 8; h.all[1] = 50;
    println!("{:?} {} {} {}", h, sum(h.pair), { h.all }[1], { h.all[2] });
    let p = h.pair; let s = h.s; println!("{:?} {}", p, s.len());
    let mut g = Generic { a: 1, t: 5u64 }; g.set(g.get() + 1); println!("{} {}", g.get(), g.a);
    let at = std::ptr::addr_of!(two.a); println!("{}", unsafe { *at });
    match h { Holds { tag: 1, pair, .. } => println!("{:?}", pair), _ => {} }
    let r = &t.byte; println!("{}", r);

    { let _d = Drops { a: 1, x: Loud(10), b: 2, y: Loud(20) }; println!("made"); }
    let d = Drops { a: 1, x: Loud(30), b: 2, y: Loud(40) };
    let x = d.x; println!("moved {} {}", x.0, d.a + d.b); drop(x); println!("then");
    let n = NotCopy(1, 2, -3); let m = n.clone();
    println!("{:?} {} {} {:?}", m, n == m, n < NotCopy(1, 3, 0), NotCopy::default());
    let mut e = Either { b: 0x0102 }; unsafe { e.a += 1; }
    println!("{} {} {:x}", size_of::<Either>(), align_of::<Either>(), unsafe { e.b });
    let mut o = Outer { n: 1, inner: t, m: 2 }; o.inner.link = 77; o.inner.next -= 1;
    println!("{} {} {} {}", o.n, { o.inner.link }, { o.inner.next }, o.m);
    println!("{:?} {}", TABLE[1], { TABLE[0].link });
    let add = |k: u32| t.next + k; println!("{}", add(1));
    let mut count = || { o.inner.link += 1; o.inner.link }; count(); println!("{}", count());
    let moved = move || t.link; println!("{}", moved());
    println!("{:?}", wide(3));
    let i = 2; println!("{}", { h.all[i] }); h.all[i] += 5; println!("{}", { h.all[i] });
}
