/* rust-fail-flags: --edition=2021 */
// What is changed, or borrowed as mutable, and may not be; and what is given a
// value twice.
use std::ops::Index;

struct String;

impl String {
    fn new() -> String {
        String
    }
    fn clear(&mut self) {}
    fn len(&self) -> usize {
        0
    }
}

struct P {
    a: String,
    b: String,
}

struct Shared;

impl Index<i32> for Shared {
    type Output = i32;
    fn index(&self, _: i32) -> &i32 {
        &0
    }
}

static FIXED: i32 = 1;
static mut FREE: i32 = 1;

fn twice() {
    let x = 1;
    x = 2;
}

fn late() {
    let x;
    loop {
        x = 1;
    }
}

fn parameter(x: i32) {
    x = 2;
}

fn once(x: String) {
    x.clear();
}

fn again(x: String) {
    let y = &mut x;
    x.clear();
}

fn shared(x: &P) {
    x.a.clear();
    x.b = String::new();
}

fn through(x: &&mut P, y: &mut P, z: *const P, w: *mut P) {
    x.a = String::new();
    y.a = String::new();
    unsafe {
        (*z).a = String::new();
        (*w).a = String::new();
    }
}

fn statics() {
    FIXED = 2;
    unsafe {
        FREE = 2;
    }
}

fn patterns(x: Option<i32>) {
    if let Some(ref mut y) = x {
        *y = 1;
    }
}

fn indexed(mut s: Shared) {
    s[1] = 2;
    let r = &mut s[2];
}

fn closures(x: i32, mut y: i32) {
    let mut c = || x = 1;
    c();
    let d = || y = 1;
    d();
}

fn call(f: impl Fn()) {
    f()
}

fn call_again(mut f: impl FnMut()) {
    f()
}

fn expected(mut x: i32, s: String, t: String) {
    call(|| x = 1);
    call(|| drop(s));
    call_again(|| drop(t));
}

fn main() {}
