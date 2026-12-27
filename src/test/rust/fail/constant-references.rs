// What a constant refers to has to last.
const fn dangling(n: u32) -> &'static u32 {
    &(n + 1)
}

const GONE: &u32 = dangling(1);
const WRITTEN: &mut [i32] = &mut [1, 2];

fn main() {
    println!("{} {:?}", GONE, WRITTEN);
}
