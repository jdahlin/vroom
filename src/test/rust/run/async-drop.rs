/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* An async body waits for the destructors of what it drops, where they are
   async; not in a box, an assignment, or a future that has not begun. */
#![feature(async_drop)]
#![allow(incomplete_features, dead_code, unused)]
use std::mem::ManuallyDrop;
use std::{future::{Future, async_drop_in_place, AsyncDrop}, pin::{pin, Pin}, sync::{mpsc, Arc}, task::{Context, Poll, Wake, Waker}};
struct Yield(bool);
impl Future for Yield { type Output = (); fn poll(mut self: Pin<&mut Self>, c: &mut Context<'_>) -> Poll<()> { if self.0 { Poll::Ready(()) } else { self.0 = true; print!("~"); c.waker().wake_by_ref(); Poll::Pending } } }
struct F(u32);
impl Drop for F { fn drop(&mut self) { print!("sync{} ", self.0) } }
impl AsyncDrop for F { async fn drop(self: Pin<&mut Self>) { print!("a{}", self.0); Yield(false).await; print!("b{} ", self.0) } }
struct S(u32); impl Drop for S { fn drop(&mut self) { print!("S{} ", self.0) } }
struct Both(u32, F, S, F); impl Drop for Both { fn drop(&mut self) { print!("Both{} ", self.0) } }
struct AB(u32, F, S); impl Drop for AB { fn drop(&mut self) { print!("AB{} ", self.0) } }
impl AsyncDrop for AB { async fn drop(self: Pin<&mut Self>) { print!("asyncAB{} ", self.0); } }
enum E { A(F), B(S, F), C }
trait Tr {} impl Tr for F {}
async fn locals() { let _a = F(1); let _b = S(2); let _c = F(3); }
async fn early(b: bool) -> u32 { let _a = F(1); if b { return 5; } let _c = F(3); 6 }
async fn temp() { F(1); let _ = F(2); let _x = (F(3).0, S(4).0); print!("end "); }
async fn assign() { let mut a = F(1); a = F(2); print!("set "); let mut t = (F(3), F(4)); t.1 = F(5); }
async fn moved() { let t = (F(1), F(2), S(3)); drop(t.0); print!("m "); let a = [F(4), F(5), F(6)]; let [_, x, _] = a; }
async fn nested() { let _t = Both(9, F(1), S(2), F(3)); let _u = AB(8, F(4), S(5)); }
async fn enums(n: u32) { let _e = match n { 0 => E::A(F(1)), 1 => E::B(S(2), F(3)), _ => E::C }; let _o = Some(F(7)); let _n: Option<F> = None; }
async fn boxes() { let _b = Box::new(F(1)); let _s: Box<[F]> = Box::new([F(2), F(3)]); let _d: Box<dyn Tr> = Box::new(F(4)); let _v = vec![F(5)]; }
async fn params(a: F, _: F, b: S) { print!("in "); }
async fn inner(_f: F) { let _g = F(2); Yield(false).await; print!("inner "); }
async fn calls() { inner(F(1)).await; print!("back "); }
async fn unpolled() { let _f = inner(F(1)); print!("not run "); }
async fn boxed() { let mut f = Box::pin(inner(F(1))); let mut c = std::future::poll_fn(|c| { let _ = f.as_mut().poll(c); Poll::Ready(()) }); c.await; print!("half "); }
async fn looped() { for i in 0..3 { let _f = F(i); if i == 1 { continue; } let _g = F(i + 10); if i == 2 { break; } } }
async fn cond(b: bool) { let f = F(1); if b { drop(f); } print!("after "); }
async fn block() { let v = async { let _f = F(1); 7 }.await; print!("{v} "); let c = async |x: u32| { let _f = F(x); }; c(4).await; }
async fn mdrop() { let _m = ManuallyDrop::new(F(1)); let f = F(2); std::mem::forget(f); }
async fn generic<T>(t: T) { let _t = t; print!("g "); }
async fn matching() { match (F(1), F(2)) { (_a, _) => print!("arm ") } if let Some(_x) = Some(F(3)) { print!("iflet ") } }
async fn asks() -> Option<u32> { let _f = F(1); let x: Option<u32> = None; let y = x?; Some(y) }

async fn moved2() { let t = (F(1), F(2), S(3)); drop(t.0); print!("m "); }
async fn moved3() { let a = [F(4), F(5), F(6)]; let [_, x, _] = a; }
async fn heap() { let _b = Box::new(F(1)); print!("x "); }
async fn slice() { let _s: Box<[F]> = Box::new([F(2), F(3)]); }
async fn object() { let _d: Box<dyn Tr> = Box::new(F(4)); }
async fn vector() { let _v = vec![F(5)]; }
async fn clos() { let f = F(1); let _c = move || { let _ = &f; }; }
async fn brk() { let v = 'l: { let _f = F(1); if true { break 'l 3; } 4 }; print!("{v} "); }
async fn late() { let f; let g = F(2); f = F(1); }
async fn arg() -> u32 { fn take(f: F) {} take(F(1)); let v = std::convert::identity(F(2)); v.0 }
async fn refs() { let r = &F(1); let m = &mut F(2); print!("r "); }
async fn uninit() { let f: F; if std::hint::black_box(false) { f = F(1); } print!("u "); }
struct G<T>(T);
async fn gen2() { let _g = G((F(1), G(F(2)))); }
struct W<'a>(&'a F, F); impl Drop for W<'_> { fn drop(&mut self) { print!("W ") } } impl AsyncDrop for W<'_> { async fn drop(mut self: Pin<&mut Self>) { let _l = F(5); print!("w{} ", self.0.0); } }
async fn borrow() { let f = F(1); let _w = W(&f, F(2)); }
async fn stmts() { F(1); { F(2) }; if F(3).0 == 3 { print!("then ") } match F(4).0 { _ => print!("m ") } }
fn main() {
    println!("locals"); block_on(locals()); println!();
    for b in [false, true] { println!("early"); block_on(early(b)); println!(); }
    println!("temp"); block_on(temp()); println!();
    println!("assign"); block_on(assign()); println!();
    println!("nested"); block_on(nested()); println!();
    for n in 0..3 { println!("enums"); block_on(enums(n)); println!(); }
    println!("boxes"); block_on(boxes()); println!();
    println!("params"); block_on(params(F(1), F(2), S(3))); println!();
    println!("calls"); block_on(calls()); println!();
    println!("unpolled"); block_on(unpolled()); println!();
    println!("looped"); block_on(looped()); println!();
    for b in [false, true] { println!("cond"); block_on(cond(b)); println!(); }
    println!("block"); block_on(block()); println!();
    println!("mdrop"); block_on(mdrop()); println!();
    println!("matching"); block_on(matching()); println!();
    println!("asks"); block_on(asks()); println!();
    println!("moved2"); block_on(moved2()); println!();
    println!("heap"); block_on(heap()); println!();
    println!("slice"); block_on(slice()); println!();
    println!("object"); block_on(object()); println!();
    println!("vector"); block_on(vector()); println!();
    println!("clos"); block_on(clos()); println!();
    println!("brk"); block_on(brk()); println!();
    println!("late"); block_on(late()); println!();
    println!("arg"); block_on(arg()); println!();
    println!("refs"); block_on(refs()); println!();
    println!("uninit"); block_on(uninit()); println!();
    println!("gen2"); block_on(gen2()); println!();
    println!("borrow"); block_on(borrow()); println!();
    println!("stmts"); block_on(stmts()); println!();
}
fn block_on<F>(fut_unpin: F) -> F::Output
where
    F: Future,
{
    let mut fut_pin = pin!(ManuallyDrop::new(fut_unpin));
    let mut fut: Pin<&mut F> = unsafe {
        Pin::map_unchecked_mut(fut_pin.as_mut(), |x| &mut **x)
    };
    let (waker, rx) = simple_waker();
    let mut context = Context::from_waker(&waker);
    let rv = loop {
        match fut.as_mut().poll(&mut context) {
            Poll::Ready(out) => break out,
            // expect wake in polls
            Poll::Pending => rx.try_recv().unwrap(),
        }
    };
    let drop_fut_unpin = unsafe { async_drop_in_place(fut.get_unchecked_mut()) };
    let mut drop_fut: Pin<&mut _> = pin!(drop_fut_unpin);
    loop {
        match drop_fut.as_mut().poll(&mut context) {
            Poll::Ready(()) => break,
            Poll::Pending => rx.try_recv().unwrap(),
        }
    }
    rv
}

fn simple_waker() -> (Waker, mpsc::Receiver<()>) {
    struct SimpleWaker {
        tx: std::sync::mpsc::Sender<()>,
    }

    impl Wake for SimpleWaker {
        fn wake(self: Arc<Self>) {
            self.tx.send(()).unwrap();
        }
    }

    let (tx, rx) = mpsc::channel();
    (Waker::from(Arc::new(SimpleWaker { tx })), rx)
}
