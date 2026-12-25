// &K lives as long as the program if K's value has nothing to drop, however
// that value is computed
struct D(i32);
impl Drop for D {
    fn drop(&mut self) {
        println!("-{}", self.0);
    }
}
struct O {
    o: Option<D>,
    n: i32,
}
struct W {
    d: Option<D>,
    n: u32,
}
enum E {
    A(u8),
    C { d: Option<D>, k: u16 },
}
const X: O = O { o: None, n: 1 };
const BLOCK: (Option<D>, u32) = {
    let x = (None, 5);
    x
};
const IF: (Option<D>, u32) = if true { (None, 6) } else { (None, 1) };
const MATCH: (Option<D>, u32) = match 3 {
    3 => (None, 7),
    _ => (None, 1),
};
const BASE: O = O { n: 8, ..X };
const DEEP: [(u8, W); 2] = {
    let a = [(1, W { d: None, n: 4 }), (2, W { d: None, n: 5 })];
    a
};
const NEST: Option<Option<D>> = {
    let a = Some(None);
    a
};
const BAD: Result<D, u32> = {
    let a = Err(9);
    a
};
const EA: E = {
    let a = E::A(4);
    a
};
const EC: E = {
    let a = E::C { d: None, k: 9 };
    a
};
const FULL: W = {
    let w = W { d: Some(D(1)), n: 3 };
    w
};
impl O {
    const Z: O = O { o: None, n: 9 };
    fn whole() -> &'static O {
        &Self::Z
    }
    fn part() -> &'static i32 {
        &Self::Z.n
    }
    fn named() -> &'static O {
        &O::Z
    }
    fn inside() -> &'static (O, i32) {
        &(O::Z, 1)
    }
}
struct G<A>(A);
impl<A: 'static> G<A> {
    const N: (Option<A>, i32) = (None, 12);
    fn n() -> &'static (Option<A>, i32) {
        &Self::N
    }
}
fn block() -> &'static (Option<D>, u32) {
    &BLOCK
}
fn if_() -> &'static (Option<D>, u32) {
    &IF
}
fn match_() -> &'static (Option<D>, u32) {
    &MATCH
}
fn base() -> &'static O {
    &BASE
}
fn deep() -> &'static [(u8, W); 2] {
    &DEEP
}
fn deep_part() -> &'static u32 {
    &DEEP[1].1.n
}
fn nest() -> &'static Option<Option<D>> {
    &NEST
}
fn bad() -> &'static Result<D, u32> {
    &BAD
}
fn variants() -> (&'static E, &'static E) {
    (&EA, &EC)
}
fn inline() -> &'static (Option<D>, u32) {
    &const {
        let x = (None, 10);
        x
    }
}
fn inline_part() -> &'static u32 {
    &const {
        let x = (None::<D>, 11u32);
        x
    }
    .1
}
fn stomp() -> u32 {
    let a = [9u32; 256];
    let mut s = 0;
    for x in &a {
        s += *x;
    }
    s
}
fn main() {
    let a = (block(), if_(), match_(), base(), inline(), inline_part());
    let b = (O::whole(), O::part(), O::named(), O::inside(), G::<D>::n());
    let c = (deep(), deep_part(), nest(), bad(), variants());
    println!("{}", stomp());
    println!("{} {} {} {} {} {}", a.0.1, a.1.1, a.2.1, a.3.n, a.4.1, a.5);
    println!("{} {} {} {} {}", b.0.n, b.1, b.2.n, b.3.0.n + b.3.1, b.4.1);
    println!("{} {}", b.0.o.is_none(), b.4.0.is_none());
    println!("{} {} {}", c.0[0].1.n, c.0[1].0, c.1);
    println!("{}", c.2.is_some());
    if let Err(n) = c.3 {
        println!("{n}");
    }
    if let (E::A(n), E::C { d, k }) = c.4 {
        println!("{n} {} {k}", d.is_none());
    }
    // one that has a destructor to run is a copy, and is dropped
    let r = &FULL;
    println!("{}", r.n);
    println!("{}", FULL.n);
    println!("end");
}
