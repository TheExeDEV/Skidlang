import argparse
import dataclasses
import json
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUTPUT = ROOT / "library" / "Std" / "Win32.skid"
HELPERS = ROOT / "scripts" / "Win32Helpers.skid"
TARGET = "x86_64-w64-mingw32"
FLAGS = ("-target", TARGET, "-ferror-limit=0", "-fno-caret-diagnostics", "-w", "-nostdinc", "-x", "c")
DEFINITIONS = ("-DUNICODE", "-D_UNICODE", "-D_WIN32_WINNT=0x0A00", "-DWINVER=0x0A00", "-DNTDDI_VERSION=0x0A000006", "-DCOBJMACROS")
HEADERS = (
	"winsock2.h", "ws2tcpip.h", "mswsock.h", "windows.h", "winternl.h", "tlhelp32.h", "psapi.h", "shellapi.h", "shlobj.h", "shlwapi.h",
	"commctrl.h", "commdlg.h", "winhttp.h", "bcrypt.h", "ncrypt.h", "wincrypt.h", "dbghelp.h", "iphlpapi.h", "icmpapi.h", "setupapi.h",
	"cfgmgr32.h", "dwmapi.h", "uxtheme.h", "powrprof.h", "wtsapi32.h", "userenv.h", "lm.h", "mmsystem.h", "timeapi.h", "xinput.h", "hidsdi.h",
	"winusb.h", "wincred.h", "pdh.h", "sddl.h", "aclapi.h", "winioctl.h", "imm.h", "evntrace.h", "evntprov.h", "winevt.h", "shellscalingapi.h",
	"physicalmonitorenumerationapi.h", "highlevelmonitorconfigurationapi.h", "GL/gl.h", "windowsx.h", "winspool.h", "richedit.h", "winsvc.h",
	"processthreadsapi.h", "synchapi.h", "memoryapi.h", "fileapi.h")
LIBRARIES = (
	"kernel32", "user32", "gdi32", "advapi32", "shell32", "ole32", "oleaut32", "shlwapi", "comctl32", "comdlg32", "ws2_32", "mswsock", "ntdll",
	"psapi", "winhttp", "bcrypt", "ncrypt", "crypt32", "dbghelp", "iphlpapi", "setupapi", "cfgmgr32", "dwmapi", "uxtheme", "powrprof",
	"wtsapi32", "userenv", "netapi32", "winmm", "xinput1_4", "hid", "winusb", "credui", "pdh", "imm32", "wevtapi", "shcore", "dxva2", "opengl32",
	"winspool", "version", "msimg32", "rpcrt4", "secur32", "tdh", "synchronization", "msacm32", "avicap32", "avrt", "mpr", "normaliz", "wintrust")
LIBRARY_FILES = {"winspool": "winspool.drv", "synchronization": "api-ms-win-core-synch-l1-2-0.dll"}
SYSTEM_LIBRARY = "ntdll.dll"
KEYWORDS = {
	"fn", "let", "var", "const", "if", "else", "while", "loop", "for", "in", "return", "break", "continue", "defer", "match", "struct", "class",
	"interface", "enum", "extern", "new", "as", "is", "true", "false", "null", "mut", "static", "virtual", "override", "abstract", "private",
	"protected", "public", "own", "ref", "self", "super", "when", "type", "import", "export", "test", "init", "drop", "step", "align"}
SKIPPED_NAMES = {"main", "print", "min", "max", "abs", "NULL", "assert", "Result", "Error", "Option"}
ABSENT_FUNCTIONS = {
	"Wow64Win32ApiEntry", "I_RpcBindingInqConnId", "I_RpcConnectionInqSockBuffSize", "I_RpcConnectionSetSockBuffSize", "I_RpcProxyNewConnection",
	"I_RpcReplyToClientWithStatus", "ILLoadFromStream", "SHAllocShared", "SHFreeShared", "SHLockShared", "SHRunControlPanel", "SHUnlockShared",
	"StrCpyNW"}
