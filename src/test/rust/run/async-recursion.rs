/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* async functions that wait for themselves, through a Box or an object */
use std::future::Future;
use std::pin::{Pin, pin};
use std::task::{Context, Poll, Waker};

struct Noisy(u32);
impl Drop for Noisy { fn drop(&mut self) { println!("drop {}", self.0); } }

struct Once(bool);
impl Future for Once {
    type Output = u32;
    fn poll(mut self: Pin<&mut Self>, _: &mut Context<'_>) -> Poll<u32> {
        if self.0 { Poll::Ready(1) } else { self.0 = true; Poll::Pending }
    }
}

async fn sum(n: u32) -> u32 {
    let held = Noisy(n);
    if n == 0 { return Once(false).await; }
    let rest = Box::pin(sum(n - 1)).await;
    rest + held.0
}
async fn even(n: u32) -> bool {
    if n == 0 { true } else { let f: Pin<Box<dyn Future<Output = bool>>> = Box::pin(odd(n - 1)); f.await }
}
async fn odd(n: u32) -> bool {
    let pad = [n as u64; 9];
    if n == 0 { false } else { let r = Box::pin(even(n - 1)).await; r && pad[8] == n as u64 }
}
fn block<T>(f: impl Future<Output = T>) -> (T, u32) {
    let mut f = pin!(f);
    let mut c = Context::from_waker(Waker::noop());
    let mut n = 0;
    loop {
        n += 1;
        if let Poll::Ready(t) = f.as_mut().poll(&mut c) { return (t, n); }
    }
}
fn main() {
    println!("{:?}", block(sum(3)));
    println!("{:?} {:?}", block(even(7)), block(even(10)));
    println!("{:?} {:?}", block(odd(7)), block(odd(10)));
    let f = sum(2);
    let sized = std::mem::size_of_val(&f);
    println!("{}", sized > 0);
    drop(f);
}
