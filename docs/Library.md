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
| `Std.Modules` | `Module` for DLLs: functions by name, exports, sections, `list_modules` |
| `Std.Handles` | `Handle` that closes itself, `SharedMemory` |
| `Std.Registry` | `RegistryKey`, `remove_registry_key` |
| `Std.Win32` | WinAPI: 6286 functions, 3780 structures, 42001 constants |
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

## WinAPI

`Std.Win32` declares WinAPI under the names from the documentation of Microsoft. Only the declarations that a program uses are compiled, so the size of the module does not slow down a build.

```skid
import Std.Win32

fn main()
{
	var info = SYSTEM_INFO()
	GetSystemInfo(&info)
	print(info.dwNumberOfProcessors > 0)
	var input = INPUT(type_: INPUT_KEYBOARD)
	input.get_ki().wVk = VK_SPACE
	print(input.get_ki().wVk)
	var control = DCB()
	control.set_fParity(1)
	print(control.get_fParity())
}
```

- Text is UTF-16: `w"text"` for a constant, `text.to_wide().data` for a value. Only the functions with `W` at the end are declared.
- Fields such as `cbSize`, which must hold the size of the structure, are already filled in.
- A union member is reached through a pointer: `input.get_ki()`.
- A bit field is read with `get_name()` and changed with `set_name(value)`. The same is true for the few fields that are not aligned.
- A name that is a keyword of SkidLang ends with `_`, as `type_`.

## DLLs and handles

`Module` holds a loaded DLL and releases it at the end of the scope. A handle in `Handle` closes itself in the same way.

```skid
import Std.Handles
import Std.Modules
import Std.Win32

type Tick = extern fn() -> u32

fn main()
{
	let kernel = Module.load("kernel32.dll").unwrap()
	if let get_tick = kernel.get_function<Tick>("GetTickCount")
	{
		print(get_tick() > 0)
	}

	print("{kernel.get_path()} has {kernel.get_exports().len} functions")
	print(*kernel.get_pointer<u16>(0) == IMAGE_DOS_SIGNATURE)
	let event = Handle.from(CreateEventW(null, 1, 0, null))
	SetEvent(event.get_value())
	print(event.wait())
}
```

`Module.load` looks for a plain name next to the program and in the system directory, not in the current directory. `Module.find` returns a DLL that is already loaded, `Module.get_program` the `.exe`, and `Module.get_current` the file that contains the running code. A function from `get_function` must not be called after its `Module` is gone.

## Registry

```skid
import Std.Registry
import Std.Win32

fn main()
{
	let key = RegistryKey.open(HKEY_LOCAL_MACHINE, `SOFTWARE\Microsoft\Windows NT\CurrentVersion`).unwrap()
	print(key.get_text("ProductName").unwrap_or(String.from("unknown")))
}
```

`RegistryKey.create` opens a key for writing and creates it when it is missing.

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
