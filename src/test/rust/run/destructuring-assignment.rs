// an assignment whose left side is a pattern of places
struct D(&'static str);
impl Drop for D {
    fn drop(&mut self) {
        println!("-{}", self.0);
    }
}
struct P {
    x: i32,
    y: i32,
    z: i32,
}
struct T(u8, u16, u32);
struct G<A> {
    a: A,
    b: A,
}
union U {
    n: u32,
    f: f32,
}
enum One {
    Only(i32, i32),
}

fn say(s: &str, n: usize) -> usize {
    println!("{s}{n}");
    n
}

fn fibonacci(n: u32) -> u64 {
    let (mut a, mut b) = (0, 1);
    for _ in 0..n {
        (a, b) = (b, a + b);
    }
    a
}

const fn gcd(mut a: u32, mut b: u32) -> u32 {
    while b != 0 {
        (a, b) = (b, a % b);
    }
    a
}
const G12: u32 = gcd(48, 36);
static LENGTHS: [u8; gcd(9, 6) as usize] = [7; 3];

fn leaves(early: bool) -> i32 {
    let (a, b);
    (a, b) = if early { return 3 } else { (4, 5) };
    a + b
}
fn never() -> i32 {
    let (_a, _b): (i32, i32);
    (_a, _b) = return 6;
}
fn declared() -> i32 {
    let (a, P { x, .. }): (i32, P) = return 7;
}
fn inferred(n: Option<i32>) -> i32 {
    let (a, [b, c]) = match n {
        Some(n) => (n, [1, 2]),
        None => return 8,
    };
    let (d, e) = return a + b + c;
    let _: (i32, u8) = (d, e);
}

fn tuples() {
    let (mut a, mut b, mut c) = (1, 2, 3);
    (a, b) = (b, a);
    println!("{a} {b}");
    (a, (b, c)) = (c, (a, b));
    println!("{a} {b} {c}");
    (a, ..) = (10, "x", 2.5);
    (.., b) = (10, "x", 20);
    (_, .., c, _) = (1, 2, 3, 30, 4);
    println!("{a} {b} {c}");
    (a,) = (11,);
    () = ();
    ((a), (_)) = (a + 1, 5);
    (..) = (1, "x");
    (a, (..)) = (a, (2, 3));
    ((..), a) = ((), a);
    println!("{a}");
    let d;
    let e: u8;
    (d, e) = (a, 200);
    println!("{d} {}", e as i8);
    let r: (i32, i32);
    (r, a) = ((1, 2), 3);
    println!("{r:?} {a}");
    // an integer's type comes from its place, and a reference is coerced
    let mut s: &[u16] = &[];
    let mut n = 0u16;
    println!("{} {n}", s.len());
    (s, n) = (&[1, 2, 3], 65_535);
    println!("{s:?} {n}");
}

fn places() {
    let mut v = [0; 4];
    (v[say("i", 2)], v[say("i", 0)]) = (say("v", 5), say("v", 6));
    println!("{v:?}");
    // the places are found after the value is, from left to right
    let mut i = 0;
    (i, v[i]) = (3, 9);
    println!("{i} {v:?}");
    let mut p = P { x: 1, y: 2, z: 3 };
    (p.x, p.z) = (p.z, p.x);
    println!("{} {} {}", p.x, p.y, p.z);
    let q = &mut p;
    (q.y, *(&mut q.x)) = (7, 8);
    println!("{} {}", p.x, p.y);
    let (mut a, mut b) = (1, 2);
    {
        let (r, s) = (&mut a, &mut b);
        (*r, *s) = (*s, *r);
    }
    println!("{a} {b}");
}

fn shapes() {
    let (mut a, mut b, mut c);
    [a, b, c] = [1, 2, 3];
    println!("{a} {b} {c}");
    [a, .., b] = [4, 5, 6, 7];
    [.., c] = [8, 9];
    println!("{a} {b} {c}");
    let (mut x, mut y);
    P { x, y, z: _ } = P { x: 1, y: 2, z: 3 };
    println!("{x} {y}");
    P { z: x, .. } = P { x: 4, y: 5, z: 6 };
    P { y, .. } = P { x: 4, y: 5, z: 6 };
    println!("{x} {y}");
    let (mut t, mut u, w);
    T(t, u, w) = T(1, 2, 3);
    println!("{t} {u} {w}");
    T(t, ..) = T(4, 5, 6);
    T { 1: u, .. } = T(7, 8, 9);
    println!("{t} {u}");
    One::Only(x, y) = One::Only(10, 11);
    println!("{x} {y}");
    (G::<[i32; 2]> { a: [x, _], b: [_, y] }, _) = (
        G {
            a: [12, 0],
            b: [0, 13],
        },
        0,
    );
    println!("{x} {y}");
    let n;
    unsafe {
        U { n } = U { f: 1.0 };
    }
    println!("{n:x}");
}

fn drops() {
    let (mut a, mut b) = (D("a"), D("b"));
    (a, b) = (b, a);
    println!("swapped {} {}", a.0, b.0);
    (a, _) = (D("c"), D("d"));
    println!("one");
    let t = (D("e"), D("f"));
    (b, _) = t;
    println!("part {}", t.1.0);
    let late;
    (late, a) = (D("g"), D("h"));
    println!("end {} {} {}", a.0, b.0, late.0);
}

fn closures() {
    let (mut a, mut b) = (1, 1);
    let mut step = || {
        (a, b) = (b, a + b);
        b
    };
    step();
    println!("{}", step());
    println!("{a} {b}");
    let mut set = |x| (a, b) = (x, x);
    set(5);
    println!("{a} {b}");
}

macro_rules! swap {
    ($a:expr, $b:expr) => {
        ($a, $b) = ($b, $a)
    };
}
macro_rules! assign {
    ($to:expr, $from:expr) => {
        $to = $from
    };
}

fn main() {
    println!("{} {G12} {LENGTHS:?}", fibonacci(50));
    println!("{} {} {}", leaves(true), leaves(false), never());
    println!("{} {} {}", declared(), inferred(None), inferred(Some(9)));
    tuples();
    places();
    shapes();
    drops();
    closures();
    let (mut a, mut b) = (1, 2);
    swap!(a, b);
    assign!((a, b), (b + 10, a + 10));
    println!("{a} {b}");
    match a {
        0 => (a, b) = (0, 0),
        _ => (b, a) = (a, b),
    }
    println!("{a} {b}");
    // an assignment in what is assigned
    let c;
    (a, (c, b)) = ({ (a, b) = (b, a); a }, ((a, b) = (7, 8), a));
    println!("{a} {b} {c:?}");
}
