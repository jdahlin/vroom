/* rust-run-needs: std */
/* rust-run-edition: 2021 */
/* a closure is of the kind that its bound asks for, a block's value is made what
   the borrow of it asks for, and `mut` in a pattern takes the value */
fn once<F: FnOnce() -> usize>(f: F) -> F {
    f
}
fn mutable<F: FnMut() -> usize>(f: F) -> F {
    f
}
fn run<F: FnOnce() -> usize>(f: F) -> usize {
    f()
}
struct Loud(&'static str);
impl Drop for Loud {
    fn drop(&mut self) {
        println!("drop {}", self.0);
    }
}

fn closures() {
    let text = String::from("abc");
    let first = Loud("first");
    let c = once(move || {
        let _of = &first;
        text.len()
    });
    println!("{}", c());
    let text = String::from("abcd");
    println!("{}", run(once(|| text.len())));
    let c = once(|| text.len());
    println!("{} {}", c(), c());
    let mut c = mutable(|| text.len());
    println!("{} {}", c(), c());
    let boxed: Box<dyn FnOnce() -> usize> = Box::new(move || text.len());
    println!("{}", boxed());
    let second = Loud("second");
    let boxed: Box<dyn FnOnce()> = Box::new(move || println!("in {}", second.0));
    boxed();
    let third = Loud("third");
    let boxed: Box<dyn FnOnce()> = Box::new(move || println!("in {}", third.0));
    drop(boxed);
}

struct Name;
impl std::ops::Deref for Name {
    type Target = str;
    fn deref(&self) -> &str {
        "name"
    }
}
fn length(x: &str) -> usize {
    x.len()
}
fn count(x: &[u8]) -> usize {
    x.len()
}
fn show(x: &dyn std::fmt::Debug) {
    println!("{x:?}");
}
fn called(x: &Option<Box<dyn Fn() -> u8>>) -> u8 {
    x.as_ref().unwrap()()
}

fn blocks() {
    println!("{} {}", length(&{ Name }), count(&{ [1u8, 2] }));
    println!("{}", count(&{ vec![1u8, 2, 3] }));
    show(&{ 3 });
    show(&if length("x") == 1 { 1 } else { 2 });
    println!("{}", called(&{ Some(Box::new(|| 3)) }));
}

fn patterns() {
    let pair = &(1, String::from("kept"));
    let (mut number, text) = pair;
    number += 2;
    println!("{} {} {}", number, pair.0, text);
    for (mut key, value) in &[(1, 'a'), (2, 'b')] {
        key *= 10;
        println!("{key} {value}");
    }
}

fn main() {
    closures();
    blocks();
    patterns();
}
