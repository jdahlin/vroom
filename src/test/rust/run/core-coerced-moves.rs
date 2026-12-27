/* rust-run-needs: core */
// values that move as they become trait objects or slices are dropped once
use std::rc::Rc;
struct N(u8);
impl Drop for N {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}
trait R {
    fn look(&self) -> u8;
}
impl R for N {
    fn look(&self) -> u8 {
        self.0
    }
}
struct Two {
    a: Box<N>,
    b: Rc<N>,
}
fn take(r: Box<dyn R>) {
    println!("take {}", r.look());
}
fn give(b: Box<N>) -> Box<dyn R> {
    b
}
fn maybe(c: bool) {
    let b = Box::new(N(9));
    if c {
        take(b);
    }
    println!("after");
}
fn main() {
    let a = Box::new(N(1));
    let r: Box<dyn R> = a;
    println!("{}", r.look());
    drop(r);
    take(Box::new(N(2)));
    let g = give(Box::new(N(3)));
    let v: Vec<Box<dyn R>> = vec![g, Box::new(N(4))];
    println!("{}", v.len());
    drop(v);
    let t = Two {
        a: Box::new(N(5)),
        b: Rc::new(N(6)),
    };
    take(t.a);
    let k: Rc<dyn R> = t.b;
    println!("{}", k.look());
    maybe(true);
    maybe(false);
    let s: Box<[N]> = Box::new([N(7), N(8)]);
    println!("{}", s.len());
    let f = Box::new(N(10));
    let c = move || {
        let d: Box<dyn R> = f;
        d.look()
    };
    println!("{}", c());
}
