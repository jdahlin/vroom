/* Enums whose discriminants are of 128 bits. */
/* rust-run-needs: newer */
#[repr(i128)]
#[derive(Clone, Copy, PartialEq, Debug)]
enum Signed {
    Zero = 0,
    Large = u64::MAX as i128 + 1,
    Negative = -1,
    Least = i128::MIN,
    Next,
}

#[repr(u128)]
enum Value {
    Number(u8) = 1 << 100,
    Text(&'static str) = 5,
    Nothing,
}

static KEPT: [Value; 3] = [Value::Nothing, Value::Text("kept"), Value::Number(3)];
const LEAST: i128 = Signed::Least as i128;

fn show(v: &Value) {
    match v {
        Value::Number(n) => println!("number {n}"),
        Value::Text(t) => println!("text {t}"),
        Value::Nothing => println!("nothing"),
    }
    /* (its tag is first in memory) */
    println!("{}", unsafe { *(v as *const Value as *const u128) });
}

fn main() {
    for s in [Signed::Zero, Signed::Large, Signed::Negative, Signed::Least, Signed::Next] {
        println!("{:?} {} {}", s, s as i128, s as i8);
    }
    println!("{}", LEAST);
    println!("{}", Signed::Large == Signed::Zero);
    for v in &KEPT {
        show(v);
    }
    show(&Value::Number(9));
    println!("{}", core::mem::size_of::<Signed>());
}
