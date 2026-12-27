/* rust-run-needs: newer std */
/* What a panic runs on its way: the destructors of what a function has, of
   values that nothing names, of what an assignment replaces, and the rest of a
   destructor or a list that panics itself. */
use std::cell::{Cell, RefCell};
use std::panic::{self, catch_unwind, resume_unwind, AssertUnwindSafe};

thread_local! { static SEEN: RefCell<String> = RefCell::new(String::new()); }
fn see(text: &str) { SEEN.with(|s| s.borrow_mut().push_str(text)); }

struct Loud(&'static str);
impl Drop for Loud { fn drop(&mut self) { see(self.0); } }
struct Failing(&'static str);
impl Drop for Failing { fn drop(&mut self) { see(self.0); if self.0.len() > 3 { return; } see("!"); panic!("in drop of {}", self.0); } }

fn fail() -> Loud { panic!("fail") }
fn take(_: Loud, _: Loud, _: Loud) {}
fn check<R>(name: &str, f: impl FnOnce() -> R) {
    let result = catch_unwind(AssertUnwindSafe(f));
    let seen = SEEN.with(|s| std::mem::take(&mut *s.borrow_mut()));
    let message = match &result {
        Ok(_) => "returned",
        Err(e) => match e.downcast_ref::<&str>() {
            Some(text) => text,
            None => match e.downcast_ref::<String>() { Some(text) => text.as_str(), None => "?" },
        },
    };
    println!("{name}: {seen} ({message})");
}

struct Pair { first: Loud, second: Failing, third: Loud }
struct Outer { a: Loud, b: Loud }
impl Drop for Outer { fn drop(&mut self) { see("outer "); if self.a.0 == "x" { panic!("outer") } } }
enum Choice { One(Loud, Loud), Two }

fn conditional(moves: bool) {
    let a = Loud("a");
    let b = Loud("b");
    if moves { drop(a); }
    let _c = b;
    fail();
}
fn partly() {
    let p = Outer2 { a: Loud("a"), b: Loud("b"), c: Loud("c") };
    let _taken = p.b;
    fail();
}
struct Outer2 { a: Loud, b: Loud, c: Loud }
fn returned() -> Loud { let _a = Failing("own"); Loud("result") }
fn nested() {
    struct Catches;
    impl Drop for Catches {
        fn drop(&mut self) {
            let inner = catch_unwind(|| { let _x = Loud("x"); panic!("inner") });
            see(if inner.is_err() { "caught " } else { "no " });
            see(if std::thread::panicking() { "panicking " } else { "calm " });
        }
    }
    let _c = Catches;
    let _a = Loud("a");
    panic!("outside");
}
struct Counted<'a>(&'a Cell<u32>);
impl Drop for Counted<'_> { fn drop(&mut self) { self.0.set(self.0.get() + 1); } }
impl Clone for Counted<'_> {
    fn clone(&self) -> Self { if self.0.get() == 0 { self.0.set(100); } else if self.0.get() == 100 { panic!("clone") } Counted(self.0) }
}

fn main() {
    panic::set_hook(Box::new(|info| see(&format!("[{}]", info.location().unwrap().line()))));
    check("locals", || { let _a = Loud("a"); { let _b = Loud("b"); } let _c = Loud("c"); fail() });
    check("arguments", || take(Loud("1"), Loud("2"), fail()));
    check("moved", || { let a = Loud("a"); let b = Loud("b"); drop(a); let _ = &b; fail() });
    check("conditional", || conditional(true));
    check("conditional", || conditional(false));
    check("partly", partly);
    check("array", || [Loud("1"), Loud("2"), fail()]);
    check("struct", || Outer { a: Loud("1"), b: fail() });
    check("boxed", || { let _v = vec![Box::new(Loud("1")), Box::new(Loud("2"))]; fail() });
    check("fields", || { let _p = Pair { first: Loud("1"), second: Failing("2"), third: Loud("3") }; });
    check("own drop", || { let _o = Outer { a: Loud("x"), b: Loud("y") }; });
    check("own drop", || { let _o = Outer { a: Loud("w"), b: Loud("y") }; });
    check("elements", || { let _v = [Loud("1"), Loud("2")]; let _w = [Failing("3")]; });
    check("vec", || { let _v = vec![Failing("1")]; let _w = Loud("w"); });
    check("box", || { let _b: Box<dyn std::any::Any> = Box::new((Failing("1"), Loud("2"))); });
    check("assigned", || { let mut a = Failing("old"); let _z = Loud("z"); a = Failing("newer"); std::mem::forget(a); });
    check("held", || { let mut a = (Loud("1"), Failing("2")); a.1 = Failing("other"); let _ = &a; });
    check("choice", || { let _a = Choice::One(Loud("1"), Loud("2")); let _b = Choice::Two; fail() });
    check("returned", returned);
    check("nested", nested);
    check("match", || match Loud("m") { Loud(name) => { let _i = Loud("i"); assert_eq!(name, "n"); } });
    check("loop", || for i in 0..3 { let _i = Loud("i"); if i == 1 { fail(); } });
    check("closure", || { let a = Loud("a"); let f = move || { let _a = &a; fail(); }; f() });
    check("once", || { let a = Loud("a"); let f: Box<dyn FnOnce()> = Box::new(move || { let _a = a; fail(); }); f() });
    check("resumed", || { let _a = Loud("a"); resume_unwind(Box::new("again")) });
    let count = Cell::new(0);
    check("cloned", || { let v = [Counted(&count), Counted(&count)]; v.to_vec() });
    println!("{}", count.get());
    let joined = std::thread::Builder::new().spawn(|| { if true { panic!("thread {}", 1) } 5 }).unwrap().join();
    println!("{:?}", joined.unwrap_err().downcast_ref::<String>());
    let _ = panic::take_hook();
    println!("{:?}", catch_unwind(|| 5).ok());
}
