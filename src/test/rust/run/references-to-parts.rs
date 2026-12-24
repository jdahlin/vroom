// a shared reference to a part of a constant, or to what could be one, lives
// as long as the program: none is to a copy in the function that made it

struct Inner {
    a: u32,
    b: [u32; 4],
}
struct Outer {
    x: u8,
    inner: Inner,
    pair: (u16, [u8; 3]),
}
const K: Outer = Outer { x: 1, inner: Inner { a: 7, b: [10, 11, 12, 13] }, pair: (5, [6, 7, 8]) };
const T: [u32; 3] = [4, 5, 6];

struct Holds {
    r: &'static u32,
    s: &'static [u32],
}
fn holds() -> Holds {
    Holds { r: &K.inner.a, s: &K.inner.b[1..3] }
}
fn element() -> &'static u32 {
    &T[2]
}
fn element_at(i: usize) -> &'static u32 {
    &T[i]
}
fn some_of(i: usize, j: usize) -> &'static [u32] {
    &K.inner.b[i..j]
}
fn of_literal() -> &'static [i32] {
    &[1, 2, 3][1..]
}
fn of_tuple() -> &'static u8 {
    &K.pair.1[2]
}
fn together() -> (&'static u32, &'static &'static u8) {
    (&K.inner.b[3], &&K.x)
}
fn size() -> &'static usize {
    &std::mem::size_of::<u32>()
}
fn twice(x: u32) -> u32 {
    x * 2
}
fn function() -> &'static fn(u32) -> u32 {
    &(twice as fn(u32) -> u32)
}
fn closure() -> &'static fn(u32) -> u32 {
    &((|x| x + 100) as fn(u32) -> u32)
}
fn computed() -> &'static u32 {
    &(K.inner.a * 6)
}
fn sliced() -> std::slice::Iter<'static, u32> {
    K.inner.b.iter()
}

struct G<A>(A);
trait Known {
    const T: [u32; 2];
}
impl Known for u8 {
    const T: [u32; 2] = [20, 21];
}
impl Known for u16 {
    const T: [u32; 2] = [30, 31];
}
impl<A: Known> G<A> {
    const ALL: ([u32; 2], u32) = (A::T, 9);
    fn part() -> &'static u32 {
        &Self::ALL.0[1]
    }
    fn direct() -> &'static u32 {
        &A::T[0]
    }
}

const fn in_constant() -> &'static u32 {
    &T[1]
}
const D: &u32 = in_constant();

// equal references in a constant stay equal, and what they share is there once
const fn both(a: &'static [&'static u32; 2]) -> bool {
    *a[0] == *a[1]
}
struct Tree {
    left: Option<&'static Tree>,
    right: Option<&'static Tree>,
    n: u32,
}
const fn grow(t: &'static Tree) -> Tree {
    Tree { left: Some(t), right: Some(t), n: t.n + 1 }
}
const T0: Tree = Tree { left: None, right: None, n: 0 };
const T1: Tree = grow(&T0);
const T2: Tree = grow(&T1);
const T3: Tree = grow(&T2);
const fn shared() -> (&'static u32, &'static u32) {
    let r = &T[0];
    (r, r)
}
const PAIR: (&u32, &u32) = shared();

const fn rest(a: &[u8; 1]) -> usize {
    let [_, r @ ..] = a;
    r.len()
}
const NONE: &[u8] = {
    let [_, r @ ..] = &[1u8];
    r
};

union U {
    r: &'static u32,
    n: usize,
}
const IN_UNION: U = U { r: &77 };

// (a copy, which may be changed)
fn change() -> u32 {
    let a = &mut K.inner.b;
    a[0] = 99;
    a[0] + K.inner.b[0]
}

// something between a call and a use of its result
fn cover(n: u32) -> u32 {
    let a = [n; 64];
    let mut sum = 0;
    for x in a.iter() {
        sum += *x;
    }
    sum
}

fn main() {
    let h = holds();
    let a = element();
    let b = element_at(1);
    let c = some_of(1, 4);
    let d = of_literal();
    let e = of_tuple();
    let f = together();
    let g = size();
    let i = function();
    let j = closure();
    let k = computed();
    let l = sliced();
    let m = (G::<u8>::part(), G::<u16>::part(), G::<u8>::direct(), G::<u16>::direct());
    println!("{}", cover(3));
    println!("{} {:?} {} {} {:?} {:?} {}", h.r, h.s, a, b, c, d, e);
    println!("{} {} {} {} {} {}", f.0, f.1, g, i(4), j(4), k);
    let mut total = 0;
    for x in l {
        total += x;
    }
    println!("{} {} {} {} {}", total, m.0, m.1, m.2, m.3);
    println!("{} {}", D, both(&[&T[0], &4]));
    println!("{} {}", T3.n, T3.left.unwrap().right.unwrap().n);
    let (left, right) = (T3.left.unwrap(), T3.right.unwrap());
    println!("{}", left as *const Tree == right as *const Tree);
    println!("{}", PAIR.0 as *const u32 == PAIR.1 as *const u32);
    println!("{} {}", rest(&[1]), NONE.len());
    println!("{}", unsafe { *IN_UNION.r });
    println!("{}", change());
}
