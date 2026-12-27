/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* what a type alias's `impl A` is, asked for while the function that uses it is
   checked, and lifetimes that a bound's `for<'a>` names */
#![feature(type_alias_impl_trait, closure_lifetime_binder)]
use std::future::Future;
use std::pin::pin;
use std::task::{Context, Poll, Waker};

trait Called<I, R>: FnMut(I) -> Self::Made {
    type Made: Future<Output = R>;
}
impl<F, I, R, M: Future<Output = R>> Called<I, R> for F
where
    F: FnMut(I) -> M,
{
    type Made = M;
}
trait Keeps<'a> {}
impl<T> Keeps<'_> for T {}

async fn twice<C, R, F>(mut given: C, mut f: F) -> R
where
    F: for<'a> Called<&'a mut C, R>,
{
    f(&mut given).await;
    f(&mut given).await
}

fn count(given: &mut usize) -> usize {
    type Ret<'a, 'b: 'a> = impl Future<Output = usize> + 'a + Keeps<'b>;
    let mut calls = 0;
    let made = twice(given, for<'a, 'b> |c: &'a mut &'b mut usize| -> Ret<'a, 'b> {
        calls += 1;
        async move {
            **c += 10;
            **c
        }
    });
    let mut made = pin!(made);
    match made.as_mut().poll(&mut Context::from_waker(Waker::noop())) {
        Poll::Ready(found) => found,
        Poll::Pending => 0,
    }
}

struct Id<'id>(fn(&'id ()) -> &'id ());
trait Family {
    type Of<'a>;
}
struct Holds<'id>(Id<'id>, u8);
struct Mark;
impl Family for Mark {
    type Of<'id> = Holds<'id>;
}
fn same<'a>(x: &'a ()) -> &'a () {
    x
}
fn with_id<S: Family, F>(f: F) -> S::Of<'static>
where
    for<'id> F: FnOnce(Id<'id>) -> S::Of<'id>,
{
    f(Id(same))
}

fn main() {
    let mut n = 1;
    println!("{} {}", count(&mut n), n);
    let held = with_id::<Mark, _>(|id| Holds(id, 7));
    (held.0 .0)(&());
    println!("{}", held.1);
}