SIZE_FIELDS = {"cbSize", "lStructSize"}
SIZE_MEMBERS = {
	"STARTUPINFOW.cb", "PROCESSENTRY32W.dwSize", "MODULEENTRY32W.dwSize", "THREADENTRY32.dwSize", "HEAPLIST32.dwSize", "HEAPENTRY32.dwSize",
	"SECURITY_ATTRIBUTES.nLength", "WINDOWPLACEMENT.length", "MEMORYSTATUSEX.dwLength", "OSVERSIONINFOW.dwOSVersionInfoSize",
	"OSVERSIONINFOEXW.dwOSVersionInfoSize", "DISPLAY_DEVICEW.cb", "INITCOMMONCONTROLSEX.dwSize", "TRACKMOUSEEVENT.cbSize", "DCB.DCBlength"}
INTEGERS = {
	"char": ("u8", 1), "signed char": ("i8", 1), "unsigned char": ("u8", 1), "_Bool": ("u8", 1), "short": ("i16", 2), "unsigned short": ("u16", 2),
	"wchar_t": ("u16", 2), "int": ("i32", 4), "unsigned int": ("u32", 4), "long": ("i32", 4), "unsigned long": ("u32", 4), "long long": ("i64", 8),
	"unsigned long long": ("u64", 8), "float": ("f32", 4), "double": ("f64", 8)}
POINTER_SIZE = 8
LARGEST_ALIGNMENT = 16
ERROR_ROUNDS = 8
INTEGER_CLASSES = {1, 2, 3}
POINTER_CLASS = 5
REAL_CLASS = 8
ANONYMOUS_PATTERN = re.compile(r"(?:struct|union) [\w:<>]*\((?:anonymous|unnamed)[^()]*\)|(?:struct|union) \((?:anonymous|unnamed)[^()]*\)")
ATTRIBUTE_PATTERN = re.compile(r"__attribute__\(\((?:[^()]|\([^()]*\))*\)\)|\b(?:const|volatile|restrict|__restrict|__unaligned)\b")
TOKEN_PATTERN = re.compile(r"\.\.\.|@?\w+|[*()\[\],]")
HANDLE_PATTERN = re.compile(r"H[A-Z0-9_]+$")
MACRO_PATTERN = re.compile(r"^#define ([A-Za-z]\w*) (.+)$", re.MULTILINE)
EXPORT_PATTERN = re.compile(r"^[0-9a-f]+ I __imp_(\w+)$", re.MULTILINE)
INTERFACE_PATTERN = re.compile(r"I[A-Z][a-z]\w*(Vtbl)?$")


@dataclasses.dataclass(frozen=True)
class typeinfo:
	text: str
	size: int = 0
	alignment: int = 1


@dataclasses.dataclass
class memberinfo:
	name: str
	type: typeinfo
	offset: int
	bit: int = -1
	width: int = 0
	is_flexible: bool = False


@dataclasses.dataclass
class layoutinfo:
	size: int
	alignment: int
	regions: list


@dataclasses.dataclass
class recordinfo:
	name: str
	spelling: str
	node: dict
	layout: layoutinfo | None = None
	packing: int = 16


VOID = typeinfo("void")
OPAQUE_POINTER = typeinfo("*void", POINTER_SIZE, POINTER_SIZE)


def run_tool(arguments, is_checked=True):
	process = subprocess.run([str(argument) for argument in arguments], capture_output=True, text=True, encoding="utf-8", errors="replace")

	if is_checked and process.returncode:
		raise SystemExit(process.stderr[-4000:])

	return process


def read_nodes(arguments):
	process = subprocess.Popen([str(argument) for argument in arguments], stdout=subprocess.PIPE, text=True, encoding="utf-8", errors="replace")
	lines = []

	for line in process.stdout:
		if line.startswith("    {"):
			lines = ["{"]
		elif lines and line.startswith("    }"):
			yield json.loads("".join([*lines, "}"]))
			lines = []
		elif lines:
			lines.append(line)

	if process.wait():
		raise SystemExit("clang could not read the headers")


def get_aligned(value, alignment):
	return (value + alignment - 1) // alignment * alignment


