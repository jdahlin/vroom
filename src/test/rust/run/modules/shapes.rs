// a file module named by #[path]: its own modules are beside it
pub mod circle;
mod square;

pub trait Area { fn area(&self) -> i64; }

pub fn total() -> i64 {
    square::Square { side: 4 }.area() + circle::Circle::unit().area()
}
