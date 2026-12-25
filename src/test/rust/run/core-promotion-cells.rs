/* rust-run-needs: std */
// &K lives as long as the program if nothing in K's value can change; a cell
// that is there is a new one each time
use std::cell::{Cell, RefCell};
use std::rc::Rc;
struct D(i32);
impl Drop for D {
    fn drop(&mut self) {
        println!("-{}", self.0);
    }
}
const PAIR: (Option<Cell<u32>>, u32) = (None, 3);
const LIST: [Option<Cell<u32>>; 2] = {
    let a = [None, None];
    a
};
const SHARED: Option<Rc<Cell<u8>>> = {
    let a = None;
    a
};
const OWNED: (Option<Box<D>>, Option<&'static u8>, u8) = {
    let a = (None, Some(&3), 8);
    a
};
const FULL: (Cell<u32>, u32) = (Cell::new(1), 4);
const HALF: [Option<Cell<u32>>; 2] = [None, Some(Cell::new(3))];

fn none() -> &'static Option<Cell<u32>> {
    &None
}
fn both() -> &'static (Option<RefCell<D>>, u32) {
    &(None, 4)
}
fn pair() -> &'static (Option<Cell<u32>>, u32) {
    &PAIR
}
fn list() -> &'static [Option<Cell<u32>>; 2] {
    &LIST
}
fn one() -> &'static Option<Cell<u32>> {
    &LIST[1]
}
fn shared() -> &'static Option<Rc<Cell<u8>>> {
    &SHARED
}
fn owned() -> &'static (Option<Box<D>>, Option<&'static u8>, u8) {
    &OWNED
}
fn twice() -> &'static &'static Option<Cell<u32>> {
    &&None
}
fn stomp() -> u32 {
    [9u32; 256].iter().sum()
}
fn bump(c: &Cell<u32>) -> u32 {
    c.set(c.get() + 1);
    c.get()
}
fn main() {
    let a = (none(), both(), pair(), list(), one());
    let b = (shared(), owned(), twice());
    println!("{}", stomp());
    println!("{} {} {}", a.0.is_none(), a.1.0.is_none(), a.1.1);
    println!("{} {}", a.2.0.is_none(), a.2.1);
    println!("{} {}", a.3[0].is_none(), a.4.is_none());
    println!("{} {}", b.0.is_none(), b.1.0.is_none());
    println!("{:?} {} {}", b.1.1, b.1.2, b.2.is_none());
    for _ in 0..2 {
        let (r, s, t, u) = (&FULL, &&FULL, &&(FULL, 1), &HALF);
        println!("{} {}", bump(&r.0), bump(&s.0));
        println!("{} {}", bump(&t.0.0), bump(u[1].as_ref().unwrap()));
    }
    // the ends of a range: what they borrow lasts as long as the loop
    let s = String::from("abc");
    for i in 0..s.to_uppercase().len() {
        println!("{i}");
    }
    let c = RefCell::new(vec![1, 2]);
    for i in 0..c.borrow().len() {
        println!("{i} {}", c.try_borrow_mut().is_err());
    }
    let r = Rc::new(2);
    for i in 0..*r.clone() {
        println!("{i} {}", Rc::strong_count(&r));
    }
    println!("{} {}", c.try_borrow_mut().is_ok(), Rc::strong_count(&r));
}
