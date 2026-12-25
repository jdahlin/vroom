/* The bounds of a struct's or enum's parameters say what the types in a value
   that is made of it are. */
trait Named {
    fn name(&self) -> &'static str;
}
impl Named for i64 {
    fn name(&self) -> &'static str {
        "i64"
    }
}

struct Around<T: Named>(T);
struct Field<T>
where
    T: Named,
{
    value: T,
}
enum Either<T: Named> {
    One(T),
    Two { value: T },
}
struct Into2<T, U: From<T>>(T, Option<U>);
struct Only;
impl From<u8> for Only {
    fn from(_: u8) -> Self {
        Only
    }
}

fn main() {
    let around = Around(1);
    let field = Field { value: 2 };
    println!("{} {}", around.0.name(), field.value.name());
    for either in [Either::One(3), Either::Two { value: 4 }] {
        match either {
            Either::One(value) | Either::Two { value } => println!("{} {}", value, value.name()),
        }
    }
    let made: Into2<_, Only> = Into2(5, None);
    println!("{} {}", made.0, made.1.is_none());
}
