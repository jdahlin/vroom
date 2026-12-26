/* gen and async gen blocks and functions, and `for await`. */
/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
#![feature(gen_blocks, async_iterator, async_for_loop)]
use std::async_iter::AsyncIterator;
use std::future::Future;
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::pin::pin;
use std::task::{Context, Poll, Waker};

fn run<F: Future>(f: F) -> F::Output {
    let mut f = pin!(f);
    let mut cx = Context::from_waker(Waker::noop());
    loop {
        if let Poll::Ready(v) = f.as_mut().poll(&mut cx) {
            return v;
        }
    }
}

gen fn runs(of: &str) -> (char, usize) {
    let mut last = None;
    for c in of.chars() {
        last = match last {
            Some((l, n)) if l == c => Some((l, n + 1)),
            Some(whole) => {
                yield whole;
                Some((c, 1))
            }
            None => Some((c, 1)),
        };
    }
    if let Some(whole) = last {
        yield whole;
    }
}

async fn wait(x: u32) -> u32 {
    std::future::ready(x + 1).await
}
async gen fn counts() -> u32 {
    for i in 0..3 {
        let next = wait(i).await;
        yield next;
    }
}

fn main() {
    println!("{:?}", runs("aabccc").collect::<Vec<_>>());
    println!("{:?}", runs("").next());
    let mut squares = gen {
        for i in 1..4u32 {
            yield i * i;
        }
    };
    println!("{:?}", squares.by_ref().sum::<u32>());
    println!("{:?} {:?}", squares.next(), squares.next());

    std::panic::set_hook(Box::new(|_| {}));
    let mut fails = gen {
        yield 1;
        panic!("in the middle");
    };
    println!("{:?}", fails.next());
    println!("{}", catch_unwind(AssertUnwindSafe(|| fails.next())).is_err());

    run(async {
        let mut sum = 0;
        'all: for await x in counts() {
            for y in 0..2 {
                if x == 3 && y == 1 {
                    break 'all;
                }
            }
            sum += x;
        }
        println!("{sum}");
    });
    let mut ends = pin!(counts());
    let mut cx = Context::from_waker(Waker::noop());
    while let Poll::Ready(Some(x)) = ends.as_mut().poll_next(&mut cx) {
        println!("{x}");
    }
    println!("{:?}", ends.as_mut().poll_next(&mut cx));
}
