#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <utility>

namespace skidlang
{

namespace
{
namespace priv
{
using integer_operation = __int128 (*)(__int128, __int128);
using float_operation = double (*)(double, double);

const std::unordered_map<std::string_view, integer_operation> relevant_integers = {{"+",
																					   [](__int128 left, __int128 right)
																					   {
																						   return left + right;
																					   }},
	{"-",
		[](__int128 left, __int128 right)
		{
			return left - right;
		}},
	{"*",
		[](__int128 left, __int128 right)
		{
			return left * right;
		}},
	{"/",
		[](__int128 left, __int128 right)
		{
			return left / right;
		}},
	{"%",
		[](__int128 left, __int128 right)
		{
			return left % right;
		}},
	{"&",
		[](__int128 left, __int128 right)
		{
			return left & right;
		}},
	{"|",
		[](__int128 left, __int128 right)
		{
			return left | right;
		}},
	{"^",
		[](__int128 left, __int128 right)
		{
			return left ^ right;
		}},
	{"<<",
		[](__int128 left, __int128 right)
		{
			return left << (right & 63);
		}},
	{">>", [](__int128 left, __int128 right)
		{
			return left >> (right & 63);
		}}};

const std::unordered_map<std::string_view, float_operation> relevant_floats = {{"+",
																				   [](double left, double right)
																				   {
																					   return left + right;
																				   }},
	{"-",
		[](double left, double right)
		{
			return left - right;
		}},
	{"*",
		[](double left, double right)
		{
			return left * right;
		}},
	{"/", [](double left, double right)
		{
			return left / right;
		}}};

__int128 get_wrapped(__int128 value, int bits, bool is_signed);
std::string to_text(__int128 value);
}
}

constantinfo emitter::get_constant(const expressioninfo& expression, const environmentinfo& environment)
{
	constantinfo constant;
	if (expression.kind == enumitem_expression::Integer)
	{
		constant.is_valid = true;
		constant.integer = expression.integer;

		return constant;
	}

	if (expression.kind == enumitem_expression::Float)
	{
		constant.is_valid = true;
		constant.is_float = true;
		constant.number = expression.number;

		return constant;
	}

	bool is_name = expression.kind == enumitem_expression::Name && expression.types.empty();
	bool is_member = expression.kind == enumitem_expression::Member && expression.items[0]->kind == enumitem_expression::Name;
	if (is_name || is_member)
	{
		const std::string& first = is_name ? expression.text : expression.items[0]->text;
		if (environment.module == frame.environment.module && find_local(first) >= 0)
		{
			return constant;
		}

		const moduleinfo* module = is_name ? environment.module : find_module(first, environment.module);
		const declarationinfo* declaration = nullptr;
		if (module)
		{
			declaration = is_name ? find_declaration(expression.text, module) : find_exported(expression.text, module);
		}

		if (!declaration || declaration->kind != enumitem_declaration::Constant)
		{
			return constant;
		}

		if (!active_constants.insert(declaration).second)
		{
			return constant;
		}

		environmentinfo nested{declaration->module, {}, nullptr};
		std::size_t hidden = std::exchange(frame.hidden_scopes, frame.scopes.size());
		constant = get_constant(*declaration->value, nested);
		if (constant.is_valid && declaration->type)
		{
			const typeinfo* type = get_type(*declaration->type, nested);
			if (type->kind == enumitem_type::Float && !constant.is_float)
			{
				constant.number = static_cast<double>(constant.integer);
			}

			constant.is_valid = is_numeric(type) && (type->kind == enumitem_type::Float || !constant.is_float);
			constant.is_float = type->kind == enumitem_type::Float;
			constant.type = type;
		}

		frame.hidden_scopes = hidden;
		active_constants.erase(declaration);

		return constant;
	}

	if (expression.kind == enumitem_expression::Cast)
	{
		constantinfo inner = get_constant(*expression.items[0], environment);
		if (!inner.is_valid)
		{
			return constant;
		}

		const typeinfo* type = get_type(*expression.types[0], environment);
		if (!is_numeric(type))
		{
			return constant;
		}

		constant.is_valid = true;
		constant.type = type;
		constant.is_float = type->kind == enumitem_type::Float;
		if (constant.is_float)
		{
			constant.number = inner.is_float ? inner.number : static_cast<double>(inner.integer);
		}
		else
		{
			constant.integer =
				priv::get_wrapped(inner.is_float ? static_cast<__int128>(inner.number) : inner.integer, type->bits, type->is_signed);
		}

		return constant;
	}

	if (expression.kind == enumitem_expression::Unary && expression.text != "!")
	{
		constantinfo inner = get_constant(*expression.items[0], environment);
		if (!inner.is_valid || (expression.text == "~" && inner.is_float))
		{
			return constant;
		}

		inner.number = -inner.number;
		inner.integer = expression.text == "-" ? -inner.integer : ~inner.integer;
		if (inner.type && !inner.is_float)
		{
			inner.integer = priv::get_wrapped(inner.integer, inner.type->bits, inner.type->is_signed);
		}

		return inner;
	}

	if (expression.kind != enumitem_expression::Binary)
	{
		return constant;
	}

	constantinfo left = get_constant(*expression.items[0], environment);
	if (!left.is_valid)
	{
		return constant;
	}

	constantinfo right = get_constant(*expression.items[1], environment);
	if (!right.is_valid || (left.type && right.type && left.type != right.type))
	{
		return constant;
	}

	constant.type = left.type ? left.type : right.type;
	if (left.is_float || right.is_float)
	{
		const std::unordered_map<std::string_view, priv::float_operation>::const_iterator operation =
			priv::relevant_floats.find(expression.text);
		if (operation == priv::relevant_floats.end())
		{
			return constant;
		}

		constant.is_valid = !constant.type || constant.type->kind == enumitem_type::Float;
		constant.is_float = true;
		constant.number = operation->second(left.is_float ? left.number : static_cast<double>(left.integer),
			right.is_float ? right.number : static_cast<double>(right.integer));

		return constant;
	}

	const std::unordered_map<std::string_view, priv::integer_operation>::const_iterator operation =
		priv::relevant_integers.find(expression.text);
	bool is_division = expression.text == "/" || expression.text == "%";
	if (operation == priv::relevant_integers.end() || (is_division && right.integer == 0))
	{
		return constant;
	}

	constant.is_valid = true;
	constant.integer = operation->second(left.integer, right.integer);
	if (constant.type)
	{
		constant.integer = priv::get_wrapped(constant.integer, constant.type->bits, constant.type->is_signed);
	}

	return constant;
}

valueinfo emitter::add_constant(const constantinfo& constant, const typeinfo* expected, const spaninfo& span)
{
	const typeinfo* type = constant.type;
	if (expected && is_core(expected, "Option"))
	{
		expected = expected->arguments[0];
	}

	if (!type && is_numeric(expected) && !(constant.is_float && expected->kind == enumitem_type::Integer))
	{
		type = expected;
	}

	if (!type)
	{
		type = constant.is_float ? get_float(64) : get_integer(64, true);
	}

	if (type->kind == enumitem_type::Float)
	{
		double number = constant.is_float ? constant.number : static_cast<double>(constant.integer);
		if (type->bits == 32)
		{
			number = static_cast<float>(number);
		}

		return make_value(type, std::format("0x{:016X}", std::bit_cast<std::uint64_t>(number)));
	}

	if (priv::get_wrapped(constant.integer, type->bits, type->is_signed) != constant.integer)
	{
		return add_failure(span, std::format("{} does not fit in '{}'", priv::to_text(constant.integer), type->name));
	}

	return make_value(type, priv::to_text(constant.integer));
}

std::string emitter::get_initializer(const expressioninfo& expression, const typeinfo* type, const environmentinfo& environment)
{
	constantinfo constant = get_constant(expression, environment);
	if (constant.is_valid && is_numeric(type))
	{
		if (!constant.type || constant.type->kind != type->kind)
		{
			constant.type = nullptr;
		}

		valueinfo value = add_constant(constant, type, expression.span);

		return std::format("{} {}", get_storage(type), value.type->kind == enumitem_type::Error ? "0" : value.text);
	}

	if (expression.kind == enumitem_expression::Boolean && type->kind == enumitem_type::Boolean)
	{
		return expression.is_marked ? "i8 1" : "i8 0";
	}

	if (expression.kind == enumitem_expression::Null && type->kind != enumitem_type::Error)
	{
		return get_storage(type) + " zeroinitializer";
	}

	if (expression.kind == enumitem_expression::String && type->kind == enumitem_type::String)
	{
		return std::format("{{ ptr, i64 }} {{ ptr {}, i64 {} }}", add_text(expression.text), expression.text.size());
	}

	bool is_array = type->kind == enumitem_type::Array;
	if (is_array && expression.kind == enumitem_expression::Array && static_cast<std::int64_t>(expression.items.size()) == type->length)
	{
		std::string content;
		std::string element;

		for (const expression_ptr& item : expression.items)
		{
			std::string value = get_initializer(*item, type->element, environment);
			if (value.empty())
			{
				return {};
			}

			if (!content.empty())
			{
				content += ", ";
			}

			content += value;
			std::size_t split = value.starts_with("{")   ? value.find('}') + 1
								: value.starts_with("[") ? value.find("] [") + 1
														 : value.find(' ');
			element = value.substr(0, split);
		}

		return std::format("[{} x {}] [{}]", type->length, element, content);
	}

	constantinfo first =
		is_array && expression.kind == enumitem_expression::ArrayRepeat ? get_constant(*expression.items[0], environment) : constantinfo();
	if (first.is_valid && !first.is_float && first.integer == 0)
	{
		return get_storage(type) + " zeroinitializer";
	}

	add_failure(expression.span, "this value must be known at compile time");

	return {};
}

namespace
{
namespace priv
{
__int128 get_wrapped(__int128 value, int bits, bool is_signed)
{
	__int128 range = static_cast<__int128>(1) << bits;
	__int128 wrapped = value & (range - 1);
	bool is_negative = is_signed && wrapped >= range / 2;

	return is_negative ? wrapped - range : wrapped;
}

std::string to_text(__int128 value)
{
	if (value < 0)
	{
		return "-" + to_text(-value);
	}

	std::string text;

	do
	{
		text.insert(text.begin(), static_cast<char>('0' + static_cast<int>(value % 10)));
		value /= 10;
	} while (value > 0);

	return text;
}
}
}

}
