#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <algorithm>
#include <charconv>
#include <format>
#include <utility>

namespace skidlang
{

namespace
{
namespace priv
{
struct formatinfo
{
	int width = 0;
	int precision = -1;
	bool is_hexadecimal = false;
	bool is_upper = false;
	bool is_zero_filled = false;
	bool is_valid = true;
};

const std::set<enumitem_expression> relevant_constants = {enumitem_expression::Integer, enumitem_expression::Float,
	enumitem_expression::Name, enumitem_expression::Member, enumitem_expression::Unary, enumitem_expression::Binary,
	enumitem_expression::Cast};

formatinfo read_format(std::string_view text);
}
}

const std::unordered_map<enumitem_expression, emitter::expression_handler> emitter::relevant_expressions = {
	{enumitem_expression::Integer, &emitter::add_integer}, {enumitem_expression::Float, &emitter::add_integer},
	{enumitem_expression::Boolean, &emitter::add_boolean}, {enumitem_expression::Null, &emitter::add_null},
	{enumitem_expression::String, &emitter::add_string}, {enumitem_expression::WideString, &emitter::add_wide_string},
	{enumitem_expression::Interpolated, &emitter::add_interpolated}, {enumitem_expression::Name, &emitter::add_name},
	{enumitem_expression::Member, &emitter::add_member}, {enumitem_expression::Variant, &emitter::add_variant_shorthand},
	{enumitem_expression::Index, &emitter::add_index}, {enumitem_expression::Range, &emitter::add_range},
	{enumitem_expression::Call, &emitter::add_call}, {enumitem_expression::New, &emitter::add_construction},
	{enumitem_expression::Unary, &emitter::add_unary}, {enumitem_expression::Binary, &emitter::add_binary},
	{enumitem_expression::Logical, &emitter::add_logical}, {enumitem_expression::Cast, &emitter::add_cast},
	{enumitem_expression::Is, &emitter::add_type_test}, {enumitem_expression::CheckedCast, &emitter::add_checked_cast},
	{enumitem_expression::Address, &emitter::add_address}, {enumitem_expression::Dereference, &emitter::add_dereference},
	{enumitem_expression::MutableArgument, &emitter::add_misplaced_mutable}, {enumitem_expression::Array, &emitter::add_array},
	{enumitem_expression::ArrayRepeat, &emitter::add_array_repeat}, {enumitem_expression::If, &emitter::add_if_expression},
	{enumitem_expression::Match, &emitter::add_match}, {enumitem_expression::Lambda, &emitter::add_lambda},
	{enumitem_expression::Propagate, &emitter::add_propagate}, {enumitem_expression::LetCondition, &emitter::add_misplaced_condition}};

valueinfo emitter::add_expression(const expressioninfo& expression, const typeinfo* expected)
{
	if (priv::relevant_constants.contains(expression.kind))
	{
		constantinfo constant = get_constant(expression, frame.environment);
		if (constant.is_valid)
		{
			return add_constant(constant, expected, expression.span);
		}
	}

	return (this->*relevant_expressions.at(expression.kind))(expression, expected);
}

valueinfo emitter::add_coerced(const expressioninfo& expression, const typeinfo* type, enumitem_mode mode, bool is_argument)
{
	return coerce(add_expression(expression, type), type, expression.span, mode, is_argument);
}

valueinfo emitter::add_integer(const expressioninfo& expression, const typeinfo* expected)
{
	return add_constant(get_constant(expression, frame.environment), expected, expression.span);
}

valueinfo emitter::add_boolean(const expressioninfo& expression, const typeinfo*)
{
	return make_value(get_simple(enumitem_type::Boolean), expression.is_marked ? "true" : "false");
}

valueinfo emitter::add_null(const expressioninfo&, const typeinfo*)
{
	return make_value(get_simple(enumitem_type::Null), "null");
}

valueinfo emitter::add_string(const expressioninfo& expression, const typeinfo* expected)
{
	bool is_pointer = expected && expected->kind == enumitem_type::Pointer && expected->element == get_integer(8, false);
	std::string name = add_text(expression.text);
	if (is_pointer)
	{
		return make_value(expected, name);
	}

	if (is_core(expected, "String"))
	{
		return add_core_call("make_string",
			{make_value(get_simple(enumitem_type::String), std::format("{{ ptr {}, i64 {} }}", name, expression.text.size()))},
			expression.span);
	}

	return make_value(get_simple(enumitem_type::String), std::format("{{ ptr {}, i64 {} }}", name, expression.text.size()));
}

valueinfo emitter::add_wide_string(const expressioninfo& expression, const typeinfo*)
{
	return make_value(get_pointer(get_integer(16, false)), add_wide_text(expression.text));
}

valueinfo emitter::add_interpolated(const expressioninfo& expression, const typeinfo*)
{
	const typeinfo* type = get_core_type("String");
	std::string slot = add_slot(type);
	add_zero(slot, get_size(type));
	add_local("", type, slot, true, false);
	int local = static_cast<int>(frame.locals.size()) - 1;

	for (std::size_t index = 0; index < expression.items.size(); ++index)
	{
		add_scope();
		valueinfo value = add_expression(*expression.items[index]);
		if (value.type->kind != enumitem_type::Error)
		{
			add_formatted(slot, value, expression.names[index], expression.items[index]->span);
		}

		rem_scope();
	}

	set_state(local, enumitem_state::Moved);

	return make_owned(type, slot);
}

void emitter::add_formatted(const std::string& target, const valueinfo& source, const std::string& format, const spaninfo& span)
{
	const typeinfo* text = get_simple(enumitem_type::String);
	const typeinfo* wide = get_integer(64, true);
	valueinfo output_value = make_place(get_core_type("String"), target, true);
	priv::formatinfo options = priv::read_format(format);
	if (!options.is_valid)
	{
		add_failure(span, std::format("unknown format '{}', use forms like ':8', ':08', ':.2', ':x' or ':X'", format));

		return;
	}

	std::string start = options.width > 0 ? add_value(std::format("load i64, ptr {}", add_offset(target, 8))) : "";
	valueinfo value = get_borrowed(source);
	const typeinfo* type = value.type->kind == enumitem_type::Reference ? value.type->element : value.type;
	std::optional<valueinfo> view = type == text ? std::optional(value) : coerce_view(value, text, span, true);
	std::optional<methodinfo> method = view ? std::nullopt : find_method(type, "to_string");
	std::optional<methodinfo> sequence =
		!view && !method && type->kind == enumitem_type::Struct ? find_method(type, "op view") : std::nullopt;
	if (sequence || (!method && type->kind == enumitem_type::Array))
	{
		valueinfo items = sequence ? add_simple_method_call(value, *sequence, {}, span)
								   : coerce(value, get_slice(type->element), span, enumitem_mode::Borrow, true);
		add_formatted(target, items, format, span);

		return;
	}

	if (view)
	{
		add_core_call("append_text", {output_value, *view}, span);
	}
	else if (method)
	{
		valueinfo converted = get_borrowed(add_simple_method_call(value, *method, {}, span));
		add_formatted(target, converted, "", span);
	}
	else if (type->kind == enumitem_type::Integer && options.is_hexadecimal)
	{
		std::string number = load(value).text;
		if (type->bits < 64)
		{
			number = add_value(std::format("zext {} {} to i64", get_llvm(type), number));
		}

		add_core_call("append_hexadecimal",
			{output_value, make_value(get_integer(64, false), number),
				make_value(get_simple(enumitem_type::Boolean), options.is_upper ? "true" : "false")},
			span);
	}
	else if (type->kind == enumitem_type::Integer)
	{
		const typeinfo* target_type = get_integer(64, type->is_signed);
		valueinfo number = type->bits < 64 ? *coerce_scalar(value, target_type) : value;
		add_core_call(type->is_signed ? "append_integer" : "append_unsigned", {output_value, number}, span);
	}
	else if (type->kind == enumitem_type::Float)
	{
		valueinfo number = type->bits < 64 ? *coerce_scalar(value, get_float(64)) : value;
		add_core_call(type->bits < 64 ? "append_short_float" : "append_float",
			{output_value, number, make_value(wide, std::to_string(options.precision))}, span);
	}
	else if (type->kind == enumitem_type::Boolean)
	{
		add_core_call("append_boolean", {output_value, value}, span);
	}
	else if (type->kind == enumitem_type::Pointer || type->kind == enumitem_type::Function)
	{
		add_core_call("append_pointer", {output_value, make_value(get_pointer(get_simple(enumitem_type::Void)), load(value).text)}, span);
	}
	else if (type->kind == enumitem_type::Enum && !is_memory(type))
	{
		std::string name =
			add_value(std::format("call {{ ptr, i64 }} {}({} {})", add_name_function(type), get_llvm(type), load(value).text));
		add_core_call("append_text", {output_value, make_value(text, name)}, span);
	}
	else
	{
		add_failure(span, std::format("'{}' cannot be printed, give it a method 'fn to_string() -> String'", type->name));

		return;
	}

	if (options.width == 0)
	{
		return;
	}

	add_core_call("pad_text",
		{output_value, make_value(wide, start), make_value(wide, std::to_string(options.width)),
			make_value(get_integer(8, false), options.is_zero_filled ? "48" : "32")},
		span);
}

valueinfo emitter::add_name(const expressioninfo& expression, const typeinfo* expected)
{
	int index = expression.types.empty() ? find_local(expression.text) : -1;
	if (index >= 0)
	{
		const localinfo& local = frame.locals[static_cast<std::size_t>(index)];
		enumitem_state state = get_state(index);
		if (local.type->kind == enumitem_type::Error)
		{
			return make_value(local.type, "poison");
		}

		if (state != enumitem_state::Initialized && frame.flow.is_reachable)
		{
			const std::unordered_map<enumitem_state, std::string_view> relevant_reasons = {
				{enumitem_state::Uninitialized, "has no value yet"}, {enumitem_state::Moved, "was moved and cannot be used again"},
				{enumitem_state::Maybe, "may already be moved or not set at this point"}};

			return add_failure(expression.span, std::format("'{}' {}", expression.text, relevant_reasons.at(state)));
		}

		valueinfo value = make_place(local.type, local.address, local.is_mutable);
		value.local = index;
		value.root = is_view(local.type) ? local.root : local.is_borrowed ? -1 : index;
		if (is_view(local.type) && !check_root(local, expression.span))
		{
			return make_value(get_simple(enumitem_type::Error), "poison");
		}

		return value;
	}

	const declarationinfo* declaration = find_declaration(expression.text, frame.environment.module);
	if (!declaration)
	{
		if (expected && is_core(expected, "Option") && expression.text == "None")
		{
			return make_option(expected, nullptr, expression.span);
		}

		bool is_lambda = frame.function && frame.function->name.empty();
		std::string_view advice = is_lambda ? ", a lambda cannot use local variables of the outer function" : "";

		return add_failure(expression.span, std::format("unknown name '{}'{}", expression.text, advice));
	}

	if (declaration->kind == enumitem_declaration::Global)
	{
		return make_place(get_global_type(*declaration), add_global_name(*declaration), true);
	}

	if (declaration->kind == enumitem_declaration::Constant)
	{
		environmentinfo nested{declaration->module, {}, nullptr};
		const typeinfo* type = declaration->type ? get_type(*declaration->type, nested) : nullptr;
		if (type && type->kind == enumitem_type::Array)
		{
			return make_place(type, add_global_name(*declaration), false);
		}

		if (!active_constants.insert(declaration).second)
		{
			return add_failure(expression.span, std::format("'{}' depends on itself", expression.text));
		}

		environmentinfo outer = std::exchange(frame.environment, nested);
		std::size_t hidden = std::exchange(frame.hidden_scopes, frame.scopes.size());
		valueinfo value = add_expression(*declaration->value, type ? type : expected);
		if (type)
		{
			value = coerce(value, type, expression.span, enumitem_mode::Own);
		}

		frame.environment = std::move(outer);
		frame.hidden_scopes = hidden;
		active_constants.erase(declaration);

		return value;
	}

	if (declaration->kind != enumitem_declaration::Function)
	{
		return add_failure(expression.span, std::format("'{}' is a type, not a value", expression.text));
	}

	const functioninfo& function = *declaration->function;
	environmentinfo environment{declaration->module, {}, nullptr};
	if (function.generics.size() != expression.types.size())
	{
		return add_failure(expression.span, std::format("'{}' needs its type arguments here", expression.text));
	}

	std::string name = declaration->module->name + "." + function.name;

	for (std::size_t position = 0; position < function.generics.size(); ++position)
	{
		environment.types[function.generics[position]] = get_type(*expression.types[position], frame.environment);
		name += (position == 0 ? "<" : ", ") + environment.types[function.generics[position]]->name +
				(position + 1 == function.generics.size() ? ">" : "");
	}

	signatureinfo signature = get_signature(function, environment, nullptr);
	std::string symbol = function.is_external ? add_external(function, signature) : add_instance(function, environment, nullptr, name);

	return make_value(get_function_type(signature.types, signature.modes, signature.returns), symbol);
}

valueinfo emitter::add_member(const expressioninfo& expression, const typeinfo* expected)
{
	const expressioninfo& source = *expression.items[0];
	bool is_plain = source.kind == enumitem_expression::Name && find_local(source.text) < 0;
	if (is_plain)
	{
		const declarationinfo* declaration = find_declaration(source.text, frame.environment.module);
		bool is_generic = frame.environment.types.contains(source.text);
		if (is_generic ||
			(declaration && declaration->kind != enumitem_declaration::Global && declaration->kind != enumitem_declaration::Constant))
		{
			const typeinfo* type = nullptr;
			if (is_generic)
			{
				type = frame.environment.types.at(source.text);
			}
			else if (declaration->kind == enumitem_declaration::Alias)
			{
				type = get_type(*declaration->type, {declaration->module, {}, nullptr});
			}
			else if (declaration->kind == enumitem_declaration::Function)
			{
				return add_failure(source.span, std::format("'{}' is a function, call it first", source.text));
			}
			else if (expected && expected->declaration == declaration && source.types.empty())
			{
				type = expected;
			}

			if (!type && declaration->generics.size() == source.types.size())
			{
				std::vector<const typeinfo*> arguments;

				for (const typesyntax_ptr& argument : source.types)
				{
					arguments.push_back(get_type(*argument, frame.environment));
				}

				type = get_nominal(*declaration, arguments);
			}

			if (type && type->kind == enumitem_type::Enum)
			{
				return add_variant(type, expression.text, nullptr, expression.span);
			}

			return add_failure(expression.span, std::format("'{}' has no value named '{}'", source.text, expression.text));
		}

		const moduleinfo* module = declaration ? nullptr : find_module(source.text, frame.environment.module);
		if (module && !find_exported(expression.text, module))
		{
			return add_failure(expression.span, std::format("module '{}' has no '{}'", module->name, expression.text));
		}

		if (module)
		{
			environmentinfo nested = frame.environment;
			nested.module = module;
			environmentinfo outer = std::exchange(frame.environment, nested);
			std::size_t hidden = std::exchange(frame.hidden_scopes, frame.scopes.size());
			expressioninfo name;
			name.kind = enumitem_expression::Name;
			name.span = expression.span;
			name.text = expression.text;
			valueinfo value = add_expression(name, expected);
			frame.environment = std::move(outer);
			frame.hidden_scopes = hidden;

			return value;
		}
	}

	int state = -1;
	if (frame.is_constructor && source.kind == enumitem_expression::Name && source.text == "self")
	{
		state = find_local("self." + expression.text);
	}

	if (state >= 0 && get_state(state) != enumitem_state::Initialized && frame.flow.is_reachable)
	{
		return add_failure(expression.span, std::format("field '{}' is read before it is set", expression.text));
	}

	valueinfo base = add_expression(source);

	return base.type->kind == enumitem_type::Error ? base : add_field_access(base, expression.text, expression.span);
}

valueinfo emitter::add_field_access(const valueinfo& source, const std::string& name, const spaninfo& span)
{
	valueinfo base = get_borrowed(source);
	const typeinfo* type = base.type;
	if (type->kind == enumitem_type::Array && name == "len")
	{
		return make_value(get_integer(64, true), std::to_string(type->length));
	}

	if (type->kind == enumitem_type::Slice || type->kind == enumitem_type::String)
	{
		const typeinfo* element = type->kind == enumitem_type::String ? get_integer(8, false) : type->element;
		if (name == "len")
		{
			return make_value(get_integer(64, true), add_value(std::format("extractvalue {{ ptr, i64 }} {}, 1", load(base).text)));
		}

		if (name == "data")
		{
			return make_value(get_pointer(element), add_value(std::format("extractvalue {{ ptr, i64 }} {}, 0", load(base).text)));
		}
	}

	std::string address = base.text;
	bool is_mutable = base.is_mutable;
	if (type->kind == enumitem_type::Pointer)
	{
		address = load(base).text;
		type = type->element;
		is_mutable = true;
		base = make_place(type, address, true);
	}

	if (type->kind == enumitem_type::Class || type->kind == enumitem_type::Reference)
	{
		address = load(base).text;
		type = type->kind == enumitem_type::Reference ? type->element : type;
		is_mutable = true;
	}
	else if (type->kind == enumitem_type::Struct)
	{
		address = get_place(base).text;
	}
	else
	{
		return add_failure(span, std::format("'{}' has no field '{}'", source.type->name, name));
	}

	const std::vector<fieldinfo>& fields = get_layout(type, span).fields;
	const std::vector<fieldinfo>::const_iterator field = std::ranges::find_if(fields,
		[&](const fieldinfo& entry)
		{
			return entry.name == name;
		});
	if (field == fields.end())
	{
		bool is_method = find_method(type, name).has_value();

		return add_failure(span, is_method ? std::format("'{}' is a method, call it as '{}()'", name, name)
										   : std::format("'{}' has no field '{}'", type->name, name));
	}

	if (!is_accessible(field->syntax->access, field->owner))
	{
		return add_failure(span, std::format("field '{}' of '{}' is not accessible here", name, field->owner->name));
	}

	valueinfo place = make_place(field->type, add_offset(address, field->offset), is_mutable);
	if (!is_view(field->type))
	{
		place.root = base.root;
	}

	return place;
}

valueinfo emitter::add_variant_shorthand(const expressioninfo& expression, const typeinfo* expected)
{
	if (expected && is_core(expected, "Option") && expected->arguments[0]->kind == enumitem_type::Enum)
	{
		expected = expected->arguments[0];
	}

	if (!expected || expected->kind != enumitem_type::Enum)
	{
		return add_failure(
			expression.span, std::format("the enum of '.{}' is not known here, write 'Name.{}'", expression.text, expression.text));
	}

	return add_variant(expected, expression.text, nullptr, expression.span);
}

valueinfo emitter::add_variant(const typeinfo* type, const std::string& name, const expressioninfo* call, const spaninfo& span)
{
	const layoutinfo& layout = get_layout(type, span);
	const std::vector<variantinfo>::const_iterator variant = std::ranges::find_if(layout.variants,
		[&](const variantinfo& entry)
		{
			return entry.name == name;
		});
	if (variant == layout.variants.end())
	{
		return add_failure(span, std::format("'{}' has no variant '{}'", type->name, name));
	}

	std::size_t count = call ? call->items.size() - 1 : 0;
	if (count != variant->payload.size())
	{
		return add_failure(span, std::format("'{}' holds {} values, found {}", name, variant->payload.size(), count));
	}

	if (!layout.has_payload)
	{
		return make_value(type, std::to_string(variant->tag));
	}

	std::string slot = add_slot(type);
	add_code(std::format("store {} {}, ptr {}", get_llvm(layout.underlying), variant->tag, slot));

	for (std::size_t index = 0; index < count; ++index)
	{
		const fieldinfo& field = variant->payload[index];
		const expressioninfo& argument = *call->items[index + 1];
		valueinfo value = take_value(add_coerced(argument, field.type, enumitem_mode::Own), argument.span);
		if (value.type->kind == enumitem_type::Error)
		{
			return value;
		}

		set_value(add_offset(slot, layout.payload_offset + field.offset), value);
	}

	return make_owned(type, slot);
}

valueinfo emitter::add_index(const expressioninfo& expression, const typeinfo*)
{
	valueinfo base = get_borrowed(add_expression(*expression.items[0]));
	if (base.type->kind == enumitem_type::Error)
	{
		return base;
	}

	if (expression.items[1]->kind == enumitem_expression::Range)
	{
		return add_range_index(expression, base);
	}

	if (base.type->kind == enumitem_type::Pointer && base.type->element->kind == enumitem_type::Struct &&
		(find_method(base.type->element, "op [") || find_method(base.type->element, "op view")))
	{
		base = make_place(base.type->element, load(base).text, true);
	}

	const typeinfo* source = base.type->kind == enumitem_type::Reference ? base.type->element : base.type;
	std::optional<methodinfo> method = source->declaration ? find_method(source, "op [") : std::nullopt;
	if (method)
	{
		const typeinfo* parameter = get_type(*method->function->parameters[0].type, method->environment);
		valueinfo index = add_coerced(*expression.items[1], parameter, enumitem_mode::Borrow, true);
		if (index.type->kind == enumitem_type::Error)
		{
			return index;
		}

		valueinfo pointer = add_simple_method_call(base, *method, {index}, expression.span);
		if (pointer.type->kind != enumitem_type::Pointer)
		{
			return pointer;
		}

		valueinfo place = make_place(pointer.type->element, pointer.text, base.is_mutable || source->kind == enumitem_type::Class);
		if (!is_view(place.type))
		{
			place.root = pointer.root;
		}

		return place;
	}

	std::optional<methodinfo> view = base.type->kind == enumitem_type::Struct ? find_method(base.type, "op view") : std::nullopt;
	bool is_view_mutable = !view || base.is_mutable;
	if (view)
	{
		base = add_simple_method_call(base, *view, {}, expression.span);
	}

	valueinfo index = load(add_expression(*expression.items[1]));
	if (index.type->kind == enumitem_type::Error)
	{
		return index;
	}

	if (index.type->kind != enumitem_type::Integer)
	{
		return add_failure(expression.items[1]->span, std::format("an index must be an integer, found '{}'", index.type->name));
	}

	std::string position = index.text;
	if (index.type->bits < 64)
	{
		position = add_value(std::format("{} {} {} to i64", index.type->is_signed ? "sext" : "zext", get_llvm(index.type), position));
	}

	if (base.type->kind == enumitem_type::Pointer)
	{
		const typeinfo* element = base.type->element;
		if (element->kind == enumitem_type::Void)
		{
			return add_failure(expression.span, "'*void' has no element type, cast it first");
		}

		return make_place(
			element, add_value(std::format("getelementptr [{} x i8], ptr {}, i64 {}", get_size(element), load(base).text, position)), true);
	}

	bool is_array = base.type->kind == enumitem_type::Array;
	if (!is_array && base.type->kind != enumitem_type::Slice && base.type->kind != enumitem_type::String)
	{
		return add_failure(expression.span, std::format("'{}' cannot be indexed", base.type->name));
	}

	const typeinfo* element = base.type->kind == enumitem_type::String ? get_integer(8, false) : base.type->element;
	std::string data = is_array ? get_place(base).text : add_value(std::format("extractvalue {{ ptr, i64 }} {}, 0", load(base).text));
	std::string length =
		is_array ? std::to_string(base.type->length) : add_value(std::format("extractvalue {{ ptr, i64 }} {}, 1", load(base).text));
	if (space.get_options().is_bounds_checked)
	{
		bool is_reachable = frame.flow.is_reachable;
		std::string failed = make_label("outside");
		std::string passed = make_label("inside");
		add_branch(add_value(std::format("icmp ult i64 {}, {}", position, length)), passed, failed);
		add_label(failed);
		const typeinfo* integer = get_integer(64, true);
		std::string location = get_location(expression.span);
		add_core_call("panic_bounds",
			{make_value(integer, position), make_value(integer, length),
				make_value(get_simple(enumitem_type::String), std::format("{{ ptr {}, i64 {} }}", add_text(location), location.size()))},
			expression.span);
		frame.flow.is_reachable = is_reachable;
		add_label(passed);
	}

	bool is_mutable = is_array ? base.is_mutable : base.type->kind == enumitem_type::Slice && is_view_mutable;
	valueinfo place = make_place(
		element, add_value(std::format("getelementptr inbounds [{} x i8], ptr {}, i64 {}", get_size(element), data, position)), is_mutable);
	if (!is_view(element))
	{
		place.root = base.root;
	}

	return place;
}

valueinfo emitter::add_range_index(const expressioninfo& expression, const valueinfo& source)
{
	const expressioninfo& range = *expression.items[1];
	const typeinfo* integer = get_integer(64, true);
	valueinfo base = source;
	std::optional<methodinfo> method = base.type->kind == enumitem_type::Struct ? find_method(base.type, "op view") : std::nullopt;
	if (method)
	{
		base = add_simple_method_call(base, *method, {}, expression.span);
	}

	if (base.type->kind == enumitem_type::Array)
	{
		base = coerce(base, get_slice(base.type->element), expression.span, enumitem_mode::Borrow, true);
	}

	bool is_pointer = base.type->kind == enumitem_type::Pointer;
	if (!is_pointer && base.type->kind != enumitem_type::Slice && base.type->kind != enumitem_type::String)
	{
		return add_failure(expression.span, std::format("'{}' cannot be sliced", base.type->name));
	}

	if (is_pointer && !range.items[1])
	{
		return add_failure(range.span, "slicing a pointer needs an end");
	}

	std::string text = load(base).text;
	std::string data = is_pointer ? text : add_value(std::format("extractvalue {{ ptr, i64 }} {}, 0", text));
	std::string length = is_pointer ? "" : add_value(std::format("extractvalue {{ ptr, i64 }} {}, 1", text));
	valueinfo first = range.items[0] ? load(add_coerced(*range.items[0], integer, enumitem_mode::Own)) : make_value(integer, "0");
	valueinfo last = range.items[1] ? load(add_coerced(*range.items[1], integer, enumitem_mode::Own)) : make_value(integer, length);
	if (first.type->kind == enumitem_type::Error)
	{
		return first;
	}

	if (last.type->kind == enumitem_type::Error)
	{
		return last;
	}

	if (range.is_marked)
	{
		last.text = add_value(std::format("add i64 {}, 1", last.text));
	}

	if (!is_pointer && space.get_options().is_bounds_checked)
	{
		bool is_reachable = frame.flow.is_reachable;
		std::string failed = make_label("outside");
		std::string passed = make_label("inside");
		std::string is_ordered = add_value(std::format("icmp ule i64 {}, {}", first.text, last.text));
		std::string is_inside = add_value(std::format("icmp ule i64 {}, {}", last.text, length));
		add_branch(add_value(std::format("and i1 {}, {}", is_ordered, is_inside)), passed, failed);
		add_label(failed);
		std::string location = get_location(expression.span);
		add_core_call("panic_range",
			{first, last, make_value(integer, length),
				make_value(get_simple(enumitem_type::String), std::format("{{ ptr {}, i64 {} }}", add_text(location), location.size()))},
			expression.span);
		frame.flow.is_reachable = is_reachable;
		add_label(passed);
	}

	const typeinfo* element = base.type->kind == enumitem_type::String ? get_integer(8, false) : base.type->element;
	std::string address = add_value(std::format("getelementptr [{} x i8], ptr {}, i64 {}", get_size(element), data, first.text));
	std::string size = add_value(std::format("sub i64 {}, {}", last.text, first.text));
	std::string pair = add_value(std::format("insertvalue {{ ptr, i64 }} poison, ptr {}, 0", address));

	return set_root(make_value(is_pointer ? get_slice(element) : base.type,
						add_value(std::format("insertvalue {{ ptr, i64 }} {}, i64 {}, 1", pair, size))),
		base);
}

valueinfo emitter::add_range(const expressioninfo& expression, const typeinfo*)
{
	return add_failure(expression.span, "a range works only in 'for', in an index or in 'match'");
}

valueinfo emitter::add_address(const expressioninfo& expression, const typeinfo*)
{
	valueinfo value = add_expression(*expression.items[0]);
	if (value.type->kind == enumitem_type::Error)
	{
		return value;
	}

	if (!value.is_place)
	{
		return add_failure(expression.span, "'&' needs a variable, a field or an element");
	}

	value = get_borrowed(value);
	valueinfo pointer = make_value(get_pointer(value.type), value.text);
	bool is_owner = value.local >= 0 && !frame.locals[static_cast<std::size_t>(value.local)].is_borrowed;
	pointer.root = is_owner ? value.local : value.root;

	return pointer;
}

valueinfo emitter::add_dereference(const expressioninfo& expression, const typeinfo*)
{
	valueinfo value = load(add_expression(*expression.items[0]));
	if (value.type->kind == enumitem_type::Error)
	{
		return value;
	}

	if (value.type->kind != enumitem_type::Pointer || value.type->element->kind == enumitem_type::Void)
	{
		return add_failure(expression.span, std::format("'*' needs a typed pointer, found '{}'", value.type->name));
	}

	return make_place(value.type->element, value.text, true);
}

valueinfo emitter::add_misplaced_mutable(const expressioninfo& expression, const typeinfo*)
{
	return add_failure(expression.span, "'mut' is written only before an argument");
}

valueinfo emitter::add_misplaced_condition(const expressioninfo& expression, const typeinfo*)
{
	return add_failure(expression.span, "'let' works only as the whole condition of 'if' or 'while'");
}

valueinfo emitter::add_array(const expressioninfo& expression, const typeinfo* expected)
{
	const typeinfo* element = nullptr;
	if (expected && (expected->kind == enumitem_type::Array || expected->kind == enumitem_type::Slice))
	{
		element = expected->element;
	}

	if (expression.items.empty() && !element)
	{
		return add_failure(expression.span, "the element type of an empty array is not known");
	}

	std::vector<valueinfo> values;

	for (const expression_ptr& item : expression.items)
	{
		valueinfo value = element ? add_coerced(*item, element, enumitem_mode::Own) : add_expression(*item);
		value = take_value(value, item->span);
		if (value.type->kind == enumitem_type::Error)
		{
			return value;
		}

		if (!element)
		{
			element = value.type;
		}

		values.push_back(value);
	}

	const typeinfo* type = get_array(element, static_cast<std::int64_t>(values.size()));
	std::string slot = add_slot(type);

	for (std::size_t index = 0; index < values.size(); ++index)
	{
		set_value(add_offset(slot, get_size(element) * static_cast<std::int64_t>(index)), values[index]);
	}

	return make_owned(type, slot);
}

valueinfo emitter::add_array_repeat(const expressioninfo& expression, const typeinfo* expected)
{
	const typeinfo* element = expected && expected->kind == enumitem_type::Array ? expected->element : nullptr;
	valueinfo value = load(element ? add_coerced(*expression.items[0], element, enumitem_mode::Own) : add_expression(*expression.items[0]));
	constantinfo length = get_constant(*expression.items[1], frame.environment);
	if (value.type->kind == enumitem_type::Error)
	{
		return value;
	}

	if (!length.is_valid || length.is_float || length.integer < 0)
	{
		return add_failure(expression.items[1]->span, "an array length must be a constant integer");
	}

	if (is_droppable(value.type))
	{
		return add_failure(expression.span, std::format("'{}' cannot be repeated, it has a single owner", value.type->name));
	}

	const typeinfo* type = get_array(value.type, static_cast<std::int64_t>(length.integer));
	std::string slot = add_slot(type);
	constantinfo constant = get_constant(*expression.items[0], frame.environment);
	if (constant.is_valid && !constant.is_float && constant.integer == 0)
	{
		add_zero(slot, get_size(type));

		return make_owned(type, slot);
	}

	std::string start = frame.is_terminated ? make_label("dead") : "";
	if (!start.empty())
	{
		add_label(start);
	}

	std::string counter = add_slot(get_integer(64, true));
	std::string fill = make_label("fill");
	std::string body = make_label("body");
	std::string end = make_label("end");
	add_code("store i64 0, ptr " + counter);
	add_jump(fill);
	add_label(fill);
	std::string current = add_value("load i64, ptr " + counter);
	add_branch(add_value(std::format("icmp ult i64 {}, {}", current, type->length)), body, end);
	add_label(body);
	set_value(add_value(std::format("getelementptr inbounds [{} x i8], ptr {}, i64 {}", get_size(value.type), slot, current)), value);
	add_code(std::format("store i64 {}, ptr {}", add_value(std::format("add nuw i64 {}, 1", current)), counter));
	add_jump(fill);
	add_label(end);

	return make_owned(type, slot);
}

valueinfo emitter::add_value_block(const blockinfo& block, const typeinfo* expected, const typeinfo*& target, std::string& slot)
{
	valueinfo output_value = make_void();
	bool is_discarded = expected && expected->kind == enumitem_type::Void;
	add_scope();

	for (std::size_t index = 0; index < block.statements.size(); ++index)
	{
		const statementinfo& statement = *block.statements[index];
		bool is_result = !is_discarded && index + 1 == block.statements.size() && statement.kind == enumitem_statement::Expression;
		if (!is_result)
		{
			add_statement(statement);

			continue;
		}

		add_scope();
		const expressioninfo& expression = *statement.items[0];
		const typeinfo* wanted = target ? target : expected;
		valueinfo value = wanted ? add_coerced(expression, wanted, enumitem_mode::Own) : add_expression(expression);
		value = take_value(value, expression.span);
		bool is_empty = value.type->kind == enumitem_type::Never || value.type->kind == enumitem_type::Void;
		output_value = value;
		if (!is_empty && !target)
		{
			target = value.type;
			slot = add_slot(target);
		}

		if (!is_empty && target == value.type)
		{
			set_value(slot, value);
		}

		rem_scope();
	}

	rem_scope();

	return output_value;
}

valueinfo emitter::add_if_expression(const expressioninfo& expression, const typeinfo* expected)
{
	std::string first = make_label("then");
	std::string second = make_label("else");
	std::string end = make_label("end");
	const typeinfo* target = expected && expected->kind != enumitem_type::Void && !is_numeric(expected) ? expected : nullptr;
	std::string slot;
	if (target)
	{
		slot = add_slot(target);
	}

	bool is_binding = expression.items[0]->kind == enumitem_expression::LetCondition;
	add_scope();
	add_condition(*expression.items[0], first, second);
	if (!is_binding)
	{
		add_label(first);
	}

	flowinfo before = frame.flow;
	valueinfo left = add_value_block(*expression.blocks[0], expected, target, slot);
	frame.scopes.back().names.clear();
	flowinfo after = frame.flow;
	add_jump(end);
	frame.flow = before;
	add_label(second);
	valueinfo right = add_value_block(*expression.blocks[1], expected, target, slot);
	bool is_right_reachable = frame.flow.is_reachable;
	add_jump(end);
	set_merged(after);
	add_label(end);
	rem_scope();
	if (!frame.flow.is_reachable)
	{
		set_terminated("unreachable");

		return make_value(get_simple(enumitem_type::Never), "poison");
	}

	if (left.type->kind == enumitem_type::Error)
	{
		return left;
	}

	if (right.type->kind == enumitem_type::Error)
	{
		return right;
	}

	if (!target)
	{
		return make_void();
	}

	bool is_left_missing = left.type->kind == enumitem_type::Void && after.is_reachable;
	bool is_right_missing = right.type->kind == enumitem_type::Void && is_right_reachable;
	if (is_left_missing || is_right_missing)
	{
		return add_failure(expression.span, "every branch of this 'if' must give a value");
	}

	valueinfo value = make_owned(target, slot);
	if (is_memory(target))
	{
		return value;
	}

	valueinfo loaded = load(make_place(target, slot, false));
	loaded.is_owned = is_droppable(target);

	return loaded;
}

valueinfo emitter::add_match(const expressioninfo& expression, const typeinfo* expected)
{
	bool is_statement = expected && expected->kind == enumitem_type::Void;
	const typeinfo* target = expected && !is_statement && !is_numeric(expected) ? expected : nullptr;
	std::string slot;
	if (target)
	{
		slot = add_slot(target);
	}

	add_scope();
	valueinfo subject = get_borrowed(add_expression(*expression.items[0]));
	if (subject.type->kind == enumitem_type::Error)
	{
		frame.scopes.pop_back();

		return subject;
	}

	if (subject.type->kind == enumitem_type::Pointer && is_memory(subject.type->element))
	{
		subject = make_place(subject.type->element, load(subject).text, true);
	}

	bool is_enum = subject.type->kind == enumitem_type::Enum;
	if (!is_memory(subject.type))
	{
		subject = load(subject);
	}

	std::string tag = subject.text;
	if (is_enum && is_memory(subject.type))
	{
		tag = add_value(std::format("load {}, ptr {}", get_llvm(get_layout(subject.type, expression.span).underlying), subject.text));
	}

	std::string end = make_label("end");
	std::set<std::string> covered;
	flowinfo before = frame.flow;
	flowinfo merged;
	merged.is_reachable = false;
	bool has_failed = false;
	bool has_missing = false;

	for (const matcharminfo& arm : expression.arms)
	{
		std::string body = make_label("arm");
		std::string next = make_label("next");
		frame.flow = before;
		add_patterns(arm, subject, tag, body, next, covered);
		add_label(body);
		add_scope();
		add_bindings(arm, subject);
		valueinfo value = add_value_block(*arm.body, expected, target, slot);
		rem_scope();
		has_failed = has_failed || value.type->kind == enumitem_type::Error;
		has_missing = has_missing || (value.type->kind == enumitem_type::Void && frame.flow.is_reachable);
		add_jump(end);
		std::swap(frame.flow, merged);
		set_merged(merged);
		std::swap(frame.flow, merged);
		add_label(next);
	}

	bool is_complete = covered.contains("else");
	if (is_enum && !is_complete)
	{
		std::string missing;

		for (const variantinfo& variant : get_layout(subject.type, expression.span).variants)
		{
			if (!covered.contains(variant.name))
			{
				missing += (missing.empty() ? "" : ", ") + variant.name;
			}
		}

		if (!missing.empty())
		{
			add_failure(expression.span, std::format("this 'match' does not handle: {}", missing));
		}

		is_complete = true;
	}

	if (!is_complete && !is_statement)
	{
		add_failure(expression.span, "this 'match' needs an 'else' branch to always give a value");
	}

	if (is_complete)
	{
		set_terminated("unreachable");
	}
	else
	{
		std::swap(frame.flow, merged);
		set_merged(before);
		std::swap(frame.flow, merged);
		add_jump(end);
	}

	add_label(end);
	frame.flow = merged;
	frame.flow.states.resize(frame.locals.size(), enumitem_state::Moved);
	if (!merged.is_reachable)
	{
		frame.scopes.pop_back();
		set_terminated("unreachable");

		return make_value(get_simple(is_statement ? enumitem_type::Void : enumitem_type::Never), "poison");
	}

	rem_scope();
	if (has_failed)
	{
		return make_value(get_simple(enumitem_type::Error), "poison");
	}

	if (is_statement || !target)
	{
		return make_void();
	}

	if (has_missing)
	{
		return add_failure(expression.span, "every branch of this 'match' must give a value");
	}

	if (is_memory(target))
	{
		return make_owned(target, slot);
	}

	valueinfo loaded = load(make_place(target, slot, false));
	loaded.is_owned = is_droppable(target);

	return loaded;
}

void emitter::add_patterns(const matcharminfo& arm, const valueinfo& subject, const std::string& tag, const std::string& body,
	const std::string& next, std::set<std::string>& covered)
{
	for (std::size_t index = 0; index < arm.patterns.size(); ++index)
	{
		const patterninfo& pattern = arm.patterns[index];
		std::string following = index + 1 == arm.patterns.size() ? next : make_label("test");
		std::string condition = "true";
		if (pattern.kind == enumitem_pattern::Else)
		{
			covered.insert("else");
		}
		else if (pattern.kind == enumitem_pattern::Variant && subject.type->kind == enumitem_type::Enum)
		{
			const layoutinfo& layout = get_layout(subject.type, pattern.span);
			const std::vector<variantinfo>::const_iterator variant = std::ranges::find_if(layout.variants,
				[&](const variantinfo& entry)
				{
					return entry.name == pattern.name;
				});
			if (variant == layout.variants.end())
			{
				add_failure(pattern.span, std::format("'{}' has no variant '{}'", subject.type->name, pattern.name));
			}
			else if (!covered.insert(pattern.name).second)
			{
				add_failure(pattern.span, std::format("'{}' is already handled above", pattern.name));
			}
			else
			{
				condition = add_value(std::format("icmp eq {} {}, {}", get_llvm(layout.underlying), tag, variant->tag));
			}
		}
		else if (pattern.kind == enumitem_pattern::Range)
		{
			valueinfo first = load(add_coerced(*pattern.first, subject.type, enumitem_mode::Own));
			valueinfo last = load(add_coerced(*pattern.last, subject.type, enumitem_mode::Own));
			valueinfo above = add_operation(">=", subject, first, pattern.span);
			valueinfo below = add_operation(pattern.is_inclusive ? "<=" : "<", subject, last, pattern.span);
			if (above.type->kind != enumitem_type::Error && below.type->kind != enumitem_type::Error)
			{
				condition = add_value(std::format("and i1 {}, {}", above.text, below.text));
			}
		}
		else
		{
			expressioninfo name;
			name.kind = enumitem_expression::Name;
			name.span = pattern.span;
			name.text = pattern.name;
			valueinfo value = add_expression(pattern.first ? *pattern.first : name, subject.type);
			valueinfo same = add_operation("==", subject, value, pattern.span);
			if (same.type->kind != enumitem_type::Error)
			{
				condition = load(same).text;
			}
		}

		add_branch(condition, body, following);
		if (index + 1 < arm.patterns.size())
		{
			add_label(following);
		}
	}
}

void emitter::add_bindings(const matcharminfo& arm, const valueinfo& subject)
{
	for (const patterninfo& pattern : arm.patterns)
	{
		if (pattern.bindings.empty() || subject.type->kind != enumitem_type::Enum)
		{
			continue;
		}

		if (arm.patterns.size() > 1)
		{
			add_failure(pattern.span, "a branch with several patterns cannot name their values");

			return;
		}

		const layoutinfo& layout = get_layout(subject.type, pattern.span);
		const std::vector<variantinfo>::const_iterator variant = std::ranges::find_if(layout.variants,
			[&](const variantinfo& entry)
			{
				return entry.name == pattern.name;
			});
		if (variant == layout.variants.end())
		{
			return;
		}

		if (variant->payload.size() != pattern.bindings.size())
		{
			add_failure(pattern.span,
				std::format("'{}' holds {} values, found {} names", pattern.name, variant->payload.size(), pattern.bindings.size()));

			return;
		}

		for (std::size_t index = 0; index < pattern.bindings.size(); ++index)
		{
			const fieldinfo& field = variant->payload[index];
			if (pattern.bindings[index] != "_")
			{
				add_local(pattern.bindings[index], field.type, add_offset(subject.text, layout.payload_offset + field.offset),
					subject.is_mutable, true);
			}
		}
	}
}

valueinfo emitter::add_lambda(const expressioninfo& expression, const typeinfo* expected)
{
	const functioninfo& function = *expression.function;
	bool is_known = expected && expected->kind == enumitem_type::Function && expected->arguments.size() == function.parameters.size();
	instanceinfo instance;
	instance.function = &function;
	instance.environment = frame.environment;
	instance.environment.owner = nullptr;

	for (std::size_t index = 0; index < function.parameters.size(); ++index)
	{
		const parameterinfo& parameter = function.parameters[index];
		if (!parameter.type && !is_known)
		{
			return add_failure(
				parameter.span, std::format("the type of '{}' is not known here, write '{}: type'", parameter.name, parameter.name));
		}

		instance.signature.types.push_back(parameter.type ? get_type(*parameter.type, frame.environment) : expected->arguments[index]);
		bool is_inherited = is_known && parameter.mode == enumitem_mode::Borrow;
		instance.signature.modes.push_back(is_inherited ? expected->modes[index] : parameter.mode);
		if (instance.signature.types.back()->kind == enumitem_type::Error)
		{
			return make_value(instance.signature.types.back(), "poison");
		}
	}

	const typeinfo* returns = function.returns ? get_type(*function.returns, frame.environment) : is_known ? expected->returns : nullptr;
	const statementinfo* arrow = function.body->statements.size() == 1 && function.body->statements[0]->is_mutable &&
										 function.body->statements[0]->kind == enumitem_statement::Return
									 ? function.body->statements[0].get()
									 : nullptr;
	if (!returns && arrow)
	{
		frameinfo outer = frame;
		std::size_t scope = add_scope();
		frame.hidden_scopes = scope;

		for (std::size_t index = 0; index < function.parameters.size(); ++index)
		{
			add_local(function.parameters[index].name, instance.signature.types[index], "null", true, true);
		}

		returns = add_expression(*arrow->items[0]).type;
		frame = std::move(outer);
	}

	instance.signature.returns = returns ? returns : get_simple(enumitem_type::Void);
	instance.symbol = std::format("@\"{}.lambda.{}\"", frame.environment.module->name, lambda_counter++);
	const typeinfo* type = get_function_type(instance.signature.types, instance.signature.modes, instance.signature.returns);
	std::string symbol = instance.symbol;
	pending.push_back(symbol);
	instances.emplace(symbol, std::move(instance));

	return make_value(type, symbol);
}

const typeinfo* emitter::get_expression_type(const expressioninfo& expression)
{
	frameinfo outer = frame;
	const typeinfo* type = add_expression(expression).type;
	frame = std::move(outer);

	return type;
}

valueinfo emitter::add_propagate(const expressioninfo& expression, const typeinfo*)
{
	valueinfo value = get_borrowed(add_expression(*expression.items[0]));
	if (value.type->kind == enumitem_type::Error)
	{
		return value;
	}

	bool is_option = is_core(value.type, "Option");
	if (!is_option && !is_core(value.type, "Result"))
	{
		return add_failure(expression.span, std::format("'?' works with optional values and results, found '{}'", value.type->name));
	}

	bool is_matched = is_option ? is_core(frame.returns, "Option")
								: is_core(frame.returns, "Result") && frame.returns->arguments[1] == value.type->arguments[1];
	if (!is_matched)
	{
		return add_failure(
			expression.span, std::format("'?' needs this function to return {}",
								 is_option ? "an optional value" : std::format("'Result<..., {}>'", value.type->arguments[1]->name)));
	}

	if (value.local < 0 || is_droppable(value.type))
	{
		value = get_place(value);
	}

	int local = -1;

	for (std::size_t index = 0; index < frame.locals.size(); ++index)
	{
		if (frame.locals[index].address == value.text && !frame.locals[index].is_borrowed)
		{
			local = static_cast<int>(index);
		}
	}

	if (local < 0 && is_droppable(value.type))
	{
		return add_failure(expression.span, "'?' needs a value that can be moved, call 'take()' first");
	}

	const layoutinfo& layout = get_layout(value.type, expression.span);
	std::string tag = add_value(std::format("load i32, ptr {}", value.text));
	std::string good = make_label("good");
	std::string bad = make_label("bad");
	add_branch(add_value(std::format("icmp {} i32 {}, 0", is_option ? "ne" : "eq", tag)), good, bad);
	flowinfo before = frame.flow;
	add_label(bad);
	if (local >= 0)
	{
		set_state(local, enumitem_state::Moved);
	}

	valueinfo failure;
	if (is_option)
	{
		failure = make_option(frame.returns, nullptr, expression.span);
	}
	else
	{
		std::string slot = add_slot(frame.returns);
		add_code(std::format("store i32 1, ptr {}", slot));
		std::int64_t target = get_layout(frame.returns, expression.span).payload_offset;
		set_value(add_offset(slot, target), make_place(value.type->arguments[1], add_offset(value.text, layout.payload_offset), false));
		failure = make_owned(frame.returns, slot);
	}

	add_return_value(failure);
	frame.flow = before;
	add_label(good);
	if (local >= 0)
	{
		set_state(local, enumitem_state::Moved);
	}

	valueinfo result = make_place(value.type->arguments[0], add_offset(value.text, layout.payload_offset), true);
	if (result.type->kind == enumitem_type::Void)
	{
		return make_void();
	}

	if (!is_memory(result.type))
	{
		result = load(result);
	}

	result.is_owned = is_droppable(result.type);

	return result;
}

namespace
{
namespace priv
{
formatinfo read_format(std::string_view text)
{
	formatinfo format;
	std::size_t position = 0;
	if (text.starts_with("0") && text.size() > 1)
	{
		format.is_zero_filled = true;
		++position;
	}

	std::from_chars_result width = std::from_chars(text.data() + position, text.data() + text.size(), format.width);
	if (width.ec == std::errc())
	{
		position = static_cast<std::size_t>(width.ptr - text.data());
	}

	if (position < text.size() && text[position] == '.')
	{
		std::from_chars_result precision = std::from_chars(text.data() + position + 1, text.data() + text.size(), format.precision);
		format.is_valid = precision.ec == std::errc();
		if (format.is_valid)
		{
			position = static_cast<std::size_t>(precision.ptr - text.data());
		}
	}

	if (position < text.size() && (text[position] == 'x' || text[position] == 'X'))
	{
		format.is_hexadecimal = true;
		format.is_upper = text[position] == 'X';
		++position;
	}

	format.is_valid = format.is_valid && position == text.size();

	return format;
}
}
}

}
