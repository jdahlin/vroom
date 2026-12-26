/* What a constant's value refers to is there for good, and not changed. */
struct Holder<T>(T);

const fn held(x: &mut i32) -> Holder<&mut i32> {
    Holder(x)
}

const WRITTEN: &mut i32 = &mut 5;
const IN_TUPLE: (&mut i32, i32) = (&mut 1, 2);
const IN_STRUCT: Holder<&mut i32> = Holder(&mut 1);
const IN_BRANCH: &mut i32 = if true { &mut 1 } else { &mut 2 };
static OF_STATIC: &mut [i32; 2] = &mut [1, 2];
static mut MAY_CHANGE: &mut i32 = &mut 3;
const PASSED: Holder<&mut i32> = held(&mut 1);
static mut PASSED_TOO: Holder<&mut i32> = held(&mut 1);
const OF_BLOCK: &i32 = {
    let x = 1;
    &x
};
const MEANWHILE: i32 = *held(&mut 1).0;

fn main() {
    *OF_STATIC = [3, 4];
    OF_STATIC[0] = 3;
}

fn block() {
    let _ = const { &mut 1 };
}
