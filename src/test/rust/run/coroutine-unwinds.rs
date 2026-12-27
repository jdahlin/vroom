/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* a panic in the destructor of an array's element: what the coroutine still has
   is dropped, and is not written over meanwhile */
use std::cell::Cell;
use std::future::Future;
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::pin::Pin;
use std::rc::Rc;
use std::task::{Context, Poll, RawWaker, RawWakerVTable, Waker};

struct Log(Rc<Cell<u32>>);
impl Drop for Log {
    fn drop(&mut self) {
        self.0.set(self.0.get() * 10 + 9);
    }
}

struct Part<'a>(u32, &'a Log);
impl Drop for Part<'_> {
    fn drop(&mut self) {
        let log = &(self.1).0;
        log.set(log.get() * 10 + self.0);
        if self.0 == 1 {
            panic!("the first one");
        }
    }
}

struct Later<T>(bool, Option<T>);
impl<T: Unpin> Future for Later<T> {
    type Output = T;
    fn poll(mut self: Pin<&mut Self>, _: &mut Context<'_>) -> Poll<T> {
        if self.0 {
            return Poll::Ready(self.1.take().unwrap());
        }
        self.0 = true;
        Poll::Pending
    }
}

impl Log {
    fn part(&self, number: u32) -> impl Future<Output = Part<'_>> + '_ {
        Later(false, Some(Part(number, self)))
    }
}

async fn parts(log: Rc<Log>) {
    let _all = [log.part(1).await, log.part(2).await, log.part(3).await];
}

const NOTHING: RawWakerVTable = RawWakerVTable::new(again, ignore, ignore, ignore);
fn again(_: *const ()) -> RawWaker {
    RawWaker::new(std::ptr::null(), &NOTHING)
}
fn ignore(_: *const ()) {}

fn main() {
    std::panic::set_hook(Box::new(|_| {}));
    let count = Rc::new(Cell::new(0));
    let given = Rc::new(Log(count.clone()));
    let result = catch_unwind(AssertUnwindSafe(move || {
        let waker = unsafe { Waker::from_raw(again(std::ptr::null())) };
        let mut context = Context::from_waker(&waker);
        let mut whole = Box::pin(parts(given));
        while whole.as_mut().poll(&mut context).is_pending() {}
    }));
    assert!(result.is_err());
    assert_eq!((count.get(), Rc::strong_count(&count)), (1239, 1));
}
