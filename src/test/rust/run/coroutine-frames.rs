/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* What a coroutine keeps where it stops: variables that have moved away, and
   those of scopes that ended, have no room of their own; none is written over
   that is still used, whichever way the body took, a panic's and a drop's too. */
#![feature(coroutines, coroutine_trait, stmt_expr_attributes)]
#![allow(unused_assignments)]
use std::cell::Cell;
use std::future::Future;
use std::ops::{Coroutine, CoroutineState};
use std::pin::{pin, Pin};
use std::task::{Context, Poll, Waker};

thread_local!(static LEFT: Cell<i64> = const { Cell::new(0) });

/* N numbers that say whose they are, and that are counted */
struct Many<const N: usize>([u32; N]);
impl<const N: usize> Many<N> {
    fn new(of: u32) -> Self {
        LEFT.set(LEFT.get() + 1);
        Many(std::array::from_fn(|i| of * 1000 + i as u32))
    }
    fn is(&self, of: u32) -> bool {
        self.0.iter().enumerate().all(|(i, &n)| n == of * 1000 + i as u32)
    }
}
impl<const N: usize> Drop for Many<N> {
    fn drop(&mut self) {
        assert_eq!(self.0[N - 1], self.0[0] + N as u32 - 1);
        LEFT.set(LEFT.get() - 1);
    }
}

struct Once(bool);
impl Future for Once {
    type Output = ();
    fn poll(mut self: Pin<&mut Self>, _: &mut Context<'_>) -> Poll<()> {
        self.0 = !self.0;
        if self.0 {
            return Poll::Pending;
        }
        Poll::Ready(())
    }
}

fn take<const N: usize>(m: Many<N>, of: u32) -> bool {
    m.is(of)
}

async fn ways(n: u32, panics_at: u32) -> u32 {
    let first = Many::<64>::new(1);
    let later;
    let mut again = Many::<20>::new(2);
    let mut good = 0;
    for i in 0..n {
        let here = Many::<40>::new(10 + i);
        Once(false).await;
        if i % 2 == 0 {
            good += u32::from(take(here, 10 + i));
            Once(false).await;
            let other = Many::<40>::new(20 + i);
            Once(false).await;
            good += u32::from(other.is(20 + i));
        } else {
            good += u32::from(here.is(10 + i));
        }
        assert!(i != panics_at, "stopped on the way");
        let was = i.max(1) + 1;
        good += u32::from(take(again, was));
        Once(false).await;
        again = Many::new(i.max(1) + 1 + u32::from(i > 0));
        Once(false).await;
    }
    good += u32::from(first.is(1));
    match n {
        0 => later = first,
        1 => {
            drop(first);
            Once(false).await;
            later = Many::new(3);
        }
        _ => {
            let between = first;
            Once(false).await;
            later = between;
        }
    }
    Once(false).await;
    let last = Many::<30>::new(4);
    Once(false).await;
    good += u32::from(last.is(4)) + u32::from(later.is(if n == 1 { 3 } else { 1 }));
    good
}

/* polled at most so many times, and dropped */
fn run(n: u32, panics_at: u32, most: u32) -> Option<u32> {
    let mut future = pin!(ways(n, panics_at));
    let mut context = Context::from_waker(Waker::noop());
    for _ in 0..most {
        if let Poll::Ready(good) = future.as_mut().poll(&mut context) {
            return Some(good);
        }
    }
    None
}

async fn moved() {
    let x = Many::<256>::new(1);
    let y = x;
    Once(false).await;
    drop(y);
    let z = Many::<256>::new(2);
    Once(false).await;
    assert!(z.is(2));
}

/* what is read through a reference is not moved away */
async fn through() -> u64 {
    let mut a = [1u64, 2, 3];
    let r = &mut a;
    Once(false).await;
    r[1] += r[0] + 40;
    Once(false).await;
    r[2] += r[1];
    a[2]
}

async fn scopes(n: u8) -> u8 {
    let small = n / 2;
    if n > 3 {
        let a = [n; 100];
        Once(false).await;
        assert!(a.iter().all(|&x| x == n));
    } else {
        let b = [n; 77];
        Once(false).await;
        assert!(b.iter().all(|&x| x == n));
    }
    let c = [n; 90];
    Once(false).await;
    c[89] + small
}

fn main() {
    std::panic::set_hook(Box::new(|_| ()));
    for n in 0..5 {
        println!("{n}: {:?}, {} left", run(n, 9, 100), LEFT.get());
        for most in 0..30 {
            run(n, 9, most);
            assert_eq!(LEFT.get(), 0);
        }
        for at in 0..n {
            assert!(std::panic::catch_unwind(|| run(n, at, 100)).is_err());
            assert_eq!(LEFT.get(), 0);
        }
    }
    /* (exact sizes are nobody's promise) */
    println!("{}", size_of_val(&moved()) < 1100);
    println!("{}", size_of_val(&scopes(1)) < 110);
    println!("{:?}", {
        let mut future = pin!(through());
        let mut context = Context::from_waker(Waker::noop());
        loop {
            if let Poll::Ready(n) = future.as_mut().poll(&mut context) {
                break n;
            }
        }
    });
    for n in 2..6 {
        let mut future = pin!(scopes(n));
        let mut context = Context::from_waker(Waker::noop());
        while future.as_mut().poll(&mut context).is_pending() {}
    }
    let mut c = #[coroutine]
    static |mut x: Box<usize>| loop {
        let n = *x;
        drop(x);
        x = yield n;
    };
    println!("{}", size_of_val(&c) <= 2);
    let mut c = unsafe { Pin::new_unchecked(&mut c) };
    for n in 0..3 {
        if let CoroutineState::Yielded(made) = c.as_mut().resume(Box::new(n)) {
            print!("{made} ");
        }
    }
    println!();
}