class typereader:
	def __init__(self, source, text, anonymous):
		self.source = source
		self.anonymous = anonymous
		self.tokens = TOKEN_PATTERN.findall(ATTRIBUTE_PATTERN.sub(" ", ANONYMOUS_PATTERN.sub(" @anonymous ", text)))
		self.position = 0

	def get_token(self, offset=0):
		return self.tokens[self.position + offset] if self.position + offset < len(self.tokens) else ""

	def is_optional(self, token):
		if self.get_token() != token:
			return False

		self.position += 1

		return True

	def read_type(self):
		words = []

		while re.match(r"@?\w", self.get_token()):
			words.append(self.get_token())
			self.position += 1

		base = self.source.get_base(" ".join(words), self.anonymous)

		return self.read_declarator()(base)

	def read_declarator(self):
		stars = 0

		while self.is_optional("*"):
			stars += 1

		inner = None

		if self.get_token() == "(" and self.get_token(1) in ("*", "("):
			self.position += 1
			inner = self.read_declarator()
			self.position += 1

		suffixes = []

		while self.get_token() in ("[", "("):
			suffixes.append(self.read_array() if self.is_optional("[") else self.read_parameters())

		def apply(base):
			for _ in range(stars):
				base = get_pointer(base)

			for suffix in reversed(suffixes):
				base = suffix(base)

			return inner(base) if inner else base

		return apply

	def read_array(self):
		count = 1

		if self.get_token() != "]":
			count = max(int(self.get_token()), 1)
			self.position += 1

		self.position += 1

		return lambda element: element and typeinfo(f"[{count}]{element.text}", element.size * count, element.alignment)

	def read_parameters(self):
		self.position += 1
		parameters = []
		is_plain = True

		while self.get_token() != ")":
			if self.is_optional("..."):
				is_plain = False
			else:
				parameters.append(get_decayed(self.read_type()))

			self.is_optional(",")

		self.position += 1
		parameters = [] if parameters == [VOID] else parameters

		def apply(returns):
			if not is_plain or not returns or None in parameters:
				return typeinfo("function")

			return typeinfo("function " + get_signature([parameter.text for parameter in parameters], returns))

		return apply


def get_decayed(kind):
	if kind is None:
		return None

	if kind.text.startswith("["):
		return get_pointer(typeinfo(kind.text[kind.text.index("]") + 1:]))

	return get_pointer(kind) if kind.text.startswith("function") else kind


def get_signature(parameters, returns):
	return f"({', '.join(parameters)})" + ("" if returns == VOID else f" -> {returns.text}")


def get_pointer(target):
	if target is None or target.text == "function":
		return OPAQUE_POINTER

	if target.text.startswith("function "):
		return typeinfo("extern fn" + target.text.removeprefix("function "), POINTER_SIZE, POINTER_SIZE)

	return typeinfo("*" + target.text, POINTER_SIZE, POINTER_SIZE)


