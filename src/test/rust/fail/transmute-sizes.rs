/* what transmute refuses in a function of parameters, whether it is called or not */
use std::mem::transmute;

struct Address<T: ?Sized>(*const T);
struct Pair<T>(T, u8);
#[repr(transparent)]
struct Same<T>(T);

/* two pointers to what ends alike, one of which may be null */
unsafe fn pointers<T: ?Sized>(a: &T, b: Address<T>, c: Option<&T>) {
    unsafe {
        let _: *const T = transmute(a);
        let _: Option<&T> = transmute::<&T, _>(a);
        let _: *const T = transmute(b);
        let _: *const T = transmute(c);
    }
}

/* one word each, whatever T is */
unsafe fn words<T, U>(a: &T, b: Pair<&T>, c: Pair<&T>) {
    unsafe {
        let _: &U = transmute(a);
        let _: usize = transmute(a);
        let _: (usize, usize) = transmute(b);
        let _: usize = transmute(c);
    }
}

unsafe fn other_tails<T: ?Sized, U: ?Sized>(a: &T) -> &U {
    unsafe { transmute(a) }
}

unsafe fn a_whole<T>(a: Pair<T>) -> (T, u8) {
    unsafe { transmute(a) }
}

unsafe fn a_wrapped<T>(a: Same<T>) -> T {
    unsafe { transmute(a) }
}

unsafe fn an_array<T, const N: usize>(a: [T; N]) -> [T; N] {
    unsafe { transmute(a) }
}

unsafe fn wrapped_elements<T, const N: usize>(a: [T; N]) -> [Same<T>; N] {
    unsafe { transmute(a) }
}

unsafe fn an_item<T: Iterator>(a: T::Item, b: &T::Item) -> *const T::Item {
    unsafe {
        let _: *const T::Item = transmute(b);
        transmute(a)
    }
}

fn nothing() {}

fn main() {
    unsafe {
        let _: fn() = transmute(nothing);
        let _: Option<fn()> = transmute(nothing as fn());
        let _: u32 = transmute(1u64);
        let _: [u8; 4] = transmute(1u32);
    }
}
