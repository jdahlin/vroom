/* a reference to an array cast to a pointer to its elements
   (reference.expressions.operator-expr.type-cast) */
fn main() {
    let a = [1u8, 2, 3];
    let p = &a as *const u8;
    let mut m = [4i32, 5];
    let r = &mut m;
    let w = r as *mut i32;
    unsafe {
        *w.add(1) = 9;
        println!("{} {}", *p.add(2), r[1]);
    }
    let mut n = [7u16; 2];
    println!("{}", unsafe { *(&mut n as *const u16) });
    /* to the array, or to an element, as its use says */
    let q = &a as *const _;
    let same: *const u8 = q;
    let whole = &a as *const _;
    let array: *const [u8; 3] = whole;
    let left = &a as *const _;
    println!("{} {:?} {}", unsafe { *same }, unsafe { *array }, left == &a as *const [u8; 3]);
    println!("{}", (&a as *const _ as usize) == p as usize);
    println!("{}", unsafe { *(b"a" as *const _ as *const i8) });
    /* a pointer to what is not known yet: the cast does not say what it is */
    let mut some = None;
    let into = &raw mut some as *mut i8;
    some = Some(300u16);
    println!("{:?} {}", some, into.is_null());
    let none = core::ptr::null();
    let small = none as *const u8;
    let wide: *const u64 = none;
    println!("{}", small.is_null() && wide.is_null());
    let bytes = "a".as_ptr();
    let other = bytes as *const _;
    let signed: *const i8 = other;
    println!("{}", unsafe { *signed });
}
