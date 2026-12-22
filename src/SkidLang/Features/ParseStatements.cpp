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
const std::set<std::string_view> relevant_assignments = {"=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<="};
}
}

const std::unordered_map<std::string_view, parser::statement_reader> parser::relevant_statements = {{"let", &parser::read_variable},
	{"var", &parser::read_variable}, {"if", &parser::read_if_statement}, {"while", &parser::read_while}, {"loop", &parser::read_loop},
	{"for", &parser::read_for}, {"return", &parser::read_return}, {"break", &parser::read_break}, {"continue", &parser::read_continue},
	{"defer", &parser::read_defer}, {"{", &parser::read_nested_block}};

block_ptr parser::read_block()
{
	block_ptr block = std::make_unique<blockinfo>();
	block->start = get_token().span;
	int outer = std::exchange(depth, 0);
	read_expected("{");

	while (!is_at("}") && !is_finished())
	{
		if (read_optional(";"))
		{
			continue;
		}

		block->statements.push_back(read_statement());
	}

	block->end = get_token().span;
	read_expected("}");
	depth = outer;

	return block;
}

statement_ptr parser::make_statement(enumitem_statement kind)
{
	statement_ptr statement = std::make_unique<statementinfo>();
	statement->kind = kind;
	statement->span = get_token().span;

	return statement;
}

statement_ptr parser::read_statement()
{
	bool is_when = is_at("when") && (get_token(1).kind == enumitem_token::Identifier || is_at("!", 1)) && !get_token(1).has_newline_before;
	if (is_when)
	{
		return read_when();
	}

	const std::unordered_map<std::string_view, statement_reader>::const_iterator found = relevant_statements.find(get_token().text);
	bool is_word = get_token().kind == enumitem_token::Keyword || get_token().kind == enumitem_token::Symbol;
	if (is_word && found != relevant_statements.end())
	{
		return (this->*found->second)();
	}

	statement_ptr statement = make_statement(enumitem_statement::Expression);
	statement->items.push_back(read_expression());
	std::string operation = get_token().text;
	bool is_shift = is_at(">") && is_at(">=", 1) && !get_token(1).has_space_before;
	if (get_token().kind == enumitem_token::Symbol && (priv::relevant_assignments.contains(operation) || is_shift))
	{
		statement->kind = enumitem_statement::Assign;
		statement->span = move_next().span;
		if (is_shift)
		{
			move_next();
			operation = ">>=";
		}

		statement->text = operation.substr(0, operation.size() - 1);
		statement->items.push_back(read_expression());
	}

	read_statement_end();

	return statement;
}

statement_ptr parser::read_variable()
{
	statement_ptr statement = make_statement(enumitem_statement::Let);
	statement->is_mutable = move_next().text == "var";
	statement->span = get_token().span;
	statement->text = read_name("a variable name");
	if (read_optional(":"))
	{
		statement->type = read_type();
	}

	if (read_optional("="))
	{
		statement->items.push_back(read_expression());
	}

	if (!statement->type && statement->items.empty())
	{
		add_failure(statement->span, "a variable needs a type or a value");
	}

	read_statement_end();

	return statement;
}

expression_ptr parser::read_branch_condition()
{
	if (!is_at("let"))
	{
		return read_expression();
	}

	expression_ptr condition = make_expression(enumitem_expression::LetCondition, move_next().span);
	condition->text = read_name("a variable name");
	read_expected("=");
	condition->items.push_back(read_expression());

	return condition;
}

statement_ptr parser::read_if_statement()
{
	statement_ptr statement = make_statement(enumitem_statement::If);
	move_next();
	statement->items.push_back(read_branch_condition());
	statement->blocks.push_back(read_block());
	if (!read_optional("else"))
	{
		return statement;
	}

	if (is_at("if"))
	{
		block_ptr nested = std::make_unique<blockinfo>();
		nested->start = get_token().span;
		nested->end = nested->start;
		nested->statements.push_back(read_if_statement());
		statement->blocks.push_back(std::move(nested));
	}
	else
	{
		statement->blocks.push_back(read_block());
	}

	return statement;
}

statement_ptr parser::read_while()
{
	statement_ptr statement = make_statement(enumitem_statement::While);
	move_next();
	statement->items.push_back(read_branch_condition());
	statement->blocks.push_back(read_block());

	return statement;
}

statement_ptr parser::read_loop()
{
	statement_ptr statement = make_statement(enumitem_statement::Loop);
	move_next();
	statement->blocks.push_back(read_block());

	return statement;
}

statement_ptr parser::read_for()
{
	statement_ptr statement = make_statement(enumitem_statement::For);
	move_next();
	statement->is_mutable = read_optional("mut");
	statement->text = read_name("a variable name");
	if (read_optional(","))
	{
		statement->second = read_name("a variable name");
	}

	read_expected("in");
	statement->items.push_back(read_expression());
	if (is_at("step"))
	{
		move_next();
		statement->items.push_back(read_expression());
	}

	statement->blocks.push_back(read_block());

	return statement;
}

statement_ptr parser::read_return()
{
	statement_ptr statement = make_statement(enumitem_statement::Return);
	move_next();
	if (!is_statement_end())
	{
		statement->items.push_back(read_expression());
	}

	read_statement_end();

	return statement;
}

statement_ptr parser::read_break()
{
	statement_ptr statement = make_statement(enumitem_statement::Break);
	move_next();
	read_statement_end();

	return statement;
}

statement_ptr parser::read_continue()
{
	statement_ptr statement = make_statement(enumitem_statement::Continue);
	move_next();
	read_statement_end();

	return statement;
}

statement_ptr parser::read_defer()
{
	statement_ptr statement = make_statement(enumitem_statement::Defer);
	move_next();
	if (is_at("{"))
	{
		statement->blocks.push_back(read_block());

		return statement;
	}

	block_ptr block = std::make_unique<blockinfo>();
	block->start = get_token().span;
	block->end = block->start;
	block->statements.push_back(read_statement());
	statement->blocks.push_back(std::move(block));

	return statement;
}

statement_ptr parser::read_when()
{
	statement_ptr statement = make_statement(enumitem_statement::When);
	move_next();
	bool is_active = read_condition();
	block_ptr first = read_block();
	block_ptr second = std::make_unique<blockinfo>();
	if (read_optional("else"))
	{
		if (is_at("when"))
		{
			second->statements.push_back(read_when());
		}
		else
		{
			second = read_block();
		}
	}

	statement->blocks.push_back(is_active ? std::move(first) : std::move(second));

	return statement;
}

statement_ptr parser::read_nested_block()
{
	statement_ptr statement = make_statement(enumitem_statement::Block);
	statement->blocks.push_back(read_block());

	return statement;
}

}
