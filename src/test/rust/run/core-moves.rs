/* rust-run-needs: core */
// The same through closures, patterns, RefCell's guards and ManuallyDrop.
use std::cell::{Cell, RefCell}; use std::mem;
struct D(u32);
impl Drop for D { fn drop(&mut self) { println!("drop {}", self.0); } }
struct G<T>(T, D); struct W { d: D } impl Drop for W { fn drop(&mut self) { println!("w {}", self.d.0); } }
fn once<F: FnOnce() -> u32>(f: F) -> u32 { let r = f(); println!("called"); r }
fn many<F: FnMut()>(mut f: F) { f(); f(); println!("many"); }
fn shared<F: Fn()>(f: F) { f(); println!("shared"); }
fn compose<A, B, C>(f: impl Fn(A) -> B, g: impl Fn(B) -> C) -> impl Fn(A) -> C { move |x| g(f(x)) }
trait T { fn n(&self) -> u32; } impl T for D { fn n(&self) -> u32 { self.0 } } impl T for u8 { fn n(&self) -> u32 { 8 } }
fn mk<X>(x: X, c: bool) -> Option<X> { if c { None } else { Some(x) } }
fn both(a: Option<D>, b: Option<D>) -> u32 { match (a, b) { (Some(x), None) | (None, Some(x)) => { println!("one"); x.0 } (Some(x), Some(y)) if x.0 == y.0 => { println!("same"); 1 } (Some(x), Some(_)) => { println!("first"); x.0 } (None, None) => 0 } }
fn res(n: u32) -> Result<D, D> { if n % 2 == 0 { Ok(D(n)) } else { Err(D(n)) } }
fn chain(a: u32, b: u32) -> Result<(D, D), D> { let x = res(a)?; let y = res(b)?; Ok((x, y)) }
#[derive(Clone, Debug)] struct C(u32); impl Drop for C { fn drop(&mut self) { println!("c {}", self.0); } }
#[derive(Clone)] struct CC { a: C, b: [C; 2], o: Option<C> }
fn nested() { let a = ((D(1), D(2)), (D(3), D(4))); let ((_, b), _) = a; println!("b {}", b.0); let c = a.1.0; println!("c {}", c.0); }
fn arr() { let [a, .., b] = [D(1), D(2), D(3), D(4)]; println!("{} {}", a.0, b.0); let [_, r @ ..] = [D(5), D(6), D(7)]; println!("{}", r[1].0); }
fn reinit() { let mut p = (D(1), D(2)); for i in 0..3 { if i == 2 { println!("ret"); return; } mem::drop(p.0); p.0 = D(10 + i); println!("i {i}"); } }
fn state(mut n: u32) { let mut d = D(100); loop { if n == 0 { println!("out"); return; } let t = d; println!("t {}", t.0); d = D(n); n -= 1; } }
fn ret_tail(r: &RefCell<u32>) -> u32 { *r.borrow() }
fn main() {
    let d = D(1); println!("{}", once(move || { let e = d; e.0 })); let d = D(2); println!("{}", once(move || d.n()));
    let d = D(3); many(move || println!("m {}", d.n())); let d = D(4); shared(move || println!("s {}", d.n()));
    let d = D(5); let f = compose(move |x: u32| x + d.n(), |y| y * 2); println!("{}", f(1));
    drop(mk(D(6), true)); println!("--"); drop(mk(D(7), false)); let g = G(G(1, D(8)), D(9)); let G(G(n, _), _) = g; println!("n {n}");
    both(Some(D(1)), None); both(None, Some(D(2))); both(Some(D(3)), Some(D(3))); both(Some(D(4)), Some(D(5))); both(None, None);
    println!("chain"); let _ = chain(2, 4); let _ = chain(2, 3); let _ = chain(1, 2); println!("nested"); nested(); arr(); reinit(); state(2);
    let x: &dyn T = &D(20); println!("{}", x.n()); let w = W { d: D(21) }; println!("w {}", w.d.0);
    let c = CC { a: C(1), b: [C(2), C(3)], o: Some(C(4)) }; let e = c.clone(); mem::drop(c); println!("cloned {:?}", e.o); mem::forget(e);
    let r = RefCell::new(5); { *r.borrow_mut() += 1; let b = r.borrow(); println!("{} {}", *b, r.try_borrow_mut().is_err()); } println!("{} {}", ret_tail(&r), r.try_borrow_mut().is_ok());
    let t = match res(4) { Ok(d) => d.0, Err(d) => d.0 + 1 }; println!("{t}"); let mut o = Some(D(30)); let k = o.take(); println!("{} {}", o.is_none(), k.is_some()); o = k; println!("back"); o = None; println!("none {}", o.is_none());
    let m = std::mem::ManuallyDrop::new(D(31)); println!("{}", m.0); let i = std::mem::ManuallyDrop::into_inner(m); println!("i {}", i.0);
    if let (Some(a), Some(b)) = (Some(D(40)), mk(D(41), true)) { println!("{} {}", a.0, b.0); } println!("w"); let mut it = 0; while let Some(d) = mk(D(50 + it), it == 2) { println!("while {}", d.0); it += 1; if it == 1 { continue; } }
    let mut s = [D(70), D(71)]; s[0] = D(72); s.swap(0, 1); println!("{}", s[0].0); let n = !matches!(res(80), Err(_)) && res(81).is_err(); println!("{n}");
    let v = { let t = D(90); let u = &D(91); t.0 + u.0 }; println!("{v}"); let _c = Cell::new(1); let y = 'l: { let _k = D(92); if v > 1 { break 'l 5; } 6 }; println!("{y}");
}
