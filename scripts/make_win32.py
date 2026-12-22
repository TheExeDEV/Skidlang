import argparse
import collections
import pathlib
import re
import subprocess
import sys
import tempfile

import clang.cindex as cindex

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUTPUT = ROOT / "library" / "Std" / "Win32.skid"
HELPERS = ROOT / "scripts" / "Win32Helpers.skid"
COMPILER = ("clang", "-target", "x86_64-w64-mingw32", "-ferror-limit=0", "-fno-caret-diagnostics", "-w")
DEFINITIONS = ("-DUNICODE", "-D_UNICODE", "-D_WIN32_WINNT=0x0A00", "-DWINVER=0x0A00", "-DNTDDI_VERSION=0x0A000006", "-DINITGUID", "-DCOBJMACROS")
HEADERS = (
	"winsock2.h", "ws2tcpip.h", "mswsock.h", "windows.h", "winternl.h", "tlhelp32.h", "psapi.h", "shellapi.h", "shlobj.h", "shlwapi.h",
	"commctrl.h", "commdlg.h", "winhttp.h", "bcrypt.h", "ncrypt.h", "wincrypt.h", "dbghelp.h", "iphlpapi.h", "icmpapi.h", "setupapi.h",
	"cfgmgr32.h", "dwmapi.h", "uxtheme.h", "powrprof.h", "wtsapi32.h", "userenv.h", "lm.h", "mmsystem.h", "timeapi.h", "xinput.h", "hidsdi.h",
	"winusb.h", "wincred.h", "pdh.h", "sddl.h", "aclapi.h", "winioctl.h", "imm.h", "evntrace.h", "evntprov.h", "winevt.h", "shellscalingapi.h",
	"physicalmonitorenumerationapi.h", "highlevelmonitorconfigurationapi.h", "GL/gl.h", "windowsx.h", "winspool.h", "richedit.h", "winsvc.h",
	"processthreadsapi.h", "synchapi.h", "memoryapi.h", "fileapi.h", "conio.h")
LIBRARIES = (
	"kernel32", "user32", "gdi32", "advapi32", "shell32", "ole32", "oleaut32", "shlwapi", "comctl32", "comdlg32", "ws2_32", "mswsock", "ntdll",
	"psapi", "winhttp", "bcrypt", "ncrypt", "crypt32", "dbghelp", "iphlpapi", "setupapi", "cfgmgr32", "dwmapi", "uxtheme", "powrprof",
	"wtsapi32", "userenv", "netapi32", "winmm", "xinput1_4", "hid", "winusb", "credui", "pdh", "imm32", "wevtapi", "shcore", "dxva2", "opengl32",
	"winspool", "version", "msimg32", "rpcrt4", "secur32", "tdh", "synchronization", "msacm32", "avicap32", "avrt", "mpr", "normaliz", "wintrust")
LIBRARY_FILES = {"winspool": "winspool.drv", "synchronization": "api-ms-win-core-synch-l1-2-0.dll"}
KEYWORDS = {
	"fn", "let", "var", "const", "if", "else", "while", "loop", "for", "in", "return", "break", "continue", "defer", "match", "struct", "class",
	"interface", "enum", "extern", "new", "as", "is", "true", "false", "null", "mut", "static", "virtual", "override", "abstract", "private",
	"protected", "public", "own", "ref", "self", "super", "when", "type", "import", "export", "test", "init", "drop", "step"}
SIZE_FIELDS = {
	"cbSize", "STARTUPINFOW.cb", "PROCESSENTRY32W.dwSize", "MODULEENTRY32W.dwSize", "THREADENTRY32.dwSize", "HEAPLIST32.dwSize",
	"HEAPENTRY32.dwSize", "SECURITY_ATTRIBUTES.nLength", "WINDOWPLACEMENT.length", "OPENFILENAMEW.lStructSize", "MEMORYSTATUSEX.dwLength",
	"OSVERSIONINFOW.dwOSVersionInfoSize", "OSVERSIONINFOEXW.dwOSVersionInfoSize", "DISPLAY_DEVICEW.cb", "CHOOSECOLORW.lStructSize"}
