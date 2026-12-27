/* rust-run-needs: core */
/* Option, Result, mem and ptr of core's own files */
use std::mem;
use std::ptr;
use std::mem::{ManuallyDrop, MaybeUninit};
use std::ptr::NonNull;

#[derive(Debug, Clone, PartialEq)]
struct Item { id: u32, name: &'static str }

#[derive(Debug)]
enum Problem { Parse(ParseProblem), Range(i64) }
#[derive(Debug, PartialEq, Clone, Copy)]
struct ParseProblem(char);
impl From<ParseProblem> for Problem {
    fn from(p: ParseProblem) -> Problem { Problem::Parse(p) }
}
fn digit(c: char) -> Result<i64, ParseProblem> {
    c.to_digit(10).map(|d| d as i64).ok_or(ParseProblem(c))
}
fn number(text: &str) -> Result<i64, Problem> {
    let mut n = 0;
    for c in text.chars() {
        n = n * 10 + digit(c)?;
        if n > 1000 { return Err(Problem::Range(n)); }
    }
    Ok(n)
}
fn first_even(items: &[i32]) -> Option<&i32> {
    let mut found = None;
    for i in items { if i % 2 == 0 { found = found.or(Some(i)); } }
    found
}
fn options() {
    let some = Some(3);
    let none: Option<i32> = None;
    println!("{:?} {:?}", some.map(|x| x * 2), none.map(|x| x * 2));
    println!("{} {}", some.map_or(0, |x| x + 1), none.map_or(7, |x| x + 1));
    println!("{} {}", some.unwrap_or_else(|| 9), none.unwrap_or_else(|| 9));
    println!("{:?} {:?}", some.and_then(|x| if x > 2 { Some(x as f64 / 2.0) } else { None }), some.filter(|x| *x > 5));
    println!("{:?} {:?}", none.or_else(|| Some(1)), some.xor(none));
    println!("{:?} {:?}", some.zip(Some('a')), some.zip(None::<u8>));
    let mut slot = None;
    *slot.get_or_insert_with(|| 5) += 1;
    println!("{:?}", slot); println!("{:?}", slot.replace(8)); println!("{:?}", slot.take());
    println!("{:?}", slot);
    println!("{:?} {:?}", Some(Some(4)).flatten(), Some(Ok::<i32, u8>(4)).transpose());
    println!("{} {}", some > none, some.max(Some(8)).unwrap());
    let item = Some(Item { id: 1, name: "one" });
    println!("{:?} {}", item.as_ref().map(|i| i.name), item.clone().unwrap().id);
    println!("{:?} {:?}", item.is_some(), first_even(&[1, 4, 6]).copied());
    for x in some { println!("in {}", x); }
    for x in &item { println!("in {}", x.name); }
    println!("{:?}", some.iter().next());
    println!("{} {}", mem::size_of::<Option<NonNull<u8>>>(), mem::size_of::<Option<&u8>>());
}
fn results() {
    println!("{:?} {:?}", number("123"), number("99999"));
    println!("{:?}", number("1x"));
    let good: Result<i32, &str> = Ok(2);
    let bad: Result<i32, &str> = Err("bad");
    println!("{:?} {:?}", good.map(|x| x + 1), bad.map_err(|e| e.len()));
    println!("{} {}", good.unwrap_or(0), bad.unwrap_or_else(|e| e.len() as i32));
    println!("{:?} {:?}", good.and_then(|x| if x > 5 { Ok(x) } else { Err("small") }), bad.or_else(|_| Ok::<i32, ()>(1)));
    println!("{:?} {:?} {:?}", good.ok(), bad.err(), bad.is_err());
    println!("{} {}", good.map_or(1, |x| x * 9), good == Ok(2));
    let mut m = good;
    if let Ok(x) = m.as_mut() { *x = 40; }
    println!("{:?} {}", m, m.iter().next().is_some());
}
union Bits { float: f32, bits: u32, bytes: [u8; 4] }
fn memory() {
    let (mut a, mut b) = (Item { id: 1, name: "a" }, Item { id: 2, name: "b" });
    mem::swap(&mut a, &mut b);
    let old = mem::replace(&mut a, Item { id: 3, name: "c" });
    println!("{:?} {:?} {:?}", a, b, old);
    let mut n = 5; println!("{} {}", mem::take(&mut n), n);
    println!("{} {} {}", mem::size_of::<Item>(), mem::align_of::<u16>(), mem::size_of_val(&[1u16, 2, 3]));
    println!("{} {}", mem::size_of_val("four"), mem::align_of_val(&1u64));
    println!("{}", mem::discriminant(&Some(1)) == mem::discriminant(&Some(2)));
    println!("{}", mem::discriminant(&Some(1)) == mem::discriminant(&None));
    let u = Bits { float: 1.0 };
    println!("{:x} {:?} {}", unsafe { u.bits }, unsafe { u.bytes }, mem::size_of::<Bits>());
    let mut u = u; u.bits = 0x40000000; println!("{}", unsafe { u.float });
    let mut cell = MaybeUninit::<Item>::uninit();
    unsafe { cell.as_mut_ptr().write(Item { id: 9, name: "late" }); println!("{:?}", cell.assume_init()); }
    let kept = ManuallyDrop::new(Item { id: 4, name: "kept" });
    println!("{:?}", ManuallyDrop::into_inner(kept));
    let z: (u32, u8) = unsafe { mem::zeroed() }; println!("{:?}", z);
    println!("{}", unsafe { mem::transmute::<f32, u32>(1.5) });
    mem::forget(z); println!("{}", mem::needs_drop::<u8>());
}
fn pointers() {
    let mut a = [1, 2, 3, 4, 5];
    let p = a.as_mut_ptr();
    unsafe {
        *p.add(1) = 20;
        ptr::swap(p, p.add(4));
        println!("{} {}", ptr::read(p), p.offset(2).read());
        ptr::write(p.add(3), 40);
        ptr::copy(p, p.add(1), 3);
        println!("{:?} {}", a, p.add(3).offset_from(p));
        let mut b = [0; 5];
        ptr::copy_nonoverlapping(p, b.as_mut_ptr(), 5);
        println!("{:?} {}", b, a == b);
        ptr::write_bytes(p, 0, 2);
        println!("{:?} {}", a, ptr::replace(p, 6));
        println!("{:?}", &*ptr::slice_from_raw_parts(p, 3));
    }
    let null: *const i32 = ptr::null();
    println!("{} {:?}", null.is_null(), unsafe { null.as_ref() });
    println!("{} {}", ptr::eq(&a[0], &a[0]), ptr::eq(&a[0], &a[1]));
    let mut x = 5;
    let mut n = NonNull::new(&mut x as *mut i32).unwrap();
    unsafe { *n.as_mut() += 1; println!("{} {}", *n.as_ref(), *n.as_ptr()); }
    println!("{:?}", NonNull::new(ptr::null_mut::<u8>()).is_none());
    println!("{}", NonNull::<u64>::dangling().as_ptr() as usize);
}
fn main() { options(); results(); memory(); pointers(); }
