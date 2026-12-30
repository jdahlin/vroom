/* rust-run-needs: newer std */
/* What an iterator is given is a function that returns an `impl A`. */

use std::future::Future;
use std::pin::pin;
use std::task::{Context, Poll, Waker};
fn on<F: Future>(f: F) -> F::Output {
    let mut f = pin!(f);
    let mut c = Context::from_waker(Waker::noop());
    loop {
        if let Poll::Ready(x) = f.as_mut().poll(&mut c) {
            return x;
        }
    }
}
async fn a(x: u8) -> u8 {
    x + 1
}
trait T {
    fn it(&self) -> impl Iterator<Item = u8>;
}
impl T for u8 {
    fn it(&self) -> impl Iterator<Item = u8> {
        0..*self
    }
}
fn twice(x: &u8) -> impl Iterator<Item = u8> + '_ {
    vec![*x, *x].into_iter()
}
fn nest(x: u8) -> impl Iterator<Item = u8> {
    (0..x).flat_map(a2)
}
fn a2(x: u8) -> impl Iterator<Item = u8> {
    (0..x).map(a3)
}
fn a3(x: u8) -> u8 {
    x * 2
}
fn add(n: u8) -> impl Fn(u8) -> u8 {
    move |x| x + n
}
fn show(x: u8) -> impl std::fmt::Debug + Clone {
    Some(x)
}
fn main() {
    let v: Vec<u8> = vec![1u8, 2].into_iter().map(a).map(on).collect();
    println!("{:?}", v);
    let v: Vec<u8> = [2u8, 3].iter().flat_map(u8::it).collect();
    println!("{:?}", v);
    let v: Vec<u8> = [2u8, 3]
        .iter()
        .flat_map(twice)
        .zip(1..)
        .map(|(a, b): (u8, u8)| a * b)
        .collect();
    println!("{:?}", v);
    println!("{:?}", (0..4).flat_map(nest).collect::<Vec<_>>());
    println!("{:?}", (0..3).map(add).map(|f| f(1)).sum::<u8>());
    let mut v: Vec<_> = (0..3).map(show).collect();
    v.push(show(9));
    println!("{:?} {:?}", v.clone(), Some(4).map(show));
    let mut it = (0..3).map(nest).peekable();
    println!("{}", it.peek_mut().unwrap().count());
    println!("{:?}", it.flatten().by_ref().last());
}
