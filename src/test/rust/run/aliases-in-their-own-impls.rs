/* An alias of a projection is used again, of other types, by the impl that it
   is looked for in; and `Self::Error` is of the trait that a function's `where`
   asks (reference.items.type, .items.associated.type). */
use core::marker::PhantomData;
use core::ops::{Add, Mul};

struct Zero;
struct One;
struct End;
struct Digits<U, B>(PhantomData<(U, B)>);

type Sum<A, B> = <A as Add<B>>::Output;
type Product<A, B> = <A as Mul<B>>::Output;

trait Number {
    const VALUE: u32;
}

impl Number for End {
    const VALUE: u32 = 0;
}
impl<U: Number> Number for Digits<U, Zero> {
    const VALUE: u32 = 2 * U::VALUE;
}
impl<U: Number> Number for Digits<U, One> {
    const VALUE: u32 = 2 * U::VALUE + 1;
}

impl Add<End> for End {
    type Output = End;
    fn add(self, _: End) -> End {
        End
    }
}
impl<U, B> Add<Digits<U, B>> for End {
    type Output = Digits<U, B>;
    fn add(self, other: Digits<U, B>) -> Digits<U, B> {
        other
    }
}
impl<U, V, C> Add<Digits<V, C>> for Digits<U, Zero>
where
    U: Add<V>,
{
    type Output = Digits<Sum<U, V>, C>;
    fn add(self, _: Digits<V, C>) -> Self::Output {
        Digits(PhantomData)
    }
}

impl<U, B> Mul<Digits<U, B>> for End {
    type Output = End;
    fn mul(self, _: Digits<U, B>) -> End {
        End
    }
}
impl<U, V, B> Mul<Digits<V, B>> for Digits<U, Zero>
where
    U: Mul<Digits<V, B>>,
{
    type Output = Digits<Product<U, Digits<V, B>>, Zero>;
    fn mul(self, _: Digits<V, B>) -> Self::Output {
        Digits(PhantomData)
    }
}
impl<U, V, B> Mul<Digits<V, B>> for Digits<U, One>
where
    U: Mul<Digits<V, B>>,
    Digits<Product<U, Digits<V, B>>, Zero>: Add<Digits<V, B>>,
{
    type Output = Sum<Digits<Product<U, Digits<V, B>>, Zero>, Digits<V, B>>;
    fn mul(self, _: Digits<V, B>) -> Self::Output {
        loop {}
    }
}

type N1 = Digits<End, One>;
type N2 = Digits<N1, Zero>;
type N4 = Digits<N2, Zero>;
type N5 = Digits<N2, One>;

trait Turn<T> {
    type Error;
    fn turn(self) -> Result<T, Self::Error>;
}
impl Turn<u32> for u64 {
    type Error = u64;
    fn turn(self) -> Result<u32, u64> {
        if self > 100 {
            return Err(self);
        }
        Ok(self as u32)
    }
}

trait Into2: Sized {
    fn into2<T>(self) -> Result<T, Self::Error>
    where
        Self: Turn<T>,
    {
        self.turn()
    }
}
impl Into2 for u64 {}

fn main() {
    assert!(<Product<N4, N2> as Number>::VALUE == 8);
    assert!(<Product<N2, N5> as Number>::VALUE == 10);
    assert!(matches!(Into2::into2::<u32>(7u64), Ok(7)));
    assert!(matches!(Into2::into2::<u32>(700u64), Err(700)));
}
