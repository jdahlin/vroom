// Values with destructors that move: each is dropped once, where rustc does.
struct D(&'static str);
impl Drop for D { fn drop(&mut self) { println!("drop {}", self.0); } }
struct P { a: D, b: D, n: i32 }
enum E { One(D), Two(D, D), None }
fn takes(d: D) { println!("takes {}", d.0); }
fn make(s: &'static str) -> D { println!("make {s}"); D(s) }
fn pass(d: D) -> D { d }
fn early(c: bool) -> Option<D> { let a = D("ea"); let b = D("eb"); if c { return Some(a); } let _x = b; None }
fn pair(_: D, (x, _): (D, D)) { println!("pair {}", x.0); }
fn maybe(c: bool) { let d = D("maybe"); if c { takes(d); } println!("end maybe"); }
fn q(o: Option<D>) -> Option<i32> { let d = o?; println!("q {}", d.0); Some(1) }
fn two(a: D, b: Option<i32>) -> Option<i32> { Some(b? + a.0.len() as i32) }
fn operands(c: Option<D>) -> Option<(D, D)> { Some((make("op1"), c?)) }
fn main() {
    let a = D("a"); takes(a); let b = pass(D("b")); println!("b {}", b.0);
    { let p = P { a: D("pa"), b: D("pb"), n: 3 }; takes(p.a); println!("n {}", p.n); }
    { let t = (D("t0"), D("t1")); let (x, _) = t; println!("x {}", x.0); }
    { let (x, _) = (D("u0"), D("u1")); println!("x {}", x.0); }
    early(true); early(false); pair(D("p0"), (D("p1"), D("p2"))); maybe(true); maybe(false);
    make("temp"); println!("after temp"); let _ = make("wild"); println!("after wild"); let _y = make("y");
    println!("{}", make("arg").0.len());
    q(Some(D("q"))); q(None); two(D("two"), None); two(D("two2"), Some(1)); operands(None); operands(Some(D("op2")));
    let mut m = D("m1"); m = D("m2"); println!("assigned"); m = make("m3");
    for e in [E::One(D("e1")), E::Two(D("e2"), D("e3")), E::None] { match e { E::One(x) => println!("one {}", x.0), E::Two(_, y) => println!("two {}", y.0), E::None => println!("none") } println!("next"); }
    for d in [D("g0"), D("g1"), D("g2")] { if d.0 == "g1" { break; } println!("g {}", d.0); }
    let late; if m.0.len() == 2 { late = D("late"); println!("{}", late.0); }
    let c = D("cap"); let f = move || { let c = &c; println!("in {}", c.0) }; f(); f(); drop(f); println!("f gone");
    let c = D("once"); let f = move || takes(c); f(); println!("once done");
    if let Some(D(s)) = &Some(D("iflet")) { println!("{s}"); } else { println!("no"); }
    if let Some(d) = Some(D("own")) && d.0.len() == 9 { println!("never"); } else { println!("else"); }
    let r = &make("ext"); println!("r {}", r.0);
    let s = P { a: D("sa"), ..P { a: D("ba"), b: D("bb"), n: 7 } }; println!("s {}", s.n);
    let mut i = 0; let mut k = D("k0"); while i < 3 { let old = std::mem::replace(&mut k, D(["k1", "k2", "k3"][i])); println!("old {}", old.0); i += 1; if i == 2 { continue; } println!("w"); }
    let v = loop { let l = D("loop"); if i == 3 { break l; } }; println!("v {}", v.0);
    match (D("m0"), 5) { (d, n) if n == 4 => println!("4 {}", d.0), (d, 5) => println!("5 {}", d.0), _ => {} }
    let z; z = D("z"); let _ = z; println!("still");
    let Some(w) = Some(D("letelse")) else { return }; println!("end {}", w.0);
}
