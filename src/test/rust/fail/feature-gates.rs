/* rust-fail-flags: --edition=2024 */
// What only a nightly rustc has, each asked for by a `#![feature]` that is not
// here: an error where it is written, also in what is not compiled.

#![allow(dead_code, unused)]
#![crate_type = "lib"]

#[rustc_dummy]
fn internal() {}

#[unstable(feature = "a", issue = "none")]
fn unstable() {}

#[track_caller]
fn stable() {}

trait Constant {
    type Default = u8;
    final fn last(&self) {}
}

const trait Called {
    fn f(&self);
}

struct S;

impl const Called for S {
    fn f(&self) {}
}

impl !Send for S {}

auto trait Automatic {}

trait Alias = Clone;

const GENERIC<T>: usize = 1;

macro definition() {}

unsafe extern "C" {
    type Foreign;
}

extern "rust-call" fn convention(_: ()) {}

fn takes(f: impl Fn<(u8,)>) {}

fn never(_: fn(!)) {}

fn returns_never() -> ! {
    loop {}
}

fn expressions(v: Option<u8>) {
    let _ = #[allow(unused)]
    5;
    #[allow(unused)]
    let _ = 5;
    v.match {
        _ => (),
    };
    let _ = for<'a> |x: &'a u8| -> u8 { *x };
    super let x = 5;
}

fn tail() {
    become internal();
}

fn patterns() {
    let mut ref x = 5;
}

#[cfg(false)]
fn left_out() {
    let _: Option<u8> = try { 5 };
}

struct Conditional<T>
where
    #[cfg(true)]
    T: Clone,
{
    of: T,
}

macro_rules! counts {
    ($($e:expr),*) => {
        ${count($e)}
    };
}
