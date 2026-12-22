# Drivers

`skid new MyDriver --driver` creates a kernel driver project. `skid build` produces a `.sys` file. The Windows Driver Kit is not needed.

The entry point is `driver_main`. `Std.Kernel` declares the common kernel types and functions.

See [EchoDriver](../examples/EchoDriver) for a device that answers requests and [EchoClient](../examples/EchoClient) for the program that calls it.

## Load a driver

Use a virtual machine. A mistake in a driver stops the whole system.

Windows loads only signed drivers. For development, turn on test signing in the virtual machine and sign the file with your own test certificate:

```text
bcdedit /set testsigning on
signtool sign /fd SHA256 /a /s My /n "MyTestCertificate" MyDriver.sys
sc create MyDriver type= kernel binPath= C:\full\path\MyDriver.sys
sc start MyDriver
sc stop MyDriver
sc delete MyDriver
```

`signtool` is a part of the Windows SDK. A driver for other people needs a signature from Microsoft.

## Differences from programs

- `String`, `List`, `Map` and classes work. Their memory comes from the non-paged pool.
- `heap_allocate` uses `ExAllocatePool2` and needs Windows 10 version 2004 or newer.
- `debug_print` writes to the kernel debugger and to DebugView.
- `panic` stops the system with a blue screen.
- Functions from user libraries such as `kernel32.dll` are a compile error.
- Leaks are not reported yet.
