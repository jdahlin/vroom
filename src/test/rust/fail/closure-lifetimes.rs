/* What a closure asks of the lifetimes it is called with, and of those around it */
/* rust-fail-flags: --edition=2021 */
struct Cell<T>(*mut T);
impl<T> Cell<T> { fn set(&self, _x: T) {} }
fn call<'a, F: FnMut(&u32)>(f: F) {}
fn give<F: for<'x> Fn(&'x u32) -> &'x u32>(f: F) {}
fn stat(x: &'static u32) {}
fn a() { let f = |x: &i32| x; }
fn c() { let mut v: &u32 = &1; call(|x| v = x); }
fn d() { call(|x| stat(x)); }
fn e<'a>(y: &'a u32) { give(|x| y); }
fn f<'a, 'b>(y: &'a u32, z: &'b u32) { let mut q = y; let mut g = || q = z; g(); }
fn g<'a>(y: &'a u32) { let g = || stat(y); }
fn h(y: &u32) { let g = || stat(y); }
fn i<'a, 'b>(y: &'a u32, z: &'b u32) -> &'b u32 { let g = || y; g() }
fn j() { let mut v = &1; { let x = 2; let mut c = || v = &x; c(); } drop(v); }
fn k() { let mut v = &1; let mut c = || { let x = 2; v = &x; }; c(); drop(v); }
fn l() { let mut v = 1; let mut c = || &mut v; c(); }
fn m() { let mut v = 1; let mut c = move || &mut v; c(); }
fn o<'a>(y: &'a u32) { call(|x| { let z: &'a u32 = x; }); }
fn p() { let c = |x: &mut u32, y: &mut u32| -> &mut u32 { x }; }
fn r<'a, 'b>(x: &'a u32, y: &'b u32) { let c = |z: &'a u32| -> &'b u32 { z }; }
fn t<'a>(c: Cell<&'a u32>) { call(|x| c.set(x)); }
fn u(c: Cell<&u32>, y: &u32) { let g = || c.set(y); }
struct List<'a>(&'a u32);
impl<'a> List<'a> { fn put(&mut self, x: &'a u32) { self.0 = x; } }
fn own(mut v: List) { call(|x| v.put(x)); }
fn late() { let mut v = List(&1); let mut c = |x| v.put(x); { let y = 1; c(&y); } c(&2); }
fn annotated<'a>(y: &'a u32) { call(|x: &'a u32| {}); }
/* (what holds is taken) */
fn right<'a>(y: &'a u32, mut v: List<'a>) -> u32 {
    let mut c = |x| v.put(x);
    c(y);
    c(y);
    give(|x| x);
    let first = |x: &'a u32| -> &'a u32 { x };
    let mut last = 0;
    call(|x| last = *x);
    *first(y) + last
}
fn main() {}
