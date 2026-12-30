/* a constructor is one function, wherever its address is asked for */
struct S(u8);
struct G<T>(T);
enum E {
    U(u8),
    V(u8),
}

fn of_struct() -> fn(u8) -> S {
    S
}
fn of_variant() -> fn(u8) -> E {
    E::U
}
fn of_generic<T>() -> fn(T) -> G<T> {
    G
}

fn main() {
    println!("{}", of_struct() as usize == S as usize);
    println!("{}", of_variant() as usize == E::U as usize);
    println!("{}", of_generic::<u8>() as usize == G::<u8> as usize);
    println!("{} {}", of_struct()(1).0, of_generic::<u64>()(1 << 40).0);
    let E::V(x) = (E::V as fn(u8) -> E)(3) else { return };
    let E::U(y) = of_variant()(x + 1) else { return };
    println!("{x} {y}");
}
