#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <algorithm>
#include <format>
#include <utility>

namespace skidlang
{

namespace
{
namespace priv
{
struct instructioninfo
{
	std::string_view signed_name;
	std::string_view unsigned_name;
	std::string_view float_name;
};

const std::unordered_map<std::string_view, instructioninfo> relevant_instructions = {{"+", {"add", "add", "fadd"}},
	{"-", {"sub", "sub", "fsub"}}, {"*", {"mul", "mul", "fmul"}}, {"/", {"sdiv", "udiv", "fdiv"}}, {"%", {"srem", "urem", "frem"}},
	{"&", {"and", "and", ""}}, {"|", {"or", "or", ""}}, {"^", {"xor", "xor", ""}}, {"<<", {"shl", "shl", ""}}, {">>", {"ashr", "lshr", ""}},
	{"==", {"icmp eq", "icmp eq", "fcmp oeq"}}, {"!=", {"icmp ne", "icmp ne", "fcmp une"}}, {"<", {"icmp slt", "icmp ult", "fcmp olt"}},
	{">", {"icmp sgt", "icmp ugt", "fcmp ogt"}}, {"<=", {"icmp sle", "icmp ule", "fcmp ole"}},
	{">=", {"icmp sge", "icmp uge", "fcmp oge"}}};

struct mirrorinfo
{
	std::string_view operation;
	bool is_swapped = false;
	bool is_negated = false;
};

const std::unordered_map<std::string_view, mirrorinfo> relevant_mirrors = {
	{"!=", {"==", false, true}}, {">", {"<", true, false}}, {"<=", {"<", true, true}}, {">=", {"<", false, true}}};

const std::set<std::string_view> relevant_comparisons = {"==", "!=", "<", ">", "<=", ">="};
const std::set<std::string_view> relevant_flags = {"&", "|", "^", "==", "!=", "<", ">", "<=", ">="};
}
}

valueinfo emitter::add_unary(const expressioninfo& expression, const typeinfo* expected)
{
	if (expression.text == "!")
	{
		valueinfo value = load(add_coerced(*expression.items[0], get_simple(enumitem_type::Boolean), enumitem_mode::Borrow, true));
		if (value.type->kind == enumitem_type::Error)
		{
			return value;
		}

		return make_value(value.type, add_value("xor i1 " + value.text + ", true"));
	}

	valueinfo value = add_expression(*expression.items[0], expected);
	if (value.type->kind == enumitem_type::Error)
	{
		return value;
	}

	std::optional<methodinfo> method = value.type->declaration ? find_method(value.type, "op " + expression.text) : std::nullopt;
	if (method && method->function->parameters.empty())
	{
		return add_simple_method_call(value, *method, {}, expression.span);
	}

	value = load(value);
	std::string llvm = get_llvm(value.type);
	bool is_integer = value.type->kind == enumitem_type::Integer;
	if (expression.text == "-" && value.type->kind == enumitem_type::Float)
	{
		return make_value(value.type, add_value(std::format("fneg {} {}", llvm, value.text)));
	}

	if (expression.text == "-" && is_integer)
	{
		return make_value(value.type, add_value(std::format("sub {} 0, {}", llvm, value.text)));
	}

	if (expression.text == "~" && is_integer)
	{
		return make_value(value.type, add_value(std::format("xor {} {}, -1", llvm, value.text)));
	}

	return add_failure(expression.span, std::format("operator '{}' does not work with '{}'", expression.text, value.type->name));
}

valueinfo emitter::add_binary(const expressioninfo& expression, const typeinfo* expected)
{
	bool is_comparison = priv::relevant_comparisons.contains(expression.text);
	const typeinfo* hint = is_comparison ? nullptr : expected;
	constantinfo left_constant = get_constant(*expression.items[0], frame.environment);
	constantinfo right_constant = get_constant(*expression.items[1], frame.environment);
	valueinfo left;
	valueinfo right;
	if (left_constant.is_valid && !left_constant.type && !right_constant.is_valid)
	{
		right = add_expression(*expression.items[1], hint);
		left = add_constant(left_constant, is_numeric(right.type) ? right.type : nullptr, expression.items[0]->span);
	}
	else
	{
		left = get_borrowed(add_expression(*expression.items[0], hint));
		right = add_expression(*expression.items[1], left.type);
	}

	return add_operation(expression.text, left, right, expression.span);
}

valueinfo emitter::add_operation(const std::string& operation, valueinfo left, valueinfo right, const spaninfo& span)
{
	if (left.type->kind == enumitem_type::Error)
	{
		return left;
	}

	if (right.type->kind == enumitem_type::Error)
	{
		return right;
	}

	std::optional<valueinfo> handled = add_overloaded(operation, left, right, span);
	if (!handled)
	{
		handled = add_pointer_operation(operation, left, right, span);
	}

	if (handled)
	{
		return *handled;
	}

	const typeinfo* first = left.type;
	const typeinfo* second = right.type;
	bool is_shift = operation == "<<" || operation == ">>";
	if (is_numeric(first) && is_numeric(second) && first != second)
	{
		if (std::optional<valueinfo> widened = coerce_scalar(right, first))
		{
			right = *widened;
		}
		else if (std::optional<valueinfo> raised = is_shift ? std::nullopt : coerce_scalar(left, second))
		{
			left = *raised;
		}
		else if (is_shift && first->kind == enumitem_type::Integer && second->kind == enumitem_type::Integer)
		{
			std::string_view cast = second->bits > first->bits ? "trunc" : second->bits < first->bits ? "zext" : "bitcast";
			right = make_value(first, add_value(std::format("{} {} {} to {}", cast, get_llvm(second), load(right).text, get_llvm(first))));
		}
	}

	bool is_enum = left.type->kind == enumitem_type::Enum && !is_memory(left.type) && priv::relevant_flags.contains(operation);
	bool is_boolean = left.type->kind == enumitem_type::Boolean &&
					  (operation == "==" || operation == "!=" || operation == "&" || operation == "|" || operation == "^");
	if (left.type != right.type || (!is_numeric(left.type) && !is_enum && !is_boolean))
	{
		std::string advice = is_numeric(first) && is_numeric(second) ? ", convert one side with 'as'" : "";

		return add_failure(
			span, std::format("operator '{}' does not work with '{}' and '{}'{}", operation, first->name, second->name, advice));
	}

	left = load(left);
	right = load(right);
	if (priv::relevant_comparisons.contains(operation))
	{
		return add_comparison(operation, left, right, span);
	}

	bool is_division = operation == "/" || operation == "%";
	if (is_division && left.type->kind == enumitem_type::Integer)
	{
		return add_division(operation, left, right, span);
	}

	const priv::instructioninfo& instruction = priv::relevant_instructions.at(operation);
	std::string_view name = instruction.signed_name;
	if (left.type->kind == enumitem_type::Float)
	{
		name = instruction.float_name;
	}
	else if (!left.type->is_signed)
	{
		name = instruction.unsigned_name;
	}

	if (name.empty())
	{
		return add_failure(span, std::format("operator '{}' does not work with '{}'", operation, left.type->name));
	}

	std::string llvm = get_llvm(left.type);
	std::string amount = right.text;
	if (is_shift)
	{
		amount = add_value(std::format("and {} {}, {}", llvm, right.text, left.type->bits - 1));
	}

	return make_value(left.type, add_value(std::format("{} {} {}, {}", name, llvm, left.text, amount)));
}

valueinfo emitter::add_comparison(const std::string& operation, const valueinfo& left, const valueinfo& right, const spaninfo&)
{
	const priv::instructioninfo& instruction = priv::relevant_instructions.at(operation);
	bool is_signed = left.type->is_signed;
	if (left.type->kind == enumitem_type::Enum)
	{
		is_signed = get_layout(left.type, {}).underlying->is_signed;
	}

	std::string_view name = is_signed ? instruction.signed_name : instruction.unsigned_name;
	if (left.type->kind == enumitem_type::Float)
	{
		name = instruction.float_name;
	}

	return make_value(
		get_simple(enumitem_type::Boolean), add_value(std::format("{} {} {}, {}", name, get_llvm(left.type), left.text, right.text)));
}

valueinfo emitter::add_division(const std::string& operation, const valueinfo& left, const valueinfo& right, const spaninfo& span)
{
	std::string llvm = get_llvm(left.type);
	const priv::instructioninfo& instruction = priv::relevant_instructions.at(operation);
	std::string_view name = left.type->is_signed ? instruction.signed_name : instruction.unsigned_name;
	bool is_constant = right.text[0] != '%';
	if (is_constant && right.text == "0")
	{
		return add_failure(span, "division by zero");
	}

	if (is_constant && right.text != "-1")
	{
		return make_value(left.type, add_value(std::format("{} {} {}, {}", name, llvm, left.text, right.text)));
	}

	std::string failed = make_label("zero");
	std::string passed = make_label("divide");
	add_branch(add_value(std::format("icmp eq {} {}, 0", llvm, right.text)), failed, passed);
	add_label(failed);
	bool is_reachable = frame.flow.is_reachable;
	add_panic_call("division by zero", span);
	frame.flow.is_reachable = is_reachable;
	add_label(passed);
	if (!left.type->is_signed)
	{
		return make_value(left.type, add_value(std::format("{} {} {}, {}", name, llvm, left.text, right.text)));
	}

	std::string is_inverted = add_value(std::format("icmp eq {} {}, -1", llvm, right.text));
	std::string divisor = add_value(std::format("select i1 {}, {} 1, {} {}", is_inverted, llvm, llvm, right.text));
	std::string quotient = add_value(std::format("{} {} {}, {}", name, llvm, left.text, divisor));
	std::string inverted = operation == "/" ? add_value(std::format("sub {} 0, {}", llvm, left.text)) : "0";

	return make_value(left.type, add_value(std::format("select i1 {}, {} {}, {} {}", is_inverted, llvm, inverted, llvm, quotient)));
}

std::optional<valueinfo> emitter::add_overloaded(
	const std::string& operation, const valueinfo& left, const valueinfo& right, const spaninfo& span)
{
	const typeinfo* source = left.type->kind == enumitem_type::Reference ? left.type->element : left.type;
	const typeinfo* text = get_simple(enumitem_type::String);
	std::optional<methodinfo> method = source->declaration ? find_method(source, "op " + operation) : std::nullopt;
	if (method && method->function->parameters.size() == 1)
	{
		return add_simple_method_call(left, *method, {right}, span);
	}

	const std::unordered_map<std::string_view, priv::mirrorinfo>::const_iterator mirror = priv::relevant_mirrors.find(operation);
	if (mirror != priv::relevant_mirrors.end() && source->declaration && find_method(source, "op " + std::string(mirror->second.operation)))
	{
		valueinfo result = mirror->second.is_swapped ? add_operation(std::string(mirror->second.operation), right, left, span)
													 : add_operation(std::string(mirror->second.operation), left, right, span);
		if (result.type->kind == enumitem_type::Error || !mirror->second.is_negated)
		{
			return result;
		}

		return make_value(result.type, add_value("xor i1 " + load(result).text + ", true"));
	}

	std::optional<valueinfo> first = left.type == text ? std::optional(left) : coerce_view(left, text, span, true);
	if (!first)
	{
		return std::nullopt;
	}

	std::optional<valueinfo> second = right.type == text ? std::optional(right) : coerce_view(right, text, span, true);
	if (!second)
	{
		return std::nullopt;
	}

	if (operation == "+")
	{
		return add_core_call("join_text", {*first, *second}, span);
	}

	if (operation == "==" || operation == "!=")
	{
		valueinfo result = add_core_call("is_same_text", {*first, *second}, span);

		return operation == "==" ? result : make_value(result.type, add_value("xor i1 " + result.text + ", true"));
	}

	if (!priv::relevant_comparisons.contains(operation))
	{
		return std::nullopt;
	}

	valueinfo order = add_core_call("compare_text", {*first, *second}, span);

	return add_comparison(operation, order, make_value(order.type, "0"), span);
}

std::optional<valueinfo> emitter::add_pointer_operation(
	const std::string& operation, const valueinfo& left, const valueinfo& right, const spaninfo& span)
{
	const std::set<enumitem_type> relevant_kinds = {
		enumitem_type::Pointer, enumitem_type::Null, enumitem_type::Function, enumitem_type::Reference, enumitem_type::Class};
	bool is_equality = operation == "==" || operation == "!=";
	const valueinfo& option = left.type->kind == enumitem_type::Null ? right : left;
	const valueinfo& other = left.type->kind == enumitem_type::Null ? left : right;
	if (is_equality && is_core(option.type, "Option") && other.type->kind == enumitem_type::Null)
	{
		valueinfo place = get_borrowed(option);
		std::string tag = add_value(std::format("load i32, ptr {}", place.text));

		return make_value(
			get_simple(enumitem_type::Boolean), add_value(std::format("icmp {} i32 {}, 0", operation == "==" ? "eq" : "ne", tag)));
	}

	if (left.type->kind == enumitem_type::Pointer && right.type->kind == enumitem_type::Integer && (operation == "+" || operation == "-"))
	{
		valueinfo offset = load(right);
		std::string index = offset.text;
		if (right.type->bits < 64)
		{
			index = add_value(std::format("{} {} {} to i64", right.type->is_signed ? "sext" : "zext", get_llvm(right.type), index));
		}

		if (operation == "-")
		{
			index = add_value("sub i64 0, " + index);
		}

		std::string address =
			add_value(std::format("getelementptr [{} x i8], ptr {}, i64 {}", get_size(left.type->element), load(left).text, index));

		return make_value(left.type, address);
	}

	if (!relevant_kinds.contains(left.type->kind) || !relevant_kinds.contains(right.type->kind))
	{
		return std::nullopt;
	}

	std::string first = load(get_borrowed(left)).text;
	std::string second = load(get_borrowed(right)).text;
	if (operation == "-" && left.type == right.type && left.type->kind == enumitem_type::Pointer)
	{
		std::string distance = add_value(
			std::format("sub i64 {}, {}", add_value("ptrtoint ptr " + first + " to i64"), add_value("ptrtoint ptr " + second + " to i64")));

		return make_value(get_integer(64, true), add_value(std::format("sdiv exact i64 {}, {}", distance, get_size(left.type->element))));
	}

	if (!priv::relevant_comparisons.contains(operation))
	{
		return std::nullopt;
	}

	bool is_void = left.type->kind == enumitem_type::Pointer && right.type->kind == enumitem_type::Pointer &&
				   (left.type->element->kind == enumitem_type::Void || right.type->element->kind == enumitem_type::Void);
	bool is_null = left.type->kind == enumitem_type::Null || right.type->kind == enumitem_type::Null;
	bool is_object = left.type->kind != enumitem_type::Pointer && right.type->kind != enumitem_type::Pointer;
	if (left.type != right.type && !is_void && !is_null && !is_object)
	{
		return add_failure(span, std::format("cannot compare '{}' and '{}'", left.type->name, right.type->name));
	}

	std::string_view name = priv::relevant_instructions.at(operation).unsigned_name;

	return make_value(get_simple(enumitem_type::Boolean), add_value(std::format("{} ptr {}, {}", name, first, second)));
}

valueinfo emitter::add_logical(const expressioninfo& expression, const typeinfo*)
{
	const typeinfo* type = get_simple(enumitem_type::Boolean);
	std::string slot = add_slot(type);
	valueinfo left = load(add_coerced(*expression.items[0], type, enumitem_mode::Borrow, true));
	if (left.type->kind == enumitem_type::Error)
	{
		return left;
	}

	set_value(slot, left);
	std::string more = make_label("more");
	std::string end = make_label("end");
	add_branch(left.text, expression.text == "&&" ? more : end, expression.text == "&&" ? end : more);
	add_label(more);
	flowinfo before = frame.flow;
	add_scope();
	valueinfo right = load(add_coerced(*expression.items[1], type, enumitem_mode::Borrow, true));
	if (right.type->kind != enumitem_type::Never)
	{
		set_value(slot, right);
	}

	rem_scope();
	add_jump(end);
	set_merged(before);
	add_label(end);
	if (right.type->kind == enumitem_type::Error)
	{
		return right;
	}

	return load(make_place(type, slot, false));
}

valueinfo emitter::add_cast(const expressioninfo& expression, const typeinfo*)
{
	const typeinfo* type = get_type(*expression.types[0], frame.environment);
	valueinfo value = add_expression(*expression.items[0], is_numeric(type) ? nullptr : type);
	if (type->kind == enumitem_type::Error)
	{
		return make_value(type, "poison");
	}

	if (value.type->kind == enumitem_type::Error || value.type == type)
	{
		return value;
	}

	const typeinfo* source = value.type;
	enumitem_type from = source->kind;
	if (from == enumitem_type::Enum && !is_memory(source))
	{
		source = get_layout(source, expression.span).underlying;
	}

	const typeinfo* target = type->kind == enumitem_type::Enum && !is_memory(type) ? get_layout(type, expression.span).underlying : type;
	const std::set<enumitem_type> relevant_addresses = {
		enumitem_type::Pointer, enumitem_type::Function, enumitem_type::Reference, enumitem_type::Null};
	bool is_source_address = relevant_addresses.contains(from) || from == enumitem_type::Class;
	bool is_target_address = relevant_addresses.contains(type->kind);
	if (from == enumitem_type::Array && type->kind == enumitem_type::Pointer && source->element == type->element)
	{
		return make_value(type, get_place(value).text);
	}

	const typeinfo* bytes = get_slice(get_integer(8, false));
	bool is_text_cast = (from == enumitem_type::String && type == bytes) || (source == bytes && type->kind == enumitem_type::String);
	if (is_text_cast)
	{
		return make_value(type, load(value).text);
	}

	if (is_source_address)
	{
		value = get_borrowed(value);
	}

	std::string text = load(value).text;
	std::string first = get_llvm(source);
	std::string second = get_llvm(target);
	if (is_source_address && is_target_address)
	{
		return make_value(type, text);
	}

	if (is_source_address && target->kind == enumitem_type::Integer)
	{
		return make_value(type, add_value(std::format("ptrtoint ptr {} to {}", text, second)));
	}

	if (source->kind == enumitem_type::Integer && is_target_address)
	{
		if (source->bits < 64)
		{
			text = add_value(std::format("{} {} {} to i64", source->is_signed ? "sext" : "zext", first, text));
		}

		return make_value(type, add_value(std::format("inttoptr i64 {} to ptr", text)));
	}

	if (source->kind == enumitem_type::Boolean && target->kind == enumitem_type::Integer)
	{
		return make_value(type, add_value(std::format("zext i1 {} to {}", text, second)));
	}

	if (source->kind == enumitem_type::Integer && target->kind == enumitem_type::Integer)
	{
		if (source->bits == target->bits)
		{
			return make_value(type, text);
		}

		std::string_view operation = source->bits > target->bits ? "trunc" : source->is_signed ? "sext" : "zext";

		return make_value(type, add_value(std::format("{} {} {} to {}", operation, first, text, second)));
	}

	if (source->kind == enumitem_type::Integer && target->kind == enumitem_type::Float)
	{
		return make_value(type, add_value(std::format("{} {} {} to {}", source->is_signed ? "sitofp" : "uitofp", first, text, second)));
	}

	if (source->kind == enumitem_type::Float && target->kind == enumitem_type::Integer)
	{
		std::string name = std::format("llvm.fpto{}i.sat.{}.f{}", target->is_signed ? "s" : "u", second, source->bits);
		declared[name] = std::format("declare {} @{}({})", second, name, first);

		return make_value(type, add_value(std::format("call {} @{}({} {})", second, name, first, text)));
	}

	if (source->kind == enumitem_type::Float && target->kind == enumitem_type::Float)
	{
		return make_value(
			type, add_value(std::format("{} {} {} to {}", source->bits > target->bits ? "fptrunc" : "fpext", first, text, second)));
	}

	return coerce(value, type, expression.span, enumitem_mode::Borrow);
}

std::string emitter::add_class_check(const valueinfo& object, const typeinfo* target)
{
	std::string text = load(get_borrowed(object)).text;
	if (object.type->kind == enumitem_type::Interface)
	{
		text = add_value(std::format("extractvalue {{ ptr, ptr }} {}, 0", text));
	}

	declared["is_class"] = "define internal i1 @is_class(ptr %table, ptr %target) #0 {\nentry:\n\tbr label %test\ntest:\n"
						   "\t%current = phi ptr [ %table, %entry ], [ %parent, %next ]\n\t%same = icmp eq ptr %current, %target\n"
						   "\tbr i1 %same, label %done, label %more\nmore:\n\t%empty = icmp eq ptr %current, null\n"
						   "\tbr i1 %empty, label %done, label %next\nnext:\n\t%parent = load ptr, ptr %current\n\tbr label %test\n"
						   "done:\n\tret i1 %same\n}";
	std::string table = add_value("load ptr, ptr " + text);

	return add_value(std::format("call i1 @is_class(ptr {}, ptr {})", table, add_table(target)));
}

valueinfo emitter::add_type_test(const expressioninfo& expression, const typeinfo*)
{
	const typeinfo* type = get_type(*expression.types[0], frame.environment);
	valueinfo value = add_expression(*expression.items[0]);
	if (type->kind == enumitem_type::Error)
	{
		return make_value(type, "poison");
	}

	if (value.type->kind == enumitem_type::Error)
	{
		return value;
	}

	bool is_object = value.type->kind == enumitem_type::Class || value.type->kind == enumitem_type::Reference ||
					 value.type->kind == enumitem_type::Interface;
	if (!is_object || type->kind != enumitem_type::Class)
	{
		return add_failure(expression.span, "'is' compares an object with a class");
	}

	return make_value(get_simple(enumitem_type::Boolean), add_class_check(value, type));
}

valueinfo emitter::add_checked_cast(const expressioninfo& expression, const typeinfo*)
{
	const typeinfo* type = get_type(*expression.types[0], frame.environment);
	valueinfo value = get_borrowed(add_expression(*expression.items[0]));
	if (type->kind == enumitem_type::Error)
	{
		return make_value(type, "poison");
	}

	if (value.type->kind == enumitem_type::Error)
	{
		return value;
	}

	bool is_object = value.type->kind == enumitem_type::Class || value.type->kind == enumitem_type::Reference ||
					 value.type->kind == enumitem_type::Interface;
	if (!is_object || type->kind != enumitem_type::Class)
	{
		return add_failure(expression.span, "'as?' turns an object into a class");
	}

	value = load(value);
	const typeinfo* option = get_option(get_reference(type));
	std::string found = add_class_check(value, type);
	std::string object = value.text;
	if (value.type->kind == enumitem_type::Interface)
	{
		object = add_value(std::format("extractvalue {{ ptr, ptr }} {}, 0", object));
	}

	std::string slot = add_slot(option);
	add_code(std::format("store i32 {}, ptr {}", add_value("zext i1 " + found + " to i32"), slot));
	add_code(std::format("store ptr {}, ptr {}", object, add_offset(slot, get_layout(option, expression.span).payload_offset)));

	return make_owned(option, slot);
}

}
