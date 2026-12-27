/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* Patterns of what a Box or a type with a Deref leads to: `box p`, `deref!(p)`,
   and with deref_patterns a pattern of the target alone; what is moved out of a
   Box, and what is dropped of it. */
#![feature(box_patterns, deref_patterns)]
#![allow(incomplete_features)]
use std::rc::Rc;

struct Noisy(&'static str);
impl Drop for Noisy {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}
struct Node { value: u32, next: Option<Box<Node>> }

fn length(n: &Node) -> u32 {
    match n {
        Node { next: None, .. } => 1,
        Node { next: Some(box Node { value: 9, .. }), .. } => 100,
        Node { next: Some(box next), .. } => 1 + length(next),
    }
}
fn sum(v: Vec<u32>) -> u32 {
    match v {
        deref!([]) => 0,
        deref!([x]) if x > 4 => 1000,
        [x] => x,
        [1, x] => x + 200,
        deref!(ref rest) => rest.iter().sum(),
    }
}
fn word(s: &String, o: Option<String>) -> (u8, u8) {
    let first = match s { "zero" => 0, deref!("one") => 1, _ => 2 };
    let second = match o { Some("42") => 42, Some(_) => 7, None => 0 };
    (first, second)
}
fn bytes(v: Vec<u8>, w: [u8; 2]) -> (u8, u8) {
    (match v { deref!(b"ab") => 1, b"c" => 2, _ => 3 }, match w { b"xy" => 1, _ => 2 })
}
fn main() {
    let list = |values: &[u32]| {
        let mut n = Node { value: 1, next: None };
        for &value in values {
            n = Node { value, next: Some(Box::new(n)) };
        }
        n
    };
    println!("{} {} {}", length(&list(&[])), length(&list(&[2, 3])), length(&list(&[9, 3])));
    println!("{} {} {} {} {}", sum(vec![]), sum(vec![3]), sum(vec![5]), sum(vec![1, 2]), sum(vec![1, 2, 3]));
    println!("{:?} {:?}", word(&"zero".into(), Some("42".into())), word(&"one".into(), None));
    println!("{:?} {:?}", bytes(b"ab".to_vec(), *b"xy"), bytes(b"c".to_vec(), *b"xz"));

    let box (a, _) = Box::new((Noisy("a"), Noisy("b")));
    println!("took {}", a.0);
    let box ref b = Box::new(Noisy("c"));
    println!("saw {}", b.0);
    let (c, _) = Box::new((Noisy("d"), 1));
    drop(c);

    let mut v = vec![1, 2, 3];
    if let deref!([first, .., last]) = &mut v {
        std::mem::swap(first, last);
    }
    let shared = Rc::new((1, String::from("two")));
    let (n, text) = &*shared else { return };
    let deref!((m, ref also)) = shared;
    println!("{v:?} {n} {text} {m} {also}");
}
