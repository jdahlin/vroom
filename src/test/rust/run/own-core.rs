/* rust-run-needs: newer */
/* #![no_core]: a crate that brings the items the language needs itself, whose
   traits stand for the library's own */
#![feature(no_core, lang_items, rustc_attrs, auto_traits)]
#![allow(dead_code, internal_features, non_camel_case_types)]
#![no_core]
#![no_main]

#[lang = "pointee_sized"]
trait PointeeSized {}
#[lang = "meta_sized"]
trait MetaSized: PointeeSized {}
#[lang = "sized"]
trait Sized: MetaSized {}
#[lang = "copy"]
trait Copy {}
#[lang = "legacy_receiver"]
trait Receiver {}
#[lang = "freeze"]
unsafe auto trait Freeze {}
#[lang = "add"]
trait Add<Rhs = Self> {
    type Output;
    fn add(self, rhs: Rhs) -> Self::Output;
}

impl Copy for i32 {}
impl Copy for u8 {}
impl<T: PointeeSized> Copy for *const T {}
impl<T: PointeeSized> Receiver for &T {}
impl Add for i32 {
    type Output = i32;
    fn add(self, rhs: i32) -> i32 {
        self + rhs
    }
}

/* one of its own, which no library has */
trait Shown {
    fn show(&self);
}

struct Digit(i32);
impl Copy for Digit {}
impl Add for Digit {
    type Output = Digit;
    fn add(self, rhs: Digit) -> Digit {
        Digit(self.0 + rhs.0)
    }
}

unsafe extern "C" {
    fn putchar(c: i32) -> i32;
}

impl Shown for Digit {
    fn show(&self) {
        unsafe {
            putchar(48 + self.0);
        }
    }
}

#[unsafe(no_mangle)]
extern "C" fn main(_: i32, _: *const *const u8) -> i32 {
    let three = Digit(1) + Digit(2);
    three.show();
    (three + three).show();
    unsafe {
        putchar(10);
    }
    0
}