class generator:
	def __init__(self, libraries):
		self.libraries = libraries
		self.last_record = None
		self.measures = {}
		self.typedefs = {}
		self.tags = {}
		self.records = {}
		self.owned = {}
		self.aliases = {}
		self.functions = {}
		self.constants = []
		self.nodes = []

	def add_node(self, node):
		reader = relevant_nodes.get(node["kind"])

		if reader:
			reader(self, node)

	def add_typedef(self, node):
		text = node["type"]["qualType"]
		name = node["name"]
		self.typedefs[name] = text
		target = re.fullmatch(r"(?:struct |union )?(\w+)", text)
		key = target and (self.tags.get(target[1]) or target[1])
		is_unnamed = bool(ANONYMOUS_PATTERN.fullmatch(text)) or text == f"struct {name}" or text == f"union {name}"

		if is_unnamed and self.last_record is not None and "name" not in self.last_record:
			self.tags.setdefault(name, name)
			self.owned.setdefault(name, self.last_record)
		elif key and text.startswith(("struct ", "union ")) and re.match(r"[A-Z]", name):
			self.tags.setdefault(target[1], name)

	def add_record_node(self, node):
		self.last_record = node

		if node.get("completeDefinition") and "name" in node:
			self.owned[node["name"]] = node

	def add_enum(self, node):
		constants = [child["name"] for child in node.get("inner", []) if child["kind"] == "EnumConstantDecl"]
		self.constants.extend(constants)

	def add_function_node(self, node):
		if node["name"] in self.libraries:
			self.nodes.append(node)

	def get_type(self, text, anonymous=None):
		return typereader(self, text, anonymous).read_type()

	def get_base(self, name, anonymous):
		if name == "@anonymous":
			return self.get_record_type(anonymous)

		if name == "void":
			return VOID

		if name in INTEGERS:
			text, size = INTEGERS[name]

			return typeinfo(text, size, size)

		if name.startswith("enum "):
			return typeinfo("i32", 4, 4)

		if name.startswith(("struct ", "union ")):
			return self.get_record_type(self.add_record(name.split(" ", 1)[1]))

		if name not in self.typedefs:
			return None

		if name in self.aliases:
			return typeinfo(name, POINTER_SIZE, POINTER_SIZE)

		if self.tags.get(name) == name and name in self.owned:
			return self.get_record_type(self.add_record(name))

		text = self.typedefs[name]

		if ANONYMOUS_PATTERN.fullmatch(text):
			return typeinfo("i32", 4, 4) if "enum " in text else None

		if text.startswith("enum "):
			return typeinfo("i32", 4, 4)

		output = self.get_type(text)

		if output and (output.text.startswith("extern fn") or HANDLE_PATTERN.match(name) and is_handle(output.text, self.aliases)):
			self.aliases[name] = output.text.replace("*i32", "*void")

			return typeinfo(name, POINTER_SIZE, POINTER_SIZE)

		return output

	def add_record(self, tag):
		node = self.owned.get(tag)
		name = self.tags.get(tag, tag).lstrip("_")

		if node is None or tag.endswith("__") or INTERFACE_PATTERN.match(name) and is_interface(node):
			return None

		if name not in self.records:
			spelling = tag if "name" not in node else f"{node['tagUsed']} {tag}"

			if spelling not in self.measures:
				return None

			self.records[name] = recordinfo(name, spelling, node)

		return self.records[name]

	def get_record_type(self, record):
		if record is None:
			return VOID

		size, alignment = self.measures.get(record.spelling, (0, 1))

		if record.layout is not None:
			size, alignment = record.layout.size, record.layout.alignment

		return typeinfo(record.name, size, alignment)

	def get_layout(self, record):
		if record.layout is None:
			size, alignment = self.measures[record.spelling]
			layout = self.make_layout(record, record.node, alignment)

			if layout is None:
				layout = layoutinfo(size, alignment, [])

			layout.alignment = max(layout.alignment, alignment)
			layout.size = get_aligned(layout.size, layout.alignment)
			record.layout = layout

		return record.layout

	def make_layout(self, record, node, packing):
		is_union = node["tagUsed"] == "union"
		position = 0
		alignment = 1
		size = 0
		members = []
		unit = None
		anonymous = None

		for child in node.get("inner", []):
			if child["kind"] == "RecordDecl":
				anonymous = child
				continue

			if child["kind"] != "FieldDecl":
				continue

			text = child["type"]["qualType"]
			is_unnamed = bool(ANONYMOUS_PATTERN.search(text))

			if is_unnamed and "name" not in child:
				inner = self.make_layout(record, anonymous, packing)

				if inner is None:
					return None

				start = 0 if is_union else get_aligned(position, min(inner.alignment, packing))
				members += [(anonymous["tagUsed"] == "union" or is_union, move_region(region, start)) for region in inner.regions]
				field_size, field_alignment = inner.size, min(inner.alignment, packing)
				unit = None
			else:
				nested = None

				if is_unnamed:
					nested_name = f"{record.name}_{child['name']}"
					nested = self.records.setdefault(nested_name, recordinfo(nested_name, get_member_type(record.spelling, child["name"], text), anonymous))
					nested.layout = nested.layout or self.make_layout(nested, anonymous, packing)

					if nested.layout is None:
						del self.records[nested_name]

						return None

				kind = self.get_type(text, nested)

				if kind is None or kind.size == 0:
					return None

				field_size, field_alignment = kind.size, min(kind.alignment, packing)

				if child.get("isBitfield"):
					width = int(find_value(child))

					if width == 0:
						unit = None
						continue

					if is_union or unit is None or unit[1] != kind.size or unit[2] + width > kind.size * 8:
						start = 0 if is_union else get_aligned(position, field_alignment)
						unit = [start, kind.size, 0]
						position = start + kind.size

					if "name" in child:
						members.append((is_union, [memberinfo(child["name"], kind, unit[0], unit[2], width)]))

					unit[2] += width
					size = max(size, unit[0] + kind.size)
					alignment = max(alignment, field_alignment)
					continue

				unit = None
				start = 0 if is_union else get_aligned(position, field_alignment)
				is_flexible = text.endswith(("[]", "[0]"))
				members.append((is_union, [memberinfo(child["name"], kind, start, is_flexible=is_flexible)]))
				field_size = 0 if is_flexible else field_size

			position = 0 if is_union else start + field_size
			size = max(size, start + field_size)
			alignment = max(alignment, field_alignment)

		return layoutinfo(get_aligned(size, alignment), alignment, join_regions(members))

	def add_functions(self):
		for node in self.nodes:
			name = node["name"]
			library = self.libraries[name]
			is_doubled = name.endswith("A") and name[:-1] + "W" in self.libraries

			if is_doubled or name in SKIPPED_NAMES | ABSENT_FUNCTIONS or library == SYSTEM_LIBRARY and not name[0].isupper():
				continue

			signature = self.get_type(node["type"]["qualType"].split(" __attribute__")[0].replace(", ...)", ")"))

			if signature is None or not signature.text.startswith("function "):
				continue

			returns = signature.text.removeprefix("function ")
			returns = returns[get_closing(returns) + 1:]
			parameters = []
			used = set()
			types = [self.get_type(child["type"]["qualType"]) for child in node.get("inner", []) if child["kind"] == "ParmVarDecl"]
			types = [get_decayed(kind) for kind in types]
			names = [child.get("name", "") for child in node.get("inner", []) if child["kind"] == "ParmVarDecl"]

			for index, (kind, spelling) in enumerate(zip(types, names, strict=True), 1):
				spelling = spelling.lstrip("_") or f"argument{index}"
				spelling = spelling + "_" if spelling in KEYWORDS else spelling
				spelling = f"{spelling}{index}" if spelling in used else spelling
				used.add(spelling)
				parameters.append(f"{spelling}: {kind.text}")

			if node.get("variadic"):
				parameters.append("...")

			self.functions.setdefault(library, {})[name] = f"\tfn {name}({', '.join(parameters)}){returns}"

	def add_records(self):
		for name, text in list(self.typedefs.items()):
			target = re.fullmatch(r"(?:struct |union )(\w+)", text)
			tag = target[1] if target else name if name in self.owned else None
			is_doubled = name.endswith("A") and name[:-1] + "W" in self.typedefs

			if tag and not is_doubled and not name.startswith("_") and re.match(r"[A-Z]", name):
				self.add_record(tag)

		done = 0

		while done < len(self.records):
			names = list(self.records)[done:]
			done += len(names)

			for name in names:
				if name in self.records:
					self.get_layout(self.records[name])

			done = min(done, len(self.records))


