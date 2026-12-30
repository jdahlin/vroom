/* What a constant names in the branch of an `if` that is not taken is not
   evaluated, in a closure there neither
   (reference.items.const.eval, which leaves it to the compiler). */
struct Foo<T, const N: usize>(T);

impl<T, const N: usize> Foo<T, N> {
    const CHECKED: () = if N == 0 { panic!() };
}

struct Invoke<T, const N: usize>(T);

impl<T, const N: usize> Invoke<T, N> {
    const FUNCTION: fn() -> u32 = if N != 0 {
        || {
            Foo::<T, N>::CHECKED;
            1
        }
    } else {
        || 2
    };
}

struct Never<T>(T);

impl<T> Never<T> {
    const VALUE: u32 = panic!();
}

const fn never<T>() -> u32 {
    Never::<T>::VALUE
}

struct Branch<T, const N: usize>(T);

impl<T, const N: usize> Branch<T, N> {
    const VALUE: u32 = if N > 3 { never::<T>() } else { 5 };
}

fn main() {
    assert!(Invoke::<(), 0>::FUNCTION() == 2);
    assert!(Invoke::<(), 4>::FUNCTION() == 1);
    assert!(Branch::<u8, 0>::VALUE == 5);
    assert!(Branch::<u8, 3>::VALUE == 5);
}