INTEGERS = {
	"BOOL": "u8", "CHAR_S": "u8", "CHAR_U": "u8", "SCHAR": "i8", "UCHAR": "u8", "SHORT": "i16", "USHORT": "u16", "WCHAR": "u16", "INT": "i32",
	"UINT": "u32", "LONG": "i32", "ULONG": "u32", "LONGLONG": "i64", "ULONGLONG": "u64", "FLOAT": "f32", "DOUBLE": "f64"}
SKIPPED_NAMES = {"main", "print", "min", "max", "abs"}
MACRO_PATTERN = re.compile(r"^#define ([A-Za-z][A-Za-z0-9_]*) (.+)$", re.MULTILINE)
ERROR_PATTERN = re.compile(r"Macros\.c:(\d+):\d+: (?:fatal )?error")
NAME_PATTERN = re.compile(r"^[0-9a-f]+ T (\w+)$", re.MULTILINE)
CLASSIFIER = """
#define SKID_KIND(x) _Generic((x), char*: 3, const char*: 3, wchar_t*: 4, const wchar_t*: 4, float: 5, double: 5, default: 1, \\
	void*: 2, HKEY: 2, HWND: 2, HBITMAP: 2, HGDIOBJ_SKID: 2, LPCITEMIDLIST: 2)
"""