def is_interface(node):
	return any(child.get("name") == "lpVtbl" for child in node.get("inner", [])) or node.get("name", "").endswith("Vtbl")


def is_handle(text, aliases):
	return text in ("*void", "*i32") or HANDLE_PATTERN.match(text) and text in aliases


def get_member_type(owner, field, text):
	return f"__typeof__((({owner}*)0)->{field}{'[0]' * text.count('[')})"


def get_closing(text):
	depth = 0

	for index, letter in enumerate(text):
		depth += (letter == "(") - (letter == ")")

		if depth == 0:
			return index

	return -1


def find_value(node):
	if "value" in node:
		return node["value"]

	return next(value for value in map(find_value, node.get("inner", [])) if value is not None)


def move_region(region, distance):
	return [dataclasses.replace(member, offset=member.offset + distance) for member in region]


def join_regions(members):
	regions = []
	shared = None

	for is_shared, region in members:
		is_bits = region[0].bit >= 0 and regions and regions[-1][0].bit >= 0 and regions[-1][0].offset == region[0].offset

		if is_shared and shared is not None or is_bits:
			regions[-1].extend(region)
		else:
			regions.append(list(region))

		shared = regions[-1] if is_shared else None

	return regions


relevant_nodes = {
	"TypedefDecl": generator.add_typedef,
	"RecordDecl": generator.add_record_node,
	"EnumDecl": generator.add_enum,
	"FunctionDecl": generator.add_function_node,
}


