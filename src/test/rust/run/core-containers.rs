/* rust-run-needs: core */
// boxed trait objects and closures, Rc and Weak, sorting, VecDeque
use std::borrow::Cow;
use std::cell::RefCell;
use std::collections::{BTreeMap, BTreeSet, BinaryHeap, LinkedList, VecDeque};
use std::rc::{Rc, Weak};
struct D(u32);
impl Drop for D {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}
trait Shape {
    fn area(&self) -> f64;
    fn name(&self) -> String {
        String::from("shape")
    }
}
struct Sq(f64);
impl Shape for Sq {
    fn area(&self) -> f64 {
        self.0 * self.0
    }
    fn name(&self) -> String {
        format!("sq{}", self.0)
    }
}
struct Ci(f64);
impl Shape for Ci {
    fn area(&self) -> f64 {
        3.0 * self.0 * self.0
    }
}
#[derive(Debug, Clone, PartialEq)]
enum Tok {
    Num(i64),
    Op(char),
    Name(String),
}
fn lex(s: &str) -> Result<Vec<Tok>, String> {
    let mut out = Vec::new();
    let mut it = s.chars().peekable();
    while let Some(&c) = it.peek() {
        if c.is_ascii_digit() {
            let mut n = 0;
            while let Some(d) = it.peek().and_then(|c| c.to_digit(10)) {
                n = n * 10 + d as i64;
                it.next();
            }
            out.push(Tok::Num(n));
        } else if c.is_alphabetic() {
            let mut w = String::new();
            while let Some(&c) = it.peek() {
                if !c.is_alphanumeric() {
                    break;
                }
                w.push(c);
                it.next();
            }
            out.push(Tok::Name(w));
        } else if c == ' ' {
            it.next();
        } else if "+-*/".contains(c) {
            out.push(Tok::Op(c));
            it.next();
        } else {
            return Err(format!("bad {}", c));
        }
    }
    Ok(out)
}
struct Node {
    v: i32,
    kids: RefCell<Vec<Rc<Node>>>,
    up: RefCell<Weak<Node>>,
}
fn main() {
    let shapes: Vec<Box<dyn Shape>> = vec![Box::new(Sq(2.0)), Box::new(Ci(1.0))];
    for s in &shapes {
        println!("{} {}", s.name(), s.area());
    }
    let t: f64 = shapes.iter().map(|s| s.area()).sum();
    println!("{t}");
    println!("{:?}", lex("12 + ab3*4"));
    println!("{:?}", lex("1 $"));
    let mut v = vec![5, 3, 8, 1, 9, 2];
    v.sort();
    println!("{:?}", v);
    v.sort_by(|a, b| b.cmp(a));
    println!("{:?}", v);
    v.reverse();
    v.insert(2, 7);
    v.swap(0, 1);
    v.retain(|x| x % 2 == 1);
    println!("{:?}", v);
    v.extend_from_slice(&[4, 4]);
    v.dedup();
    println!("{:?} {:?}", v, v.binary_search(&100));
    let mut w = vec!["pear", "fig", "apple"];
    w.sort_unstable();
    println!("{:?} {}", w, w.concat());
    w.sort_by_key(|s| s.len());
    println!("{:?}", w);
    let d: Vec<i32> = v.drain(1..3).collect();
    println!("{:?} {:?}", d, v);
    let fs: Vec<Box<dyn Fn(i32) -> i32>> =
        vec![Box::new(|x| x + 1), Box::new(move |x| x * t as i32)];
    for f in fs.iter() {
        println!("{}", f(10));
    }
    let once: Box<dyn FnOnce() -> String> = {
        let d = D(1);
        Box::new(move || {
            let e = d;
            format!("once {}", e.0)
        })
    };
    println!("{}", once());
    let un: Box<dyn FnOnce() -> i32> = {
        let d = D(9);
        Box::new(move || d.0 as i32)
    };
    drop(un);
    let mut cnt = 0;
    {
        let mut inc: Box<dyn FnMut()> = Box::new(|| cnt += 1);
        inc();
        inc();
    }
    println!("{cnt}");
    let r = Rc::new(D(2));
    let q = r.clone();
    println!("{} {}", Rc::strong_count(&r), q.0);
    drop(r);
    println!("one left");
    drop(q);
    let leaf = Rc::new(Node {
        v: 3,
        kids: RefCell::new(vec![]),
        up: RefCell::new(Weak::new()),
    });
    let top = Rc::new(Node {
        v: 5,
        kids: RefCell::new(vec![leaf.clone()]),
        up: RefCell::new(Weak::new()),
    });
    *leaf.up.borrow_mut() = Rc::downgrade(&top);
    println!(
        "{:?} {} {}",
        leaf.up.borrow().upgrade().map(|p| p.v),
        Rc::weak_count(&top),
        top.kids.borrow().len()
    );
    let mut q = VecDeque::new();
    q.push_back(1);
    q.push_back(2);
    q.push_front(0);
    println!("{:?} {:?} {}", q.pop_front(), q, q.len());
}