class generator:
	def __init__(self, libraries):
		self.libraries = libraries
		self.handles = set()
		self.structs = collections.OrderedDict()
		self.functions = collections.defaultdict(dict)
		self.constants = {}
		self.active = set()
		self.anonymous = {}
		self.opaque = 0

	def get_name(self, name):
		return name + "_" if name in KEYWORDS else name

	def get_type(self, kind, hint=""):
		spelling = kind.spelling.replace("const ", "").strip()
		canonical = kind.get_canonical()
		if canonical.kind.name in INTEGERS:
			return INTEGERS[canonical.kind.name]

		if canonical.kind.name == "ENUM":
			return INTEGERS[canonical.get_declaration().enum_type.get_canonical().kind.name]

		if canonical.kind.name == "VOID":
			return "void"

		if canonical.kind.name == "POINTER":
			return self.get_pointer(kind, canonical, spelling, hint)

		if canonical.kind.name in ("CONSTANTARRAY", "INCOMPLETEARRAY"):
			count = max(canonical.get_array_size(), 1)
			element = self.get_type(kind.get_canonical().get_array_element_type() if kind.kind.name == "ELABORATED" else kind.element_type, hint)

			return element and f"[{count}]{element}"

		if canonical.kind.name == "RECORD":
			return self.add_record(canonical, spelling, hint)

		if canonical.kind.name in ("FUNCTIONPROTO", "FUNCTIONNOPROTO"):
			return self.get_callback(canonical)

		return None

	def get_pointer(self, kind, canonical, spelling, hint):
		target = canonical.get_pointee()
		if target.kind.name == "RECORD":
			declaration = target.get_declaration()
			is_handle = re.fullmatch(r"H[A-Z0-9_]+", spelling) and (declaration.spelling.endswith("__") or not declaration.is_definition())
			if is_handle:
				self.handles.add(spelling)

				return spelling

			if not self.is_known_record(target):
				return "*void"

			return "*" + (self.add_record(target, "", hint) or "void")

		if target.kind.name in ("FUNCTIONPROTO", "FUNCTIONNOPROTO"):
			return self.get_callback(target)

		if re.fullmatch(r"H[A-Z0-9_]+", spelling) and target.kind.name == "VOID":
			self.handles.add(spelling)

			return spelling

		inner = self.get_type(target, hint)

		return f"*{inner or 'void'}"

	def is_known_record(self, target):
		declaration = target.get_declaration()
		if declaration.get_definition() is None:
			return False

		return not any(child.kind.name == "CXX_BASE_SPECIFIER" for child in declaration.get_children())

	def get_callback(self, kind):
		if kind.kind.name == "FUNCTIONNOPROTO":
			return "*void"

		if kind.is_function_variadic():
			return "*void"

		parts = [self.get_type(argument) for argument in kind.argument_types()]
		if None in parts:
			return "*void"

		returns = self.get_type(kind.get_result())

		return f"extern fn({', '.join(parts)})" + ("" if returns == "void" else f" -> {returns}")

	def add_record(self, kind, spelling, hint):
		declaration = kind.get_declaration().get_definition()
		if declaration is None:
			return None

		name = self.get_record_name(declaration, hint)
		if name in self.structs or name in self.active:
			return name

		self.active.add(name)
		self.structs[name] = None
		body = self.make_union(declaration, kind, name) if declaration.kind.name == "UNION_DECL" else self.make_struct(declaration, kind, name)
		self.structs[name] = body or self.make_opaque(kind)
		self.active.discard(name)

		return name

	def get_record_name(self, declaration, hint):
		key = declaration.get_usr() or str(declaration.location)
		if key in self.anonymous:
			return self.anonymous[key]

		name = declaration.type.spelling if declaration.is_anonymous() else declaration.spelling
		name = name.replace("struct ", "").replace("union ", "")
		if not re.fullmatch(r"\w+", name):
			name = hint or f"Unnamed{len(self.anonymous)}"

		name = self.renames.get(name, name).lstrip("_")
		base = name
		index = 2
		while name in self.anonymous.values():
			name = f"{base}_{index}"
			index += 1

		self.anonymous[key] = name

		return name

	def make_opaque(self, kind):
		self.opaque += 1
		alignment = max(kind.get_align(), 1)
		size = max(kind.get_size(), alignment)

		return [f"\tstorage: [{size // alignment}]u{alignment * 8}"] if alignment <= 8 else [f"\tstorage: [{size // 8}]u64"]

	def make_union(self, declaration, kind, name):
		lines = self.make_opaque(kind)
		self.opaque -= 1
		for field in kind.get_fields():
			if field.is_bitfield():
				continue

			inner = self.get_type(field.type, f"{name}_{field.spelling or 'part'}")
			if inner and field.spelling:
				lines += ["", f"\tfn get_{field.spelling}() -> *{inner} => &self.storage as *void as *{inner}"]

		return lines

	def make_struct(self, declaration, kind, name):
		lines = []
		offset = 0
		alignment = 1
		unnamed = 0
		for field in declaration.get_children():
			if field.kind.name in ("STRUCT_DECL", "UNION_DECL") and field.is_anonymous() and not self.has_field_of(declaration, field):
				unnamed += 1
				spelling = f"u{unnamed if unnamed > 1 else ''}"
				inner = self.add_record(field.type, "", f"{name}_{spelling}")
				size, align = field.type.get_size(), field.type.get_align()
			elif field.kind.name == "FIELD_DECL":
				if field.is_bitfield():
					return None

				spelling = self.get_name(field.spelling)
				inner = self.get_type(field.type, f"{name}_{field.spelling}")
				size, align = field.type.get_size(), field.type.get_align()
				expected = kind.get_offset(field.spelling)
				place = (offset + align - 1) // align * align if align > 0 else -1
				if expected >= 0 and expected != place * 8:
					return None
			else:
				continue

			if not inner or size < 0 or align <= 0:
				return None

			if size == 0 or field.type.get_canonical().kind.name == "INCOMPLETEARRAY":
				return None

			offset = (offset + align - 1) // align * align + size
			alignment = max(alignment, align)
			lines.append(f"\t{spelling}: {inner}{self.get_default(name, spelling, inner)}")

		if (offset + alignment - 1) // alignment * alignment != kind.get_size() or not lines:
			return None

		return lines

	def has_field_of(self, declaration, record):
		return any(field.kind.name == "FIELD_DECL" and field.type.get_canonical().get_declaration() == record for field in declaration.get_children())

	def get_default(self, name, field, inner):
		if inner.startswith("extern fn"):
			return " = null"

		if field in SIZE_FIELDS or f"{name}.{field}" in SIZE_FIELDS:
			return f" = size_of<{name}>() as {inner}"

		return ""

	def add_function(self, cursor):
		name = cursor.spelling
		library = self.libraries.get(name)
		is_doubled = name.endswith("A") and name[:-1] + "W" in self.libraries
		if not library or is_doubled or name in SKIPPED_NAMES:
			return

		parameters = []
		used = set()
		for index, argument in enumerate(cursor.get_arguments()):
			inner = self.get_type(argument.type)
			if not inner:
				return

			spelling = self.get_name(argument.spelling.lstrip("_") or f"argument{index + 1}")
			spelling = spelling if spelling not in used else f"{spelling}{index + 1}"
			used.add(spelling)
			parameters.append(f"{spelling}: {'*' + inner[inner.index(']') + 1:] if inner.startswith('[') else inner}")

		if cursor.type.kind.name == "FUNCTIONPROTO" and cursor.type.is_function_variadic():
			parameters.append("...")

		returns = self.get_type(cursor.result_type)
		if not returns:
			return

		self.functions[library][name] = f"\tfn {name}({', '.join(parameters)})" + ("" if returns == "void" else f" -> {returns}")

	def read_unit(self, unit):
		self.renames = {}
		for cursor in unit.cursor.get_children():
			if cursor.kind.name == "TYPEDEF_DECL":
				target = cursor.underlying_typedef_type.get_canonical()
				if target.kind.name == "RECORD" and re.fullmatch(r"[A-Z][A-Z0-9_a-z]*", cursor.spelling):
					self.renames.setdefault(target.get_declaration().spelling, cursor.spelling)

		for cursor in unit.cursor.get_children():
			if cursor.kind.name == "FUNCTION_DECL":
				self.add_function(cursor)
			elif cursor.kind.name == "TYPEDEF_DECL" and cursor.underlying_typedef_type.get_canonical().kind.name == "RECORD":
				record = cursor.underlying_typedef_type.get_canonical()
				is_class = cursor.spelling.startswith("I") and cursor.spelling[1:2].isupper() and cursor.spelling[2:3].islower()
				if self.is_known_record(record) and not is_class and not cursor.spelling.endswith("A"):
					self.add_record(record, cursor.spelling, "")
			elif cursor.kind.name == "ENUM_DECL":
				for constant in cursor.get_children():
					if constant.kind.name == "ENUM_CONSTANT_DECL":
						self.constants[constant.spelling] = str(constant.enum_value)


