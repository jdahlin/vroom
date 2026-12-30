/* rust-run-edition: 2024 */
/* a closure's pattern takes parts of a variable: those are the closure's, and
   the others stay where they are (reference.types.closure.capture) */
use std::fmt::Debug;

struct Loud(&'static str);
impl Drop for Loud {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}

struct Named {
    first: Loud,
    number: i32,
    last: (Loud, Loud),
}

fn pair() {
    let t = (Loud("pair.0"), Loud("pair.1"));
    let c = || {
        let (_, b) = t;
        println!("has {}", b.0);
    };
    println!("still {}", t.0.0);
    c();
    println!("called");
}

fn never_called() {
    let t = (Loud("kept.0"), Loud("kept.1"));
    {
        let _c = || {
            let (_, _b) = t;
        };
        println!("made");
    }
    println!("still {}", t.0.0);
}

/* two parts, which are beside others in the closure */
fn several() {
    let n = Named { first: Loud("first"), number: 4, last: (Loud("last.0"), Loud("last.1")) };
    let c = move || {
        let Named { first, last: (_, end), .. } = n;
        println!("{} {}", first.0, end.0);
    };
    println!("{}", n.last.0.0);
    c();
    println!("{}", n.number);
}

/* one is looked at, and one taken */
fn mixed() {
    let mut n = Named { first: Loud("m.first"), number: 7, last: (Loud("m.last.0"), Loud("m.last.1")) };
    let c = || {
        let Named { first, number, last: (ref a, _) } = n;
        println!("{} {} {}", first.0, number, a.0);
    };
    c();
    n.number += 1;
    println!("{} {} {}", n.number, n.last.0.0, n.last.1.0);
}

/* a move closure has its own of what is only looked at */
fn changes() {
    let mut t = (1, 5u8, Loud("changes"));
    let mut c = move || {
        let (n, s, _) = &mut t;
        *n += 1;
        *s += 1;
        let (ref mut m, _, _) = t;
        *m += 10;
        (t.0, t.1)
    };
    println!("{:?} {:?}", c(), c());
}

fn by_match(which: i32) {
    let t = (which, (Some(Loud("inner")), Loud("other")), Loud("rest"));
    let c = || match t {
        (0, (Some(a), _), _) => println!("zero {}", a.0),
        (1, (_, b), _) => println!("one {}", b.0),
        (n, _, _) if n > 5 => println!("many {n}"),
        (n, (None, _), _) => println!("none {n}"),
        (_, (Some(a), b), _) => println!("both {} {}", a.0, b.0),
    };
    println!("before {}", t.2.0);
    c();
    println!("after {}", t.2.0);
}

/* (`if let` looks at the whole: the closure has it) */
fn by_condition(some: bool) {
    let t = (if some { Some(Loud("some")) } else { None }, Loud("beside"));
    let c = || {
        if let (Some(a), _) = t {
            println!("is {}", a.0);
        } else {
            println!("is none");
        }
    };
    println!("not yet");
    c();
    println!("and all");
}

fn or_else(some: bool) {
    let t = (if some { Some(Loud("x")) } else { None }, Loud("y"));
    let c = || {
        let (Some(a), _) = t else {
            println!("else");
            return;
        };
        println!("got {}", a.0);
    };
    c();
    println!("and {}", t.1.0);
}

/* a closure in a closure, and what it has of the outer one's part */
fn nested() {
    let t = ((Loud("n.0.0"), Loud("n.0.1")), Loud("n.1"));
    let c = || {
        let d = || {
            let ((a, _), _) = t;
            println!("{}", a.0);
        };
        d();
        println!("{}", t.0.1.0);
    };
    c();
    println!("{}", t.1.0);
}

/* all of it is used elsewhere in the closure */
fn whole() {
    let t = (Loud("w.0"), Loud("w.1"));
    let c = || {
        println!("{}", { let u = &t; u.0.0 });
        let (_, b) = t;
        println!("{}", b.0);
    };
    c();
    println!("end of whole");
}

/* S { a, ..base } in a closure takes the base's other fields alone */
struct Parts {
    a: Loud,
    b: Loud,
    n: i32,
}
struct Plain {
    x: i32,
    y: i64,
    z: u8,
}

fn taken() {
    let p = Parts { a: Loud("p.a"), b: Loud("p.b"), n: 3 };
    let c = || {
        let q = Parts { a: Loud("new"), ..p };
        println!("{} {} {}", q.a.0, q.b.0, q.n);
    };
    println!("still {}", p.a.0);
    c();
    println!("and {} {}", p.a.0, p.n);
}
fn moved() {
    let p = Parts { a: Loud("m.a"), b: Loud("m.b"), n: 3 };
    let c = move |some: bool| {
        if some {
            let q = Parts { b: Loud("made"), n: 1, ..p };
            println!("{} {} {}", q.a.0, q.b.0, q.n);
        }
    };
    println!("still {}", p.b.0);
    c(false);
    println!("end");
}
fn copied() {
    let mut p = Plain { x: 1, y: 2, z: 3 };
    let c = || Plain { x: 9, ..p };
    let q = c();
    println!("{} {} {}", q.x, q.y, q.z);
    let d = move || Plain { x: 9, ..p };
    p.y = 7;
    p.x = 6;
    let q = d();
    println!("{} {} {} {}", q.x, q.y, q.z, p.x);
    let e = || Plain { x: 1, y: 2, z: 5, ..p };
    println!("{}", e().z);
}
fn inside() {
    let t = (Parts { a: Loud("t.a"), b: Loud("t.b"), n: 1 }, Loud("t.1"));
    let c = || {
        let d = || Parts { b: Loud("b"), ..t.0 };
        d().a.0
    };
    println!("{}", c());
    println!("{} {}", t.0.b.0, t.1.0);
}
fn generic<T: Debug + Default>(first: T) {
    struct Two<T>(T, T);
    let two = Two(first, T::default());
    let c = || Two { 0: T::default(), ..two };
    println!("{:?}", c().1);
    println!("{:?}", two.0);
}

fn main() {
    taken();
    moved();
    copied();
    inside();
    generic(4);
    pair();
    never_called();
    several();
    mixed();
    changes();
    for n in [0, 1, 2, 9] {
        by_match(n);
    }
    by_condition(true);
    by_condition(false);
    or_else(true);
    or_else(false);
    nested();
    whole();
}