class evaluator:
	def __init__(self, compiler, directory):
		self.source = directory / "Rows.c"
		self.header = directory / "Headers.c"
		self.header.write_text("".join(f"#include <{header}>\n" for header in HEADERS), "utf-8")
		run_tool([*compiler, "-x", "c-header", self.header, "-o", directory / "Headers.pch"])
		self.compiler = [*compiler, "-include-pch", directory / "Headers.pch"]

	def filter_rows(self, rows):
		for _ in range(ERROR_ROUNDS):
			self.source.write_text("\n".join(text for _, text in rows) + "\n", "utf-8")
			errors = run_tool([*self.compiler, "-fsyntax-only", self.source], False).stderr
			broken = {int(line) - 1 for line in re.findall(r"Rows\.c:(\d+):\d+: (?:fatal )?error", errors)}

			if not broken:
				return rows

			rows = [row for index, row in enumerate(rows) if index not in broken]

		raise SystemExit("some rows never compile")

	def get_numbers(self, expressions, kind="long long"):
		rows = [(name, f"const {kind} value_{index} = ({kind})({text});") for index, (name, text) in enumerate(expressions.items())]
		names = [name for name, _ in self.filter_rows(rows)]
		table = ",\n".join(expressions[name] for name in names)
		self.source.write_text(f"const {kind} table[] = {{\n{table}, 0\n}};\n", "utf-8")
		assembly = run_tool([*self.compiler, "-S", "-o", "-", self.source]).stdout
		values = []

		for directive, value in re.findall(r"^\s+\.(quad|zero)\s+(\S+)", assembly[assembly.index("\ntable:"):], re.MULTILINE):
			is_number = re.fullmatch(r"-?\d+", value)
			values += [int(value) if is_number else None] if directive == "quad" else [0] * (int(value) // POINTER_SIZE)

		return {name: value for name, value in zip(names, values[:len(names)], strict=True) if value is not None}

	def get_texts(self, expressions):
		rows = [(name, f"const wchar_t text_{name}[] = {text};") for name, text in expressions.items()]
		rows = self.filter_rows(rows)
		self.source.write_text("\n".join(text for _, text in rows) + "\n", "utf-8")
		assembly = run_tool([*self.compiler, "-S", "-o", "-", self.source]).stdout
		output = {}

		for block in re.split(r"\n(?=text_\w+:)", assembly)[1:]:
			units = []

			for directive, value in re.findall(r"^\s+\.(short|zero)\s+(\d+)", block, re.MULTILINE):
				units += [int(value)] if directive == "short" else [0] * (int(value) // 2)

			output[block[len("text_"):block.index(":")]] = "".join(map(chr, units[:-1]))

		return output

	def is_true(self, checks):
		rows = [(name, f'_Static_assert({text}, "");') for name, text in checks.items()]

		return {name for name, _ in self.filter_rows(rows)}


class writer:
	def __init__(self, source):
		self.source = source

	def is_callback(self, text):
		return text.startswith("extern fn") or self.source.aliases.get(text, "").startswith("extern fn")

	def make_record(self, record):
		layout = record.layout
		fields = []
		methods = []
		position = 0
		natural = 1

		def add_padding(target):
			if target > position:
				fields.append(f"\tpadding{len(fields) + 1}: [{target - position}]u8")

		for region in layout.regions or [[]]:
			member = region[0] if region else None

			if member and member.is_flexible:
				methods.append(make_pointer_method(member))
				continue

			if member and len(region) == 1 and member.bit < 0 and is_aligned(member, layout):
				add_padding(member.offset if member.offset != get_aligned(position, member.type.alignment) else 0)
				fields.append(f"\t{get_safe(member.name)}: {member.type.text}{self.get_default(record.name, member)}")
				position = member.offset + member.type.size
				natural = max(natural, member.type.alignment)
				continue

			start = min((part.offset for part in region), default=0)
			end = max((part.offset + part.type.size for part in region), default=layout.size)
			alignment = min(max((part.type.alignment for part in region), default=layout.alignment), layout.alignment, POINTER_SIZE)

			while start % alignment:
				alignment //= 2

			add_padding(start if start != get_aligned(position, alignment) else 0)
			count = (end - start + alignment - 1) // alignment
			fields.append(f"\tstorage{len(fields) + 1}: [{count}]u{alignment * 8}")
			position = start + count * alignment
			natural = max(natural, alignment)

			for part in region:
				methods.append(make_method(part, layout))

		if get_aligned(position, natural) != layout.size:
			add_padding(layout.size)

		clause = f" align({layout.alignment})" if layout.alignment > natural else ""
		body = "\n\n".join(["\n".join(fields), *dict.fromkeys(method for method in methods if method)])

		return f"struct {record.name}{clause}\n{{\n{body}\n}}"

	def get_default(self, name, member):
		if self.is_callback(member.type.text):
			return " = null"

		is_size = member.name in SIZE_FIELDS and member.offset == 0 or f"{name}.{member.name}" in SIZE_MEMBERS

		return f" = size_of<{name}>() as {member.type.text}" if is_size else ""


def is_aligned(member, layout):
	return member.type.alignment <= layout.alignment and member.offset % member.type.alignment == 0


def get_safe(name):
	return name + "_" if name in KEYWORDS else name


def get_place(member, kind):
	address = f"&self as *u8 + {member.offset}" if member.offset else "&self"

	return f"({address}) as *{kind}" if member.offset else f"{address} as *{kind}"


def make_pointer_method(member):
	kind = member.type.text[member.type.text.index("]") + 1:] if member.is_flexible else member.type.text

	return f"\tfn get_{member.name}() -> *{kind} => {get_place(member, kind)}"


def make_method(member, layout):
	kind = member.type.text

	if member.bit >= 0:
		return make_bit_methods(member) if is_aligned(member, layout) else None

	if is_aligned(member, layout):
		return make_pointer_method(member)

	place = get_place(member, "u8")

	return (f"\tfn get_{member.name}() -> {kind}\n\t{{\n\t\tvar value = zeroed<{kind}>()\n\t\tcopy_memory(&value, {place}, {member.type.size})\n"
		f"\t\treturn value\n\t}}\n\n\tmut fn set_{member.name}(value: {kind})\n\t{{\n\t\tcopy_memory({place}, &value, {member.type.size})\n\t}}")


def make_bit_methods(member):
	kind = f"u{member.type.size * 8}"
	place = get_place(member, kind)
	mask = (1 << member.width) - 1
	rest = (1 << member.type.size * 8) - 1 ^ mask << member.bit

	return (f"\tfn get_{member.name}() -> {kind} => (*({place}) >> {member.bit}) & {mask}\n\n\tmut fn set_{member.name}(value: {kind})\n\t{{\n"
		f"\t\tlet place = {place}\n\t\t*place = (*place & {rest}) | ((value & {mask}) << {member.bit})\n\t}}")


def make_checks(records):
	checks = {}

	for record in records:
		layout = record.layout
		checks[record.name, ""] = f"sizeof({record.spelling}) == {layout.size} && _Alignof({record.spelling}) == {layout.alignment}"

		for member in (member for region in layout.regions for member in region if member.bit < 0):
			checks[record.name, member.name] = f"__builtin_offsetof({record.spelling}, {member.name}) == {member.offset}"

	return checks


def read_libraries(tool, directory):
	output = {}

	for library in reversed(LIBRARIES):
		text = run_tool([tool, directory / f"lib{library}.a"]).stdout
		output.update(dict.fromkeys(EXPORT_PATTERN.findall(text), LIBRARY_FILES.get(library, f"{library}.dll")))

	return output


def read_macros(compiler, header):
	baseline = set(MACRO_PATTERN.findall(run_tool([*compiler, "-dM", "-E", "NUL" if sys.platform == "win32" else "/dev/null"]).stdout))
	found = MACRO_PATTERN.findall(run_tool([*compiler, "-dM", "-E", header]).stdout)

	return sorted(name for name, body in found if (name, body) not in baseline and not re.search(r"[;{}#]", body) and body.count("(") == body.count(")"))


def make_constants(source, reader, names):
	taken = {*source.aliases, *source.records, *KEYWORDS, *SKIPPED_NAMES, *(name for names in source.functions.values() for name in names)}
	names = [name for name in dict.fromkeys(names) if name not in taken]
	classes = reader.get_numbers({name: f"__builtin_classify_type({name})" for name in names})
	texts = reader.get_texts({name: name for name in names if classes.get(name) == POINTER_CLASS})
	integers = [name for name in names if classes.get(name) in INTEGER_CLASSES]
	numbers = reader.get_numbers({name: f"(long long)({name})" for name in names if classes.get(name) in INTEGER_CLASSES | {POINTER_CLASS} and name not in texts})
	unsigned = reader.get_numbers({name: f"sizeof({name}) == 8 && (__typeof__(({name}) + 0))-1 > 0" for name in integers})
	reals = reader.get_numbers({name: f"(long long)(({name}) * 1000000.0)" for name in names if classes.get(name) == REAL_CLASS})
	wide = reader.get_numbers({name: f"sizeof(*({name})) == 2" for name in numbers if classes[name] == POINTER_CLASS})
	lines = []

	for name in names:
		if name in texts and texts[name].isprintable():
			content = texts[name].replace("\\", "\\\\").replace('"', '\\"').replace("{", "{{").replace("}", "}}")
			lines.append(f'const {name} = w"{content}"')
		elif name in numbers and classes[name] == POINTER_CLASS:
			kind = "u16" if wide.get(name) else "void"
			lines.append(f"const {name}: *{kind} = {numbers[name]} as *{kind}")
		elif name in numbers:
			value = numbers[name] + (1 << 64) if numbers[name] < 0 and unsigned.get(name) else numbers[name]
			lines.append(f"const {name} = {value}")
		elif name in reals:
			lines.append(f"const {name} = {reals[name] / 1000000.0}")

	return lines


def make_text(source, constants):
	output = writer(source)
	parts = ["\n".join(f"type {name} = {text}" for name, text in sorted(source.aliases.items())), "\n".join(constants)]
	parts.extend(output.make_record(record) for _, record in sorted(source.records.items()))

	for library, functions in sorted(source.functions.items()):
		parts.append(f'extern "{library}"\n{{\n' + "\n".join(text for _, text in sorted(functions.items())) + "\n}")

	parts.append(HELPERS.read_text("utf-8").strip())

	return "\n\n".join(part for part in parts if part) + "\n"


def get_mingw():
	compiler = shutil.which("gcc") or shutil.which(f"{TARGET}-gcc")

	if not compiler:
		raise SystemExit("MinGW-w64 was not found, pass its directory with --mingw")

	return pathlib.Path(compiler).resolve().parent.parent / TARGET


def main():
	parser = argparse.ArgumentParser(description="Make library/Std/Win32.skid from the MinGW-w64 headers")
	parser.add_argument("--mingw", type=pathlib.Path, help="the directory with include and lib of MinGW-w64")
	parser.add_argument("--clang", default="clang")
	parser.add_argument("--nm", default="nm")
	parser.add_argument("--output", type=pathlib.Path, default=OUTPUT)
	arguments = parser.parse_args()
	mingw = arguments.mingw or get_mingw()
	resources = pathlib.Path(run_tool([arguments.clang, "-print-resource-dir"]).stdout.strip()) / "include"
	compiler = [arguments.clang, *FLAGS, "-isystem", resources, "-isystem", mingw / "include", *DEFINITIONS]
	source = generator(read_libraries(arguments.nm, mingw / "lib"))

	with tempfile.TemporaryDirectory() as name:
		directory = pathlib.Path(name)
		reader = evaluator(compiler, directory)

		for node in read_nodes([*compiler, "-fsyntax-only", "-Xclang", "-ast-dump=json", reader.header]):
			source.add_node(node)

		spellings = {tag if "name" not in node else f"{node['tagUsed']} {tag}" for tag, node in source.owned.items()}
		sizes = reader.get_numbers({spelling: f"sizeof({spelling}) * 256 + _Alignof({spelling})" for spelling in sorted(spellings)})
		source.measures = {spelling: divmod(value, 256) for spelling, value in sizes.items() if value >= 256}
		source.add_records()
		source.add_functions()
		source.add_records()
		checks = make_checks(source.records.values())
		passed = reader.is_true(checks)

		for record_name in sorted({name for name, _ in checks.keys() - passed}):
			record = source.records[record_name]
			size, alignment = source.measures.get(record.spelling, (record.layout.size, record.layout.alignment))
			record.layout = layoutinfo(size, alignment, [])
			print(f"{record_name} is opaque", file=sys.stderr)

		constants = make_constants(source, reader, [*source.constants, *read_macros(compiler, reader.header)])

	arguments.output.write_text(make_text(source, constants), "utf-8", newline="\n")
	count = sum(len(functions) for functions in source.functions.values())
	opaque = sum(not record.layout.regions for record in source.records.values())
	print(f"{count} functions, {len(source.records)} structures ({opaque} opaque), {len(constants)} constants")


if __name__ == "__main__":
	main()
