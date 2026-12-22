# Language guide

Every block on this page is a complete program and is checked by the tests.

## Variables

`let` cannot change, `var` can. Types are usually found by the compiler.

```skid
const LIMIT = 100

fn main()
{
	let name = "Skid"
	var count = 0
	let ratio: f32 = 0.5
	count += LIMIT
	print("{name} {count} {ratio}")
}
```

| Type | Meaning |
| --- | --- |
| `int`, `uint` | 64-bit integers |
| `i8` `i16` `i32` `i64` `u8` `u16` `u32` `u64` | integers of an exact size |
| `f32`, `f64` | floating point numbers |
| `bool` | `true` or `false` |
| `str` | a view of UTF-8 text, owns nothing |
| `String` | text that owns its memory |
| `[N]T` | an array inside the variable |
| `[]T` | a view of several values |
| `List<T>`, `Map<K, V>`, `Set<T>` | collections |
| `T?` | a value or `null` |
| `*T` | a raw pointer |

Numbers grow to a wider type by themselves. A conversion that may lose data is written with `as`.

## Text

Braces insert values, a colon adds a format. Backticks make raw text, `w"..."` makes UTF-16 text for WinAPI.

```skid
fn main()
{
	let value = 255
	print("{value} {value:x} {value:08} {3.14159:.2}")
	print(`C:\raw\path {no insertion}`)
	let words = "one two three".split(" ")
	print(words.join("-"))
}
```

## Conditions and loops

```skid
fn main()
{
	let numbers = [4, 8, 15, 16, 23, 42]
	for number in numbers
	{
		if number % 2 == 1
		{
			continue
		}

		print(number)
	}

	for index, number in numbers
	{
		print("{index}: {number}")
	}

	for i in 0..10 step 5
	{
		print(i)
	}

	for i in 3..=1 step -1
	{
		print(i)
	}

	var rest = 3
	while rest > 0
	{
		rest -= 1
	}

	let size = if numbers.len > 3 { "large" } else { "small" }
	print(size)
}
```

## Functions

A parameter is borrowed: the function can read it, but it cannot change or keep it. `mut` allows changes and is visible at the call. `own` takes the value away from the caller.

```skid
fn add(left: int, right: int = 1) -> int => left + right

fn grow(mut items: List<int>)
{
	items.add(items.len)
}

fn consume(own items: List<int>)
{
	print(items.get_sum())
}

fn main()
{
	print(add(2))
	print(add(left: 2, right: 5))
	var items = List.from([10, 20])
	grow(mut items)
	consume(items)
}
```

After `consume(items)` the variable `items` is gone. Using it again is a compile error.

## Structures

A `struct` is a value. It lives inside its variable, without a heap allocation.

```skid
struct Point
{
	x: f64
	y: f64 = 0.0

	fn get_length() -> f64 => sqrt(self.x * self.x + self.y * self.y)

	mut fn move_by(dx: f64, dy: f64)
	{
		self.x += dx
		self.y += dy
	}

	fn op +(other: Point) -> Point => Point(self.x + other.x, self.y + other.y)
	fn op ==(other: Point) -> bool => self.x == other.x && self.y == other.y
}

fn main()
{
	var point = Point(3.0) + Point(x: 0.0, y: 4.0)
	print(point.get_length())
	point.move_by(1.0, 1.0)
	print(point == Point(4.0, 5.0))
}
```

## Classes

A `class` is an object on the heap with one owner. `drop` runs when the owner disappears.

```skid
abstract class Animal
{
	protected name: String

	init(name: str)
	{
		self.name = String.from(name)
	}

	drop
	{
		print("{self.name} is released")
	}

	abstract fn speak() -> str
	virtual fn describe() -> String => "{self.name} says {self.speak()}"
}

interface Runner
{
	fn get_speed() -> int
}

class Dog : Animal, Runner
{
	init(name: str) : super(name) {}

	override fn speak() -> str => "woof"
	fn get_speed() -> int => 40
}

fn show_speed(runner: Runner)
{
	print("speed {runner.get_speed()}")
}

fn main()
{
	var animals = List<Animal>()
	animals.add(new Dog("Rex"))
	for animal in animals
	{
		print(animal.describe())
		if let dog = animal as? Dog
		{
			show_speed(dog)
		}
	}
}
```

Members are public unless they are marked `private` or `protected`.

## Memory

- A value is released at the end of its scope, in the reverse order of creation.
- Assigning or passing an owning value moves it. The old name stops working.
- `clone()` makes a full copy.
- `defer` runs a statement at the end of the scope.
- `Shared<T>` has several owners, `Weak<T>` observes it without owning.
- `ref Class` points to an object that belongs to someone else.

```skid
fn main()
{
	let first = String.from("text")
	let second = first.clone()
	let third = first
	defer print("last")
	print("{second} {third}")
	let shared = Shared(String.from("shared"))
	let other = shared.share()
	print("{shared.get_count()} {*other.get()}")
}
```

The compiler rejects a value used after a move, a view that outlives its owner, and a list that changes inside a loop over itself. It does not follow raw pointers or views that are hidden inside structures.

A debug build prints `memory leak: N blocks were never released` on exit. A test that leaks is a failed test.

## Optional values

