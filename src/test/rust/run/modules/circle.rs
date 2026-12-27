use super::Area;

pub struct Circle { radius: i64 }
impl Circle {
    pub fn unit() -> Circle { Circle { radius: constants::UNIT } }
    pub fn area(&self) -> i64 { 3 * self.radius * self.radius }
}
impl Area for Circle { fn area(&self) -> i64 { Circle::area(self) } }

mod constants;
