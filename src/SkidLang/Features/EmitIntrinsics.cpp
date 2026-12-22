#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <algorithm>
#include <format>

namespace skidlang
{

namespace
{
namespace priv
{
const std::unordered_map<std::string_view, std::string_view> relevant_memory = {{"copy_memory", "memcpy"}, {"move_memory", "memmove"}};

const std::unordered_map<std::string_view, std::string_view> relevant_float_names = {{"sqrt", "sqrt"}, {"floor", "floor"}, {"ceil", "ceil"},
	{"trunc", "trunc"}, {"round", "round"}, {"abs", "fabs"}, {"sin", "sin"}, {"cos", "cos"}, {"exp", "exp"}, {"log", "log"},
	{"pow", "pow"}};

const std::unordered_map<std::string_view, std::string_view> relevant_bit_names = {
	{"count_ones", "ctpop"}, {"leading_zeros", "ctlz"}, {"trailing_zeros", "cttz"}, {"swap_bytes", "bswap"}};

const std::unordered_map<std::string_view, std::string_view> relevant_atomics = {
	{"atomic_add", "add"}, {"atomic_subtract", "sub"}, {"atomic_and", "and"}, {"atomic_or", "or"}, {"atomic_exchange", "xchg"}};
}
}

const std::unordered_map<std::string_view, emitter::intrinsic_handler> emitter::relevant_intrinsics = {{"size_of", &emitter::add_size_of},
	{"align_of", &emitter::add_align_of}, {"type_name", &emitter::add_type_name}, {"needs_drop", &emitter::add_needs_drop},
	{"zeroed", &emitter::add_zeroed}, {"forget", &emitter::add_forget}, {"clone_of", &emitter::add_clone},
	{"read_from", &emitter::add_read}, {"write_to", &emitter::add_write}, {"drop_at", &emitter::add_drop_at},
	{"copy_memory", &emitter::add_memory_operation}, {"move_memory", &emitter::add_memory_operation},
	{"set_memory", &emitter::add_memory_operation}, {"volatile_read", &emitter::add_volatile_read},
	{"volatile_write", &emitter::add_volatile_write}, {"atomic_load", &emitter::add_atomic}, {"atomic_store", &emitter::add_atomic},
	{"atomic_add", &emitter::add_atomic}, {"atomic_subtract", &emitter::add_atomic}, {"atomic_and", &emitter::add_atomic},
	{"atomic_or", &emitter::add_atomic}, {"atomic_exchange", &emitter::add_atomic}, {"atomic_compare_exchange", &emitter::add_atomic},
	{"sqrt", &emitter::add_float_function}, {"floor", &emitter::add_float_function}, {"ceil", &emitter::add_float_function},
	{"trunc", &emitter::add_float_function}, {"round", &emitter::add_float_function}, {"abs", &emitter::add_float_function},
	{"sin", &emitter::add_float_function}, {"cos", &emitter::add_float_function}, {"exp", &emitter::add_float_function},
	{"log", &emitter::add_float_function}, {"pow", &emitter::add_float_function}, {"count_ones", &emitter::add_bit_function},
	{"leading_zeros", &emitter::add_bit_function}, {"trailing_zeros", &emitter::add_bit_function},
	{"swap_bytes", &emitter::add_bit_function}, {"panic", &emitter::add_panic}, {"assert", &emitter::add_assert},
	{"embed", &emitter::add_embed}, {"assembly", &emitter::add_assembly}, {"cycle_counter", &emitter::add_cycle_counter},
	{"breakpoint", &emitter::add_breakpoint}};

bool emitter::check_arguments(const expressioninfo& expression, std::size_t count)
{
	if (expression.items.size() - 1 == count)
	{
		return true;
	}

	add_failure(
		expression.span, std::format("'{}' takes {} arguments, found {}", expression.items[0]->text, count, expression.items.size() - 1));

	return false;
}

valueinfo emitter::add_size_of(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo*)
{
	if (types.size() != 1)
	{
		return add_failure(expression.span, "write it as 'size_of<Type>()'");
	}

	return make_value(get_integer(64, true), std::to_string(get_size(types[0])));
}

valueinfo emitter::add_align_of(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo*)
{
	if (types.size() != 1)
	{
		return add_failure(expression.span, "write it as 'align_of<Type>()'");
	}

	return make_value(get_integer(64, true), std::to_string(get_alignment(types[0])));
}

valueinfo emitter::add_type_name(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo*)
{
	if (types.size() != 1)
	{
		return add_failure(expression.span, "write it as 'type_name<Type>()'");
	}

	return make_value(
		get_simple(enumitem_type::String), std::format("{{ ptr {}, i64 {} }}", add_text(types[0]->name), types[0]->name.size()));
}

valueinfo emitter::add_needs_drop(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo*)
{
	if (types.size() != 1)
	{
		return add_failure(expression.span, "write it as 'needs_drop<Type>()'");
	}

	return make_value(get_simple(enumitem_type::Boolean), is_droppable(types[0]) ? "true" : "false");
}

valueinfo emitter::add_zeroed(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected)
{
	const typeinfo* type = types.size() == 1 ? types[0] : expected;
	if (!type)
	{
		return add_failure(expression.span, "write it as 'zeroed<Type>()'");
	}

	std::string slot = add_slot(type);
	add_zero(slot, get_size(type));
	if (is_memory(type))
	{
		return make_owned(type, slot);
	}

	valueinfo value = load(make_place(type, slot, false));
	value.is_owned = is_droppable(type);

	return value;
}

valueinfo emitter::add_forget(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo*)
{
	if (!check_arguments(expression, 1))
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	take_value(add_expression(*expression.items[1]), expression.items[1]->span);

	return make_void();
}

valueinfo emitter::add_clone(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo*)
{
	if (!check_arguments(expression, 1))
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	valueinfo value = get_borrowed(add_expression(*expression.items[1]));
	if (value.type->kind == enumitem_type::Error)
	{
		return value;
	}

	if (!is_droppable(value.type))
	{
		return load(value);
	}

	std::optional<methodinfo> method = find_method(value.type, "clone");
	if (!method || !method->function->parameters.empty())
	{
		return add_failure(
			expression.span, std::format("'{}' cannot be copied, give it a method 'fn clone() -> {}'", value.type->name, value.type->name));
	}

	return add_simple_method_call(value, *method, {}, expression.span);
}

valueinfo emitter::add_read(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo*)
{
	if (!check_arguments(expression, 1))
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	valueinfo pointer = load(add_expression(*expression.items[1]));
	if (pointer.type->kind == enumitem_type::Error)
	{
		return pointer;
	}

	if (pointer.type->kind != enumitem_type::Pointer)
	{
		return add_failure(expression.span, "'read_from' needs a pointer");
	}

	const typeinfo* type = pointer.type->element;
	std::string slot = add_slot(type);
	valueinfo source = make_place(type, pointer.text, false);
	if (!is_memory(type))
	{
		valueinfo value = load(source);
		value.is_owned = is_droppable(type);

		return value;
	}

	set_value(slot, source);

	return make_owned(type, slot);
}

valueinfo emitter::add_write(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo*)
{
	if (!check_arguments(expression, 2))
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	valueinfo pointer = load(add_expression(*expression.items[1]));
	if (pointer.type->kind == enumitem_type::Error)
	{
		return pointer;
	}

	if (pointer.type->kind != enumitem_type::Pointer)
	{
		return add_failure(expression.span, "'write_to' needs a pointer");
	}

	valueinfo value = take_value(add_coerced(*expression.items[2], pointer.type->element, enumitem_mode::Own), expression.items[2]->span);
	if (value.type->kind == enumitem_type::Error)
	{
		return value;
	}

	set_value(pointer.text, value);

	return make_void();
}

valueinfo emitter::add_drop_at(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo*)
{
	if (!check_arguments(expression, 1))
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	valueinfo pointer = load(add_expression(*expression.items[1]));
	if (pointer.type->kind == enumitem_type::Error)
	{
		return pointer;
	}

	if (pointer.type->kind != enumitem_type::Pointer)
	{
		return add_failure(expression.span, "'drop_at' needs a pointer");
	}

	add_drop(pointer.type->element, pointer.text);

	return make_void();
}

valueinfo emitter::add_memory_operation(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo*)
{
	if (!check_arguments(expression, 3))
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	const typeinfo* address = get_pointer(get_simple(enumitem_type::Void));
	const std::string& name = expression.items[0]->text;
	bool is_fill = !priv::relevant_memory.contains(name);
	valueinfo target = load(add_coerced(*expression.items[1], address, enumitem_mode::Borrow));
	valueinfo source = load(add_coerced(*expression.items[2], is_fill ? get_integer(8, false) : address, enumitem_mode::Borrow));
	valueinfo size = load(add_coerced(*expression.items[3], get_integer(64, true), enumitem_mode::Borrow));
	if (is_fill)
	{
		add_code(std::format("call void @llvm.memset.p0.i64(ptr {}, i8 {}, i64 {}, i1 false)", target.text, source.text, size.text));
	}
	else
	{
		add_code(std::format("call void @llvm.{}.p0.p0.i64(ptr {}, ptr {}, i64 {}, i1 false)", priv::relevant_memory.at(name), target.text,
			source.text, size.text));
	}

	return make_void();
}

valueinfo emitter::add_volatile_read(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo*)
{
	if (!check_arguments(expression, 1))
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	valueinfo pointer = load(add_expression(*expression.items[1]));
	if (pointer.type->kind != enumitem_type::Pointer || !is_numeric(pointer.type->element))
	{
		return add_failure(expression.span, "'volatile_read' needs a pointer to a number");
	}

	const typeinfo* type = pointer.type->element;

	return make_value(
		type, add_value(std::format("load volatile {}, ptr {}, align {}", get_llvm(type), pointer.text, get_alignment(type))));
}

valueinfo emitter::add_volatile_write(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo*)
{
	if (!check_arguments(expression, 2))
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	valueinfo pointer = load(add_expression(*expression.items[1]));
	if (pointer.type->kind != enumitem_type::Pointer || !is_numeric(pointer.type->element))
	{
		return add_failure(expression.span, "'volatile_write' needs a pointer to a number");
	}

	const typeinfo* type = pointer.type->element;
	valueinfo value = load(add_coerced(*expression.items[2], type, enumitem_mode::Own));
	add_code(std::format("store volatile {} {}, ptr {}, align {}", get_llvm(type), value.text, pointer.text, get_alignment(type)));

	return make_void();
}

valueinfo emitter::add_atomic(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo*)
{
	const std::string& name = expression.items[0]->text;
	std::size_t count = name == "atomic_load" ? 1 : name == "atomic_compare_exchange" ? 3 : 2;
	if (!check_arguments(expression, count))
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	valueinfo pointer = load(add_expression(*expression.items[1]));
	if (pointer.type->kind == enumitem_type::Error)
	{
		return pointer;
	}

	const typeinfo* type = pointer.type->kind == enumitem_type::Pointer ? pointer.type->element : nullptr;
	if (!type || (type->kind != enumitem_type::Integer && type->kind != enumitem_type::Pointer))
	{
		return add_failure(expression.span, std::format("'{}' needs a pointer to an integer or to a pointer", name));
	}

	std::string llvm = get_llvm(type);
	std::int64_t alignment = get_alignment(type);
	if (count == 1)
	{
		return make_value(type, add_value(std::format("load atomic {}, ptr {} seq_cst, align {}", llvm, pointer.text, alignment)));
	}

	valueinfo first = load(add_coerced(*expression.items[2], type, enumitem_mode::Own));
	if (name == "atomic_store")
	{
		add_code(std::format("store atomic {} {}, ptr {} seq_cst, align {}", llvm, first.text, pointer.text, alignment));

		return make_void();
	}

	if (name == "atomic_compare_exchange")
	{
		valueinfo second = load(add_coerced(*expression.items[3], type, enumitem_mode::Own));
		std::string pair =
			add_value(std::format("cmpxchg ptr {}, {} {}, {} {} seq_cst seq_cst", pointer.text, llvm, first.text, llvm, second.text));

		return make_value(get_simple(enumitem_type::Boolean), add_value(std::format("extractvalue {{ {}, i1 }} {}, 1", llvm, pair)));
	}

	return make_value(type,
		add_value(std::format("atomicrmw {} ptr {}, {} {} seq_cst", priv::relevant_atomics.at(name), pointer.text, llvm, first.text)));
}

valueinfo emitter::add_float_function(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo* expected)
{
	const std::string& name = expression.items[0]->text;
	std::size_t count = name == "pow" ? 2 : 1;
	if (!check_arguments(expression, count))
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	const typeinfo* hint = is_numeric(expected) ? expected : name == "abs" ? nullptr : get_float(64);
	valueinfo first = load(add_expression(*expression.items[1], hint));
	if (first.type->kind == enumitem_type::Error)
	{
		return first;
	}

	std::string llvm = get_llvm(first.type);
	if (name == "abs" && first.type->kind == enumitem_type::Integer)
	{
		std::string intrinsic = "llvm.abs." + llvm;
		declared[intrinsic] = std::format("declare {} @{}({}, i1)", llvm, intrinsic, llvm);

		return make_value(first.type, add_value(std::format("call {} @{}({} {}, i1 false)", llvm, intrinsic, llvm, first.text)));
	}

	if (first.type->kind != enumitem_type::Float)
	{
		return add_failure(expression.span, std::format("'{}' needs a floating point number, found '{}'", name, first.type->name));
	}

	std::string intrinsic = std::format("llvm.{}.f{}", priv::relevant_float_names.at(name), first.type->bits);
	std::string arguments = std::format("{} {}", llvm, first.text);
	if (count == 2)
	{
		arguments += std::format(", {} {}", llvm, load(add_coerced(*expression.items[2], first.type, enumitem_mode::Own)).text);
	}

	declared[intrinsic] = std::format("declare {} @{}({}{})", llvm, intrinsic, llvm, count == 2 ? ", " + llvm : "");

	return make_value(first.type, add_value(std::format("call {} @{}({})", llvm, intrinsic, arguments)));
}

valueinfo emitter::add_bit_function(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo*)
{
	const std::string& name = expression.items[0]->text;
	if (!check_arguments(expression, 1))
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	valueinfo value = load(add_expression(*expression.items[1]));
	if (value.type->kind == enumitem_type::Error)
	{
		return value;
	}

	bool is_swap = name == "swap_bytes";
	if (value.type->kind != enumitem_type::Integer || (is_swap && value.type->bits == 8))
	{
		return add_failure(expression.span, std::format("'{}' does not work with '{}'", name, value.type->name));
	}

	std::string llvm = get_llvm(value.type);
	bool has_flag = name.ends_with("zeros");
	std::string intrinsic = std::format("llvm.{}.{}", priv::relevant_bit_names.at(name), llvm);
	declared[intrinsic] = std::format("declare {} @{}({}{})", llvm, intrinsic, llvm, has_flag ? ", i1" : "");

	return make_value(
		value.type, add_value(std::format("call {} @{}({} {}{})", llvm, intrinsic, llvm, value.text, has_flag ? ", i1 false" : "")));
}

void emitter::add_panic_call(const std::string& message, const spaninfo& span)
{
	const typeinfo* type = get_simple(enumitem_type::String);
	std::string location = get_location(span);
	add_core_call("panic_at",
		{make_value(type, std::format("{{ ptr {}, i64 {} }}", add_text(message), message.size())),
			make_value(type, std::format("{{ ptr {}, i64 {} }}", add_text(location), location.size()))},
		span);
}

valueinfo emitter::add_panic(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo*)
{
	if (!check_arguments(expression, 1))
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	const typeinfo* type = get_simple(enumitem_type::String);
	valueinfo message = add_coerced(*expression.items[1], type, enumitem_mode::Borrow, true);
	if (message.type->kind == enumitem_type::Error)
	{
		return message;
	}

	std::string location = get_location(expression.span);

	return add_core_call(
		"panic_at", {message, make_value(type, std::format("{{ ptr {}, i64 {} }}", add_text(location), location.size()))}, expression.span);
}

valueinfo emitter::add_assert(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo*)
{
	if (expression.items.size() != 2 && expression.items.size() != 3)
	{
		return add_failure(expression.span, "'assert' takes a condition and an optional message");
	}

	valueinfo condition = load(add_coerced(*expression.items[1], get_simple(enumitem_type::Boolean), enumitem_mode::Borrow, true));
	if (condition.type->kind == enumitem_type::Error)
	{
		return condition;
	}

	std::string passed = make_label("passed");
	std::string failed = make_label("failed");
	add_branch(condition.text, passed, failed);
	add_label(failed);
	flowinfo before = frame.flow;
	add_scope();
	if (expression.items.size() == 3)
	{
		const typeinfo* type = get_simple(enumitem_type::String);
		valueinfo message = add_coerced(*expression.items[2], type, enumitem_mode::Borrow, true);
		std::string location = get_location(expression.span);
		if (message.type->kind != enumitem_type::Error)
		{
			add_core_call("panic_at", {message, make_value(type, std::format("{{ ptr {}, i64 {} }}", add_text(location), location.size()))},
				expression.span);
		}
	}
	else
	{
		add_panic_call("assertion failed", expression.span);
	}

	frame.scopes.pop_back();
	frame.flow = before;
	add_label(passed);

	return make_void();
}

valueinfo emitter::add_embed(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo*)
{
	if (!check_arguments(expression, 1))
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	const expressioninfo& argument = *expression.items[1];
	if (argument.kind != enumitem_expression::String)
	{
		return add_failure(argument.span, "'embed' needs a file name in quotes");
	}

	std::filesystem::path path = std::filesystem::path(output.get_source(expression.span.file).path).parent_path() / argument.text;
	result<std::string> content = files::read_text(path);
	if (!content.state)
	{
		return add_failure(argument.span, content.message);
	}

	return make_value(
		get_simple(enumitem_type::String), std::format("{{ ptr {}, i64 {} }}", add_text(content.value), content.value.size()));
}

valueinfo emitter::add_assembly(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo*)
{
	if (!check_arguments(expression, 1))
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	const expressioninfo& argument = *expression.items[1];
	if (argument.kind != enumitem_expression::String)
	{
		return add_failure(argument.span, "'assembly' needs instructions in quotes");
	}

	add_code(std::format("call void asm sideeffect inteldialect \"{}\", "
						 "\"~{{memory}},~{{rax}},~{{rcx}},~{{rdx}},~{{r8}},~{{r9}},~{{r10}},~{{r11}},~{{flags}}\"()",
		strings::to_escaped(argument.text)));

	return make_void();
}

valueinfo emitter::add_cycle_counter(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo*)
{
	if (!check_arguments(expression, 0))
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	declared["cycle"] = "declare i64 @llvm.readcyclecounter()";

	return make_value(get_integer(64, false), add_value("call i64 @llvm.readcyclecounter()"));
}

valueinfo emitter::add_breakpoint(const expressioninfo& expression, const std::vector<const typeinfo*>&, const typeinfo*)
{
	if (!check_arguments(expression, 0))
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	declared["breakpoint"] = "declare void @llvm.debugtrap()";
	add_code("call void @llvm.debugtrap()");

	return make_void();
}

}