def run_tool(arguments, is_checked=True):
	process = subprocess.run(arguments, capture_output=True, text=True)
	if is_checked and process.returncode:
		sys.exit(process.stderr)

	return process


def read_libraries(directory):
	output = {}
	for library in reversed(LIBRARIES):
		path = directory / f"lib{library}.a"
		if not path.exists():
			print(f"no import library for {library}", file=sys.stderr)
			continue

		text = run_tool(["x86_64-w64-mingw32-nm", path]).stdout
		for name in NAME_PATTERN.findall(text):
			output[name] = LIBRARY_FILES.get(library, f"{library}.dll")

	return output


def make_includes():
	return "\n".join(f"#include <{header}>" for header in HEADERS) + "\n"


def read_macros(directory, known):
	source = directory / "Macros.c"
	source.write_text(make_includes())
	baseline = set(MACRO_PATTERN.findall(run_tool([*COMPILER, "-dM", "-E", "-x", "c", "/dev/null"]).stdout))
	found = MACRO_PATTERN.findall(run_tool([*COMPILER, *DEFINITIONS, "-dM", "-E", source]).stdout)
	names = sorted({name for name, body in found if (name, body) not in baseline and name not in known and not name.startswith("SKID")})
	header = make_includes() + CLASSIFIER.replace("HGDIOBJ_SKID", "HMENU")
	first = header.count("\n") + 1
	lines = [f"__typeof__({name}) check_{name}; enum {{ size_{name} = sizeof({name}), kind_{name} = SKID_KIND({name}) }};" for name in names]
	for _ in range(6):
		source.write_text(header + "\n".join(lines) + "\n")
		errors = run_tool([*COMPILER, *DEFINITIONS, "-fsyntax-only", source], False).stderr
		broken = {int(line) - first for line in ERROR_PATTERN.findall(errors)}
		if not broken:
			break

		lines = [line for index, line in enumerate(lines) if index not in broken]

	names = [line[line.index("(") + 1:line.index(") check_")] for line in lines]

	return evaluate_macros(source, header, first, names)