```skid
fn find_even(items: []int) -> int?
{
	for item in items
	{
		if item % 2 == 0
		{
			return item
		}
	}

	return null
}

fn main()
{
	if let even = find_even([1, 3, 6])
	{
		print(even)
	}

	print(find_even([1, 3]).unwrap_or(0))
}
```

## Enumerations and `match`

A variant can carry data. `match` must handle every variant or have `else`.

```skid
enum Shape
{
	Circle(radius: f64)
	Rectangle(width: f64, height: f64)
	Empty

	fn get_area() -> f64
	{
		return match self
		{
			Circle(radius) => 3.14159 * radius * radius
			Rectangle(width, height) => width * height
			Empty => 0.0
		}
	}
}

enum Color : u8
{
	Red = 1
	Green
}

fn main()
{
	print(Shape.Rectangle(2.0, 3.0).get_area())
	print("{Color.Green} {Color.Green as int}")
	match 7
	{
		0 => print("zero")
		1..=9 => print("digit")
		else => print("number")
	}
}
```

## Errors

A function that can fail returns `Result`. `?` passes the error to the caller.

```skid
fn read_age(text: str) -> Result<int, Error>
{
	let value = text.to_int()
	if value.is_none()
	{
		return Err(Error.from("'{text}' is not a number"))
	}

	return Ok(value.unwrap())
}

fn get_next_age(text: str) -> Result<int, Error>
{
	let age = read_age(text)?
	return Ok(age + 1)
}

fn main()
{
	match get_next_age("abc")
	{
		Ok(age) => print(age)
		Err(error) => print(error)
	}
}
```

`panic("reason")` stops the program. Reading outside a list, dividing by zero and unwrapping an empty optional also panic and print the place in the source.

## Generics and lambdas

Generic code is compiled separately for every type, so it costs nothing at run time.

```skid
struct Pair<A, B>
{
	first: A
	second: B
}

fn get_largest<T>(items: []T) -> T
{
	var largest = items[0]
	for item in items
	{
		largest = max(largest, item)
	}

	return largest
}

fn main()
{
	let pair = Pair(1, "one")
	print("{pair.first} {pair.second}")
	print(get_largest([3, 9, 4]))
	let squares = List.from([1, 2, 3]).map(fn(x) => x * x)
	print(squares)
}
```

### Lambdas that use outer variables

A lambda passed as an ordinary argument works with the outer variables themselves and can change them. It needs no memory of its own.

A lambda that is kept, in a variable, a field, a list or as a returned value, holds its own copy. Plain values are copied, owning values such as `String` move into the lambda. The copies are released together with it.

```skid
fn make_counter(step: int) -> fn(int) -> int => fn(value) => value + step

class Button
{
	private action: fn()

	init(own action: fn())
	{
		self.action = action
	}

	fn click()
	{
		self.action()
	}
}

fn main()
{
	var total = 0
	let limit = 2
	List.from([1, 2, 3, 4]).each(fn(x)
	{
		if x > limit
		{
			total += x
		}
	})
	print(total)
	print(make_counter(10)(5))
	let text = String.from("clicked")
	let button = new Button(fn() { print(text) })
	button.click()
}
```

`fn(int) -> int` is a function value of SkidLang. `extern fn(int) -> int` is a plain C function pointer for WinAPI callbacks. A lambda that becomes a C function pointer cannot use local variables. A kept lambda that uses `self` of a class does not own the object, so the object must outlive it.

## Pointers and WinAPI

```skid
extern "user32.dll"
{
	fn GetSystemMetrics(index: i32) -> i32
}

fn main()
{
	var value = 10
	let pointer = &value
	*pointer = 20
	print(value)
	let bytes = pointer as *u8
	print(bytes[0])
	let memory = heap_allocate(64) as *u32
	defer heap_release(memory)
	memory[3] = 7
	print(*(memory + 3))
	print(GetSystemMetrics(0) > 0)
}
```

`Std.Win32` already declares the common functions. Any other DLL is described in the same way with `extern`.

## Modules

`import Tools.Text` reads `src/Tools/Text.skid`. `private` hides a declaration from other modules. A project dependency is another directory with a `Skid.toml`:

```toml
[package]
name = "game"
version = "0.1.0"
type = "exe"

[dependencies]
Engine = "../Engine"

[build]
windowed = true
```

| Key | Values |
| --- | --- |
| `package.type` | `exe`, `dll`, `driver` |
| `build.windowed` | `true` hides the console window |
| `build.bounds_checks` | `false` removes index checks |
| `build.cpu` | the oldest processor to support, `x86-64-v2` by default |
| `build.libraries` | extra `.lib` files |

## Libraries for other languages

`export fn` makes a function visible in a `.dll`. The build also writes a C header and a `.lib` file.

## Conditional code

```skid
when debug
{
	fn log(text: str)
	{
		print("debug: {text}")
	}
}
else
{
	fn log(text: str) {}
}

fn main()
{
	log("started")
}
```

Conditions: `debug`, `release`, `test`, `program`, `library`, `kernel`, `windows`.

## Tests

```skid
fn add(left: int, right: int) -> int => left + right

test "adds numbers"
{
	assert(add(2, 3) == 5)
}

fn main()
{
	print(add(2, 3))
}
```

`skid test` runs every `test` block of the project.
