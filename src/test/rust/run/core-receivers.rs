/* rust-run-needs: core */
// receivers behind pointers, Any, == of what has no size, casts to *const _
use std::any::Any;
use std::pin::Pin;
use std::rc::Rc;
struct N {
    a: u32,
}
impl N {
    fn count(self: &Rc<Self>) -> usize {
        Rc::strong_count(self)
    }
    fn with(self: &Rc<Self>, c: Rc<N>) -> u32 {
        c.a * 10 + self.a
    }
    fn unique(self: &mut Rc<N>) -> Option<&mut N> {
        Rc::get_mut(self)
    }
    fn boxed(self: &Box<Self>) -> u32 {
        self.a
    }
    fn into_boxed(self: Box<Self>) -> u32 {
        self.a + 1
    }
    fn pinned(self: Pin<&mut Self>) -> u32 {
        let n = self.get_mut();
        n.a += 1;
        n.a
    }
}
trait Run {
    fn run(self: Box<Self>) -> String;
    fn look(self: Rc<Self>) -> usize;
    fn step(self: Pin<&mut Self>) -> u32;
}
impl Run for N {
    fn run(self: Box<Self>) -> String {
        format!("ran {}", self.a)
    }
    fn look(self: Rc<Self>) -> usize {
        Rc::strong_count(&self)
    }
    fn step(mut self: Pin<&mut Self>) -> u32 {
        self.a *= 2;
        self.a
    }
}
struct Text {
    inner: [u8],
}
impl Text {
    fn new(s: &str) -> &Text {
        unsafe { &*(s as *const str as *const Text) }
    }
}
impl PartialEq for Text {
    fn eq(&self, o: &Text) -> bool {
        self.inner == o.inner
    }
}
impl PartialEq<str> for Text {
    fn eq(&self, o: &str) -> bool {
        *self == *Text::new(o)
    }
}
struct Place {
    p: *const u8,
}
fn at_or_before<T>(x: *mut T, s: &Place) -> bool {
    x as *const _ <= s.p
}
struct Loud(i32);
impl Drop for Loud {
    fn drop(&mut self) {
        print!("-{} ", self.0);
    }
}
fn main() {
    let mut n = Rc::new(N { a: 5 });
    println!("{}", n.count());
    let m = n.clone();
    println!("{} {}", n.count(), m.with(Rc::new(N { a: 3 })));
    println!("{}", n.unique().is_none());
    drop(m);
    n.unique().unwrap().a = 7;
    println!("{} {}", n.a, (&n).count());
    let mut b = Box::new(N { a: 6 });
    println!(
        "{} {} {}",
        b.boxed(),
        Pin::new(&mut *b).pinned(),
        b.into_boxed()
    );
    let r: Box<dyn Run> = Box::new(N { a: 1 });
    println!("{}", r.run());
    let r: Rc<dyn Run> = n;
    println!("{} {}", r.clone().look(), r.look());
    let mut p: Pin<Box<dyn Run>> = Box::pin(N { a: 4 });
    println!("{} {}", p.as_mut().step(), p.as_mut().step());

    let x = 5i32;
    let v: &dyn Any = &x;
    println!("{} {:?}", v.is::<i32>(), v.downcast_ref::<u32>());
    let v: &(dyn Any + Send + Sync) = &x;
    println!("{:?} {}", v.downcast_ref::<i32>(), v.is::<&i32>());
    let v: Box<dyn Any + Send> = Box::new("owned".to_string());
    println!("{:?}", v.downcast::<String>().map(|s| s.len()).ok());

    println!(
        "{} {}",
        *Text::new("ab") == *"ab",
        *Text::new("ab") == *"PATH"
    );
    let mut a = 1u8;
    let s = Place { p: &a };
    println!("{}", at_or_before(&mut a, &s));

    // collected into the vector they come from
    let v: Vec<Loud> = (0..4).map(Loud).collect();
    let v: Vec<Loud> = v
        .into_iter()
        .filter(|l| l.0 != 1)
        .map(|l| Loud(l.0 + 10))
        .collect();
    println!("{:?}", v.iter().map(|l| l.0).collect::<Vec<_>>());
    drop(v);
    println!();
}
