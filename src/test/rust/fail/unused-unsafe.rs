#![deny(unused_unsafe, unsafe_op_in_unsafe_fn)]

unsafe fn call() {}

unsafe fn plain() {
    call();
    unsafe { call() }
}

fn main() {
    unsafe {}
    unsafe { call() }
    unsafe {
        unsafe { call() }
    }
    unsafe {
        call();
        unsafe { call() }
        let f = || unsafe { plain() };
        f();
    }
}
