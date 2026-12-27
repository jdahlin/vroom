/* const parameters: what may be given for them */
const YES: bool = true;
struct Count<const N: usize>;
struct Byte<const B: u8>;
fn typed<T>() {}
fn counted<const N: usize>() {}
fn small<const N: u8>() {}
fn passes<const N: usize>() {
    small::<N>();
}
fn returns<const N: usize>(x: [i32; N]) -> [i32; 3] {
    x
}
fn takes(_: Count<3>) {}
fn main() {
    counted::<i32>();
    typed::<3>();
    takes(Count::<4>);
    let a = Byte::<300>;
    let b = Byte::<true>;
    let c = Byte::<YES>;
    passes::<3>();
    returns([1, 2, 3]);
    counted();
}
