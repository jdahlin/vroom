/* an impl for fewer types whose bound is on `Self`: it is as special as one that
   writes the type out (alloc's `Bytes` of a `BufReader`) */
#![feature(specialization)]
#![allow(incomplete_features)]

trait Read {
    fn read(&self) -> u8;
}
struct Buffered<R: ?Sized>(R);
impl<R: ?Sized + Read> Read for Buffered<R> {
    fn read(&self) -> u8 {
        self.0.read() + 1
    }
}
impl Read for u8 {
    fn read(&self) -> u8 {
        *self
    }
}

trait ReadByte {
    fn byte(&mut self) -> u8;
}
impl<R> ReadByte for R
where
    Self: Read,
{
    default fn byte(&mut self) -> u8 {
        self.read()
    }
}
impl<R> ReadByte for Buffered<R>
where
    Self: Read,
{
    fn byte(&mut self) -> u8 {
        self.read() * 10
    }
}

fn first<R: Read>(mut from: R) -> u8 {
    ReadByte::byte(&mut from)
}

fn main() {
    println!("{} {} {}", first(3u8), first(Buffered(4u8)), first(Buffered(Buffered(5u8))));
}
