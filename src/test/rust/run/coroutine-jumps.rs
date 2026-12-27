/* rust-run-needs: newer */
/* rust-run-edition: 2021 */
/* What a coroutine keeps where it stops, in loops that are left and gone on
   with out of their middle: no variable is written over that is still used.
   (without the library: the frames of others are in coroutine-frames.rs) */
#![feature(coroutines, coroutine_trait, stmt_expr_attributes)]
use std::future::Future;
use std::ops::{Coroutine, CoroutineState};
use std::pin::Pin;
use std::task::{Context, Poll, Waker};

/* numbers that say whose they are */
struct Many([u32; 6]);
impl Many {
    fn new(of: u32) -> Many {
        Many([of, of + 1, of + 2, of + 3, of + 4, of + 5])
    }
    fn show(&self) {
        let mut i = 1;
        while i < 6 {
            if self.0[i] != self.0[0] + i as u32 {
                print!("(broken) ");
            }
            i += 1;
        }
        print!("{} ", self.0[0]);
    }
}
impl Drop for Many {
    fn drop(&mut self) {
        print!("-");
        self.show();
    }
}

struct Once(bool);
impl Future for Once {
    type Output = ();
    fn poll(mut self: Pin<&mut Self>, _: &mut Context<'_>) -> Poll<()> {
        if self.0 {
            return Poll::Ready(());
        }
        self.0 = true;
        Poll::Pending
    }
}

async fn goes_on() {
    for id in 0..3 {
        let item = Many::new(id * 100);
        Once(false).await;
        {
            let next = Many::new(id * 100 + 50);
            if id == 1 {
                continue;
            }
            next.show();
        }
        Once(false).await;
        item.show();
    }
}

async fn leaves(last: u32) {
    'outer: for a in 0..3 {
        let first = Many::new(a * 1000);
        for b in 0..3 {
            let second = Many::new(a * 1000 + b * 100 + 10);
            Once(false).await;
            if b == a {
                continue 'outer;
            }
            {
                let third = Many::new(a * 1000 + b * 100 + 20);
                if a == last {
                    break 'outer;
                }
                Once(false).await;
                third.show();
            }
            second.show();
        }
        first.show();
    }
    let behind = Many::new(9000);
    Once(false).await;
    behind.show();
}

/* one that a flag says has moved, beside one that is made meanwhile */
async fn moves(when: u32) {
    let mut i = 0;
    while i < 3 {
        let first = Many::new(i * 100);
        Once(false).await;
        if i == when {
            drop(first);
            let second = Many::new(i * 100 + 30);
            Once(false).await;
            second.show();
            i += 1;
            continue;
        }
        Once(false).await;
        first.show();
        i += 1;
    }
}

fn run<F: Future<Output = ()>>(mut future: F) {
    let mut context = Context::from_waker(Waker::noop());
    let mut stops = 0;
    /* (it is not moved from here on) */
    let mut pinned = unsafe { Pin::new_unchecked(&mut future) };
    while let Poll::Pending = pinned.as_mut().poll(&mut context) {
        stops += 1;
    }
    println!("in {stops}");
}

fn main() {
    run(goes_on());
    run(leaves(2));
    run(leaves(1));
    run(moves(1));
    run(moves(5));
    let mut c = #[coroutine]
    || {
        let mut i = 0;
        while i < 4 {
            let kept = Many::new(i * 10);
            yield i;
            {
                let other = Many::new(i * 10 + 5);
                i += 1;
                if i == 2 {
                    continue;
                }
                if i == 4 {
                    break;
                }
                yield other.0[0];
            }
            kept.show();
        }
    };
    while let CoroutineState::Yielded(n) = Pin::new(&mut c).resume(()) {
        print!("[{n}] ");
    }
    println!();
}
