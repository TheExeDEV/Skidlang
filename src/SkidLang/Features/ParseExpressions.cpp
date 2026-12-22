#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <format>
#include <utility>

namespace skidlang
{

namespace
{
namespace priv
{
constexpr int range_precedence = 1;
constexpr int unary_precedence = 12;

const std::unordered_map<std::string_view, int> relevant_precedences = {{"..", range_precedence}, {"..=", range_precedence}, {"||", 2},
	{"&&", 3}, {"==", 4}, {"!=", 4}, {"<", 4}, {">", 4}, {"<=", 4}, {">=", 4}, {"|", 5}, {"^", 6}, {"&", 7}, {"<<", 8}, {">>", 8}, {"+", 9},
	{"-", 9}, {"*", 10}, {"/", 10}, {"%", 10}, {"as", 11}, {"is", 11}};

const std::set<std::string_view> relevant_continuations = {"&&", "||", "==", "!=", "+", "/", "%", "|", "^", "<<", "<=", ">=", ".."};
const std::set<std::string_view> relevant_generic_followers = {"(", ".", ")", ",", "]"};
}
}

const std::unordered_map<std::string_view, parser::primary_reader> parser::relevant_primaries = {{"(", &parser::read_group},
	{"[", &parser::read_array}, {"new", &parser::read_new}, {"fn", &parser::read_lambda}, {"if", &parser::read_if},
	{"match", &parser::read_match}, {"true", &parser::read_boolean}, {"false", &parser::read_boolean}, {"null", &parser::read_null},
	{".", &parser::read_variant_shorthand}};

expression_ptr parser::make_expression(enumitem_expression kind, const spaninfo& span) const
{
	expression_ptr expression = std::make_unique<expressioninfo>();
	expression->kind = kind;
	expression->span = span;

	return expression;
}

expression_ptr parser::read_expression()
{
	return read_binary(0);
}

std::string parser::get_binary_operator(int& length) const
{
	const tokeninfo& token = get_token();
	length = 1;
	if (token.kind != enumitem_token::Symbol && token.kind != enumitem_token::Keyword)
	{
		return {};
	}

	if (token.has_newline_before && depth == 0 && !priv::relevant_continuations.contains(token.text))
	{
		return {};
	}

	bool is_shift = token.text == ">" && is_at(">", 1) && !get_token(1).has_space_before;
	if (is_shift)
	{
		length = 2;

		return ">>";
	}

	bool is_shift_assignment = token.text == ">" && is_at(">=", 1) && !get_token(1).has_space_before;

	return is_shift_assignment ? std::string() : token.text;
}

expression_ptr parser::read_binary(int precedence)
{
	expression_ptr left = read_unary();

	while (!has_failed)
	{
		int length = 1;
		std::string operation = get_binary_operator(length);
		const std::unordered_map<std::string_view, int>::const_iterator found = priv::relevant_precedences.find(operation);
		if (operation.empty() || found == priv::relevant_precedences.end() || found->second <= precedence)
		{
			return left;
		}

		spaninfo span = get_token().span;

		for (int index = 0; index < length; ++index)
		{
			move_next();
		}

		if (operation == "as")
		{
			bool is_checked = is_at("?") && !get_token().has_space_before;
			if (is_checked)
			{
				move_next();
			}

			expression_ptr cast = make_expression(is_checked ? enumitem_expression::CheckedCast : enumitem_expression::Cast, span);
			cast->items.push_back(std::move(left));
			cast->types.push_back(is_checked ? read_type_base() : read_type());
			left = std::move(cast);

			continue;
		}

		if (operation == "is")
		{
			expression_ptr check = make_expression(enumitem_expression::Is, span);
			check->items.push_back(std::move(left));
			check->types.push_back(read_type_base());
			left = std::move(check);

			continue;
		}

		if (found->second == priv::range_precedence)
		{
			expression_ptr range = make_expression(enumitem_expression::Range, span);
			range->is_marked = operation == "..=";
			range->items.push_back(std::move(left));
			bool is_open = is_at("]") || is_at("{");
			range->items.push_back(is_open ? nullptr : read_binary(found->second));
			left = std::move(range);

			continue;
		}

		bool is_logical = operation == "&&" || operation == "||";
		expression_ptr binary = make_expression(is_logical ? enumitem_expression::Logical : enumitem_expression::Binary, span);
		binary->text = operation;
		binary->items.push_back(std::move(left));
		binary->items.push_back(read_binary(found->second));
		left = std::move(binary);
	}

	return left;
}

expression_ptr parser::read_unary()
{
	const tokeninfo& token = get_token();
	spaninfo span = token.span;
	if (is_at("..") || is_at("..="))
	{
		expression_ptr range = make_expression(enumitem_expression::Range, span);
		range->is_marked = move_next().text == "..=";
		range->items.push_back(nullptr);
		range->items.push_back(is_at("]") ? nullptr : read_binary(priv::range_precedence));

		return range;
	}

	if (is_at("-") || is_at("!") || is_at("~"))
	{
		expression_ptr unary = make_expression(enumitem_expression::Unary, span);
		unary->text = move_next().text;
		unary->items.push_back(read_binary(priv::unary_precedence));

		return unary;
	}

	if (is_at("&") || is_at("*") || is_at("mut"))
	{
		std::string word = move_next().text;
		enumitem_expression kind = word == "&" ? enumitem_expression::Address : enumitem_expression::Dereference;
		if (word == "mut")
		{
			kind = enumitem_expression::MutableArgument;
		}

		expression_ptr unary = make_expression(kind, span);
		unary->items.push_back(read_binary(priv::unary_precedence));

		return unary;
	}

	return read_postfix();
}

bool parser::read_generic_call_types(std::vector<typesyntax_ptr>& types)
{
	if (!is_at("<"))
	{
		return false;
	}

	std::size_t start = position;
	bool was_speculative = std::exchange(is_speculative, true);
	bool had_failed = std::exchange(has_failed, false);
	std::vector<typesyntax_ptr> found = read_type_arguments();
	bool is_generic =
		!has_failed && get_token().kind == enumitem_token::Symbol && priv::relevant_generic_followers.contains(get_token().text);
	is_speculative = was_speculative;
	has_failed = had_failed;
	if (!is_generic)
	{
		position = start;

		return false;
	}

	types = std::move(found);

	return true;
}

expression_ptr parser::read_postfix()
{
	expression_ptr value = read_primary();

	while (!has_failed)
	{
		const tokeninfo& token = get_token();
		spaninfo span = token.span;
		if (is_at("."))
		{
			move_next();
			expression_ptr member = make_expression(enumitem_expression::Member, get_token().span);
			member->text = read_name("a member name");
			member->items.push_back(std::move(value));
			read_generic_call_types(member->types);
			value = std::move(member);

			continue;
		}

		if (token.has_newline_before)
		{
			return value;
		}

		if (read_optional("("))
		{
			expression_ptr call = make_expression(enumitem_expression::Call, span);
			call->items.push_back(std::move(value));
			read_arguments(*call, ")");
			value = std::move(call);

			continue;
		}

		if (read_optional("["))
		{
			++depth;
			expression_ptr index = make_expression(enumitem_expression::Index, span);
			index->items.push_back(std::move(value));
			index->items.push_back(read_expression());
			--depth;
			read_expected("]");
			value = std::move(index);

			continue;
		}

		if (read_optional("?"))
		{
			expression_ptr propagate = make_expression(enumitem_expression::Propagate, span);
			propagate->items.push_back(std::move(value));
			value = std::move(propagate);

			continue;
		}

		return value;
	}

	return value;
}

void parser::read_arguments(expressioninfo& call, std::string_view closing)
{
	++depth;

	while (!is_at(closing) && !is_finished())
	{
		std::string name;
		if (get_token().kind == enumitem_token::Identifier && is_at(":", 1))
		{
			name = move_next().text;
			move_next();
		}

		call.names.push_back(name);
		call.items.push_back(read_expression());
		if (!read_optional(","))
		{
			break;
		}
	}

	--depth;
	read_expected(closing);
}

expression_ptr parser::read_primary()
{
	const tokeninfo token = get_token();
	const std::unordered_map<enumitem_token, enumitem_expression> relevant_literals = {
		{enumitem_token::Integer, enumitem_expression::Integer}, {enumitem_token::Float, enumitem_expression::Float},
		{enumitem_token::String, enumitem_expression::String}, {enumitem_token::WideString, enumitem_expression::WideString}};
	const std::unordered_map<enumitem_token, enumitem_expression>::const_iterator literal = relevant_literals.find(token.kind);
	if (literal != relevant_literals.end())
	{
		move_next();
		expression_ptr expression = make_expression(literal->second, token.span);
		expression->text = token.text;
		expression->integer = token.integer;
		expression->number = token.number;

		return expression;
	}

	if (token.kind == enumitem_token::Interpolated)
	{
		move_next();

		return read_interpolated(token);
	}

	if (token.kind == enumitem_token::Identifier)
	{
		return read_name_expression();
	}

	const std::unordered_map<std::string_view, primary_reader>::const_iterator found = relevant_primaries.find(token.text);
	if (found != relevant_primaries.end())
	{
		return (this->*found->second)();
	}

	add_failure(token.span,
		std::format("expected an expression, found {}", is_finished() ? "the end of the file" : std::format("'{}'", token.text)));

	return make_expression(enumitem_expression::Null, token.span);
}

expression_ptr parser::read_interpolated(const tokeninfo& token)
{
	expression_ptr expression = make_expression(enumitem_expression::Interpolated, token.span);

	for (const interpolationinfo& part : token.parts)
	{
		if (part.tokens.empty())
		{
			expression_ptr text = make_expression(enumitem_expression::String, token.span);
			text->text = part.text;
			expression->items.push_back(std::move(text));
			expression->names.emplace_back();

			continue;
		}

		parser nested(output, part.tokens);
		nested.depth = 1;
		expression_ptr value = nested.read_expression();
		if (!nested.is_finished() && !nested.has_failed)
		{
			nested.add_failure(nested.get_token().span, "unexpected text inside '{...}'");
		}

		if (nested.has_failed)
		{
			has_failed = true;
		}

		expression->items.push_back(std::move(value));
		expression->names.push_back(part.format);
	}

	if (has_failed)
	{
		position = tokens.size() - 1;
	}

	return expression;
}

expression_ptr parser::read_name_expression()
{
	expression_ptr expression = make_expression(enumitem_expression::Name, get_token().span);
	expression->text = move_next().text;
	read_generic_call_types(expression->types);

	return expression;
}

expression_ptr parser::read_variant_shorthand()
{
	expression_ptr expression = make_expression(enumitem_expression::Variant, move_next().span);
	expression->text = read_name("a variant name");

	return expression;
}

expression_ptr parser::read_group()
{
	move_next();
	++depth;
	expression_ptr expression = read_expression();
	--depth;
	read_expected(")");

	return expression;
}

expression_ptr parser::read_array()
{
	spaninfo span = move_next().span;
	expression_ptr expression = make_expression(enumitem_expression::Array, span);
	++depth;

	while (!is_at("]") && !is_finished())
	{
		expression->items.push_back(read_expression());
		if (read_optional(";"))
		{
			expression->kind = enumitem_expression::ArrayRepeat;
			expression->items.push_back(read_expression());

			break;
		}

		if (!read_optional(","))
		{
			break;
		}
	}

	--depth;
	read_expected("]");

	return expression;
}

expression_ptr parser::read_new()
{
	expression_ptr expression = make_expression(enumitem_expression::New, move_next().span);
	expression->types.push_back(read_type_base());
	read_expected("(");
	expression->items.push_back(nullptr);
	read_arguments(*expression, ")");

	return expression;
}

expression_ptr parser::read_lambda()
{
	expression_ptr expression = make_expression(enumitem_expression::Lambda, move_next().span);
	expression->function = std::make_unique<functioninfo>();
	expression->function->span = expression->span;
	expression->function->parameters = read_parameters(expression->function->is_variadic, false);
	if (read_optional("->"))
	{
		expression->function->returns = read_type();
	}

	expression->function->body = read_function_body();

	return expression;
}

expression_ptr parser::read_if()
{
	expression_ptr expression = make_expression(enumitem_expression::If, move_next().span);
	expression->items.push_back(read_branch_condition());
	expression->blocks.push_back(read_block());
	if (!read_optional("else"))
	{
		add_failure(expression->span, "an 'if' used as a value needs an 'else'");

		return expression;
	}

	if (!is_at("if"))
	{
		expression->blocks.push_back(read_block());

		return expression;
	}

	block_ptr nested = std::make_unique<blockinfo>();
	nested->start = get_token().span;
	nested->end = nested->start;
	statement_ptr statement = make_statement(enumitem_statement::Expression);
	statement->items.push_back(read_if());
	nested->statements.push_back(std::move(statement));
	expression->blocks.push_back(std::move(nested));

	return expression;
}

expression_ptr parser::read_match()
{
	expression_ptr expression = make_expression(enumitem_expression::Match, move_next().span);
	expression->items.push_back(read_expression());
	read_expected("{");
	int outer = std::exchange(depth, 0);

	while (!is_at("}") && !is_finished())
	{
		matcharminfo arm;

		do
		{
			arm.patterns.push_back(read_pattern());
		} while (read_optional(","));
		read_expected("=>");
		if (is_at("{"))
		{
			arm.body = read_block();
		}
		else
		{
			arm.body = std::make_unique<blockinfo>();
			arm.body->start = get_token().span;
			arm.body->end = arm.body->start;
			arm.body->statements.push_back(read_statement());
		}

		read_optional(",");
		expression->arms.push_back(std::move(arm));
	}

	depth = outer;
	read_expected("}");

	return expression;
}

patterninfo parser::read_pattern()
{
	patterninfo pattern;
	pattern.span = get_token().span;
	if (read_optional("else"))
	{
		return pattern;
	}

	bool is_dotted = is_at(".");
	std::size_t offset = is_dotted ? 1 : 0;
	if (get_token(offset).kind == enumitem_token::Identifier && !is_at(".", offset + 1))
	{
		if (is_dotted)
		{
			move_next();
		}

		pattern.kind = enumitem_pattern::Variant;
		pattern.name = move_next().text;
		if (!read_optional("("))
		{
			return pattern;
		}

		while (!is_at(")") && !is_finished())
		{
			pattern.bindings.push_back(read_name("a variable name"));
			if (!read_optional(","))
			{
				break;
			}
		}

		read_expected(")");

		return pattern;
	}

	pattern.kind = enumitem_pattern::Value;
	pattern.first = read_binary(priv::range_precedence);
	if (!is_at("..") && !is_at("..="))
	{
		return pattern;
	}

	pattern.kind = enumitem_pattern::Range;
	pattern.is_inclusive = move_next().text == "..=";
	pattern.last = read_binary(priv::range_precedence);

	return pattern;
}

expression_ptr parser::read_boolean()
{
	tokeninfo token = move_next();
	expression_ptr expression = make_expression(enumitem_expression::Boolean, token.span);
	expression->is_marked = token.text == "true";

	return expression;
}

expression_ptr parser::read_null()
{
	return make_expression(enumitem_expression::Null, move_next().span);
}

}
