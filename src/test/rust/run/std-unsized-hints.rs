/* rust-run-needs: std */
// a value whose use says that its type loses its size
use std::cell::RefCell; use std::rc::Rc; use std::sync::{Arc, Mutex};
trait T { fn v(&self) -> u32; } impl T for u8 { fn v(&self) -> u32 { *self as u32 } }
struct W<X: ?Sized>(u8, X); struct F { r: Rc<RefCell<dyn T>> }
fn a(c: Rc<RefCell<dyn T>>) -> u32 { c.borrow().v() }
fn main() {
    let x:Vec<Vec<u8>>=vec![vec![1]]; let y: Vec<Option<Box<u8>>>=vec![]; let mut z = 9; z>>=1;
    println!("{} {} {}", x.len(), y.len(), z);
    let c: Rc<RefCell<dyn T>> = Rc::new(RefCell::new(2u8)); println!("{}", c.borrow().v());
    let w: Box<W<dyn T>> = Box::new(W(1, 3u8)); println!("{} {}", w.0, w.1.v());
    let m: Arc<Mutex<dyn FnMut() -> u32 + Send>> = Arc::new(Mutex::new(|| 7)); println!("{}", (*m.lock().unwrap())());
    println!("{}", a(Rc::new(RefCell::new(4u8)))); let f = F { r: Rc::new(RefCell::new(5u8)) }; println!("{}", a(f.r));
    let d = Rc::new(RefCell::new(6u8)) as Rc<RefCell<dyn T>>; println!("{}", a(d));
    let s: &W<[u8]> = &W(1, [2u8, 3]); println!("{}", s.1.len());
    let v: Vec<Rc<RefCell<dyn T>>> = vec![Rc::new(RefCell::new(8u8))]; println!("{}", v[0].borrow().v());
}
