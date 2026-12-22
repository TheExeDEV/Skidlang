# Standard library

`Std.Core` is always available. Other modules are added with `import`.

| Module | Contents |
| --- | --- |
| `Std.Core` | `String`, `List`, `Map`, `Set`, `Option`, `Result`, `Error`, `Shared`, `Weak`, `print`, `read_line`, `get_arguments`, sorting, text functions |
| `Std.Math` | `PI`, trigonometry, logarithms, `Vector2`, `Vector3` |
| `Std.Random` | `Random`, `fill_random` with system randomness |
| `Std.Collections` | `Queue`, `Heap` |
| `Std.Time` | `Stopwatch`, `DateTime`, `sleep` |
| `Std.Threads` | `Thread`, `Mutex`, `Signal`, `Counter`, `run_parallel` |
| `Std.Files` | `File`, `read_text`, `write_text`, directories |
| `Std.Json` | `Json.parse`, `Json.create_object`, `to_string` |
| `Std.Network` | TCP `Socket` |
| `Std.Web` | HTTP `Server`, `Request`, `Response`, `open_window` |
| `Std.Processes` | `Process`, `list_processes`, environment variables |
| `Std.Memory` | `Pages`, `Arena`, `ProcessMemory`, `find_pattern` |
| `Std.Win32` | WinAPI types, constants and functions |
| `Std.Kernel` | types and functions for drivers |

## Files and JSON

```skid
import Std.Files
import Std.Json

fn save(path: str) -> Result<void, Error>
{
	var settings = Json.create_object()
	settings.set("name", Json.from("Skid"))
	return write_text(path, settings.to_string())
}

fn load(path: str) -> Result<String, Error>
{
	let text = read_text(path)?
	let settings = Json.parse(text)?
	return Ok(String.from(settings.get("name").get_text().unwrap_or("nobody")))
}

fn main()
{
	print(save("settings.json").is_ok())
	print(load("settings.json").unwrap())
	delete_file("settings.json")
}
```

## Threads

```skid
import Std.Threads

var total: Counter

fn add_part(index: int)
{
	total.add(index)
}

fn main()
{
	run_parallel(100, add_part)
	let bonus = 5
	run_parallel(10, fn(index) { total.add(bonus) })
	print(total.get())
	let name = String.from("worker")
	{
		let worker = Thread.run(fn() { print("hello from {name}") })
	}

	let names = Shared(Mutex<List<String>>.create(List<String>()))
	{
		let thread = Thread.start(names.share(), fn(own target: Shared<Mutex<List<String>>>)
		{
			target.get().lock().get().add("from a thread")
		})
	}

	print(names.get().lock().get().len)
}
```

A `Thread` waits for its end when it goes out of scope. A `Mutex` is unlocked when the guard goes out of scope.

## Web interface

```skid
import Std.Json
import Std.Web

const PORT: u16 = 8080

fn show_page(request: Request, mut response: Response)
{
	response.send_html("<h1>Hello</h1>")
}

fn say_hello(request: Request, mut response: Response)
{
	var answer = Json.create_object()
	answer.set("name", Json.from(request.get_query("name")))
	response.send_json(answer.to_string())
}

fn main()
{
	var server = Server(PORT)
	server.add_route("GET", "/", show_page)
	server.add_route("GET", "/api/hello", say_hello)
	open_window("http://127.0.0.1:{PORT}/")
	server.listen()
}
```

`embed("Index.html")` puts a file from the source directory into the program, so the result is one `.exe`. The server accepts connections only from the same computer. `open_window` shows the page in an Edge window without browser controls, or in the default browser.