def evaluate_macros(source, header, first, names):
	rows = []
	for name in names:
		rows.append(
			f"static const long long value_{name} = __builtin_choose_expr(SKID_KIND({name}) == 1 || SKID_KIND({name}) == 2, (long long)({name}), 0);")

	for _ in range(6):
		source.write_text(header + "\n".join(rows) + "\n")
		errors = run_tool([*COMPILER, *DEFINITIONS, "-fsyntax-only", source], False).stderr
		broken = {int(line) - first for line in ERROR_PATTERN.findall(errors)}
		if not broken:
			break

		rows = [row for index, row in enumerate(rows) if index not in broken]

	names = [row.split("value_", 1)[1].split(" ", 1)[0] for row in rows]
	source.write_text(header + "\n".join(rows) + "\nconst struct { long long value; int kind; } table[] = {\n"
		+ "\n".join(f"{{ value_{name}, SKID_KIND({name}) }}," for name in names) + "\n};\n")
	assembly = run_tool([*COMPILER, *DEFINITIONS, "-O1", "-S", "-o", "-", source]).stdout
	body = assembly[assembly.index("\ntable:"):]
	values = re.findall(r"\.quad\s+(-?\d+)\s+\.long\s+(\d+)", body)

	return {name: (int(value), int(kind)) for name, (value, kind) in zip(names, values, strict=True)}


def make_text(source, macros):
	parts = [HELPERS.read_text("utf-8").split("\n\n", 1)[0]] if False else []
	parts.append("\n".join(f"type {name} = *void" for name in sorted(source.handles)))
	constants = dict(source.constants)
	pointers = {}
	for name, (value, kind) in macros.items():
		if kind == 1:
			constants[name] = str(value)
		elif kind == 2:
			pointers[name] = value

	taken = source.handles | set(source.structs) | {name for names in source.functions.values() for name in names} | KEYWORDS | SKIPPED_NAMES
	parts.append("\n".join(f"const {name} = {value}" for name, value in sorted(constants.items()) if name not in taken))
	parts.append("\n".join(f"const {name}: *void = {value} as *void" for name, value in sorted(pointers.items()) if name not in taken))
	for name, lines in source.structs.items():
		parts.append(f"struct {name}\n{{\n" + "\n".join(lines) + "\n}")

	for library, functions in sorted(source.functions.items()):
		parts.append(f'extern "{library}"\n{{\n' + "\n".join(text for _, text in sorted(functions.items())) + "\n}")

	parts.append(HELPERS.read_text("utf-8").strip())

	return "\n\n".join(part for part in parts if part) + "\n"


def main():
	reader = argparse.ArgumentParser()
	reader.add_argument("--include", type=pathlib.Path, default=pathlib.Path("/usr/share/mingw-w64/include"))
	reader.add_argument("--libraries", type=pathlib.Path, default=pathlib.Path("/usr/x86_64-w64-mingw32/lib"))
	reader.add_argument("--output", type=pathlib.Path, default=OUTPUT)
	arguments = reader.parse_args()
	source = generator(read_libraries(arguments.libraries))
	resources = pathlib.Path(run_tool([*COMPILER, "-print-resource-dir"]).stdout.strip()) / "include"
	flags = [*COMPILER[1:], "-nostdinc", "-isystem", str(resources), "-isystem", str(arguments.include), *DEFINITIONS]
	unit = cindex.Index.create().parse("Headers.c", flags, [("Headers.c", make_includes())])
	for entry in unit.diagnostics:
		if entry.severity >= cindex.Diagnostic.Error:
			print(entry, file=sys.stderr)

	source.read_unit(unit)
	with tempfile.TemporaryDirectory() as directory:
		macros = read_macros(pathlib.Path(directory), source.constants)

	arguments.output.write_text(make_text(source, macros), "utf-8")
	count = sum(len(functions) for functions in source.functions.values())
	print(f"{count} functions, {len(source.structs)} structures ({source.opaque} opaque), {len(source.constants) + len(macros)} constants")


if __name__ == "__main__":
	main()
