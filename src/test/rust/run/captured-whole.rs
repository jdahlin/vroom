/* a closure that takes a field of what has a destructor takes the whole: the
   destructor runs when the closure's value goes */
struct Text(&'static str);
impl Text {
    fn say(&self) {
        println!("{}", self.0);
    }
}
struct Loud {
    text: Text,
}
impl Drop for Loud {
    fn drop(&mut self) {
        println!("drop {}", self.text.0);
    }
}

/* the error of `?` is converted to what the function returns, which is not
   known yet */
struct Source;
#[derive(Debug)]
struct Target;
impl From<Source> for Target {
    fn from(_: Source) -> Self {
        println!("converted");
        Target
    }
}
trait Named {
    fn name(&self) -> &'static str;
}
impl Named for Target {
    fn name(&self) -> &'static str {
        "target"
    }
}
fn fails() -> Result<(), Source> {
    Err(Source)
}
fn converted() -> Result<(), impl Named> {
    fails()?;
    Err(Target)
}

enum Never {}
fn number(of: Never) -> isize {
    of as isize
}

fn main() {
    let loud = Loud { text: Text("a") };
    let closure = move || loud.text.say();
    closure();
    println!("called");
    drop(closure);
    println!("gone");
    if let Err(e) = converted() {
        println!("{}", e.name());
    }
    let _: fn(Never) -> isize = number;
}
