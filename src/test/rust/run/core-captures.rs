/* rust-run-needs: core */
// a closure captures the places it uses, not whole variables
use std::cell::RefCell;
use std::mem::size_of_val;
use std::rc::Rc;

struct D(&'static str);
impl Drop for D {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}

struct Pair {
    a: D,
    b: D,
    n: [u32; 3],
}

struct Counter {
    count: u32,
    names: Vec<String>,
}

impl Counter {
    // what these return refers to *self, not to the variable self
    fn reader(&self) -> impl Fn() -> usize + '_ {
        || self.names.len() + self.count as usize
    }
    fn writer(&mut self) -> impl FnMut(&str) + '_ {
        |s| {
            self.count += 1;
            self.names.push(s.to_string());
        }
    }
    fn both(&mut self) -> u32 {
        let names = &self.names;
        let mut add = || self.count += names.len() as u32;
        add();
        add();
        self.count
    }
}

fn pair(a: &'static str, b: &'static str) -> Pair {
    Pair { a: D(a), b: D(b), n: [1, 2, 3] }
}

fn call(f: impl FnOnce()) {
    f();
    println!("called");
}

fn stay(s: &str) -> impl Fn() -> usize + '_ {
    || s.len()
}

fn main() {
    // one part moves, the rest stays
    let p = pair("a1", "b1");
    call(|| {
        let _taken = p.a;
        println!("in {}", p.n[1]);
    });
    println!("left {}", p.b.0);
    let p = pair("a2", "b2");
    call(move || println!("{}", p.b.0));
    println!("left {}", p.a.0);

    // in the order of the fields
    let p = pair("a3", "b3");
    call(move || println!("{} {}", p.b.0, p.a.0));

    // two closures, two fields
    let mut t = (1, 2, String::from("x"));
    let mut f = || t.0 += 10;
    let mut g = || t.2.push('y');
    f();
    g();
    f();
    println!("{:?}", t);

    let mut c = Counter { count: 5, names: vec![] };
    {
        let mut w = c.writer();
        w("one");
        w("two");
    }
    println!("{}", c.reader()());
    println!("{} {}", c.both(), stay("four")());

    // a Box's content is borrowed, but moves with the box
    let mut b = Box::new((D("c1"), 7));
    let mut h = || b.1 += 1;
    h();
    println!("{}", b.1);
    call(|| drop(b.0));

    // nested ones
    let mut q = ((D("n1"), 3), (D("n2"), 4));
    let mut outer = || {
        let mut inner = || q.0 .1 += 1;
        inner();
        inner();
        q.1 .1
    };
    println!("{}", outer());
    let outer = move || {
        let inner = move || println!("inner {} {}", q.1 .0 .0, q.0 .1);
        inner();
        println!("after inner");
    };
    outer();
    println!("{}", q.0 .0 .0);

    // through a pointer, a reference to a reference, a shared cell
    let mut n = (1, 2);
    let at = &raw mut n;
    let set = || unsafe { (*at).1 = 9 };
    set();
    let double = &&n;
    let get = || double.1 + (**double).0;
    println!("{}", get());
    let shared = Rc::new((RefCell::new(vec![1]), D("r")));
    let push = || shared.0.borrow_mut().push(2);
    push();
    println!("{}", shared.0.borrow().len());

    // a part that is a slice, and one that is unused
    let v = (vec![1, 2, 3], D("v"));
    let sum = || v.0[1..].iter().sum::<i32>();
    println!("{}", sum());
    let w = (D("w1"), D("w2"));
    call(move || {
        let _ = w.0;
        let _x = &w.1;
    });
    println!("{}", w.0 .0);

    let s = (1u8, 2u64, [0u8; 100]);
    let e = &s;
    println!(
        "{} {} {} {}",
        size_of_val(&move || s.0),
        size_of_val(&|| s.0 as u64 + s.1),
        size_of_val(&move || (s.1, s.0)),
        size_of_val(&|| e.0 as u64 + e.1),
    );
    println!("end");
}
