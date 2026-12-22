#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <algorithm>

namespace skidlang::captures
{

namespace
{
namespace priv
{
struct searchinfo
{
	std::vector<std::set<std::string>> scopes;
	std::vector<std::string> names;
};

void read_function(searchinfo& search, const functioninfo& function);
void read_block(searchinfo& search, const blockinfo& block);
void read_statement(searchinfo& search, const statementinfo& statement);
void read_expression(searchinfo& search, const expressioninfo& expression);
void add_name(searchinfo& search, const std::string& name);
}
}

std::vector<std::string> find_names(const functioninfo& function)
{
	priv::searchinfo search;
	priv::read_function(search, function);

	return search.names;
}

namespace
{
namespace priv
{
void add_name(searchinfo& search, const std::string& name)
{
	bool is_inner = std::ranges::any_of(search.scopes,
		[&](const std::set<std::string>& scope)
		{
			return scope.contains(name);
		});
	if (!is_inner && !std::ranges::contains(search.names, name))
	{
		search.names.push_back(name);
	}
}

void read_function(searchinfo& search, const functioninfo& function)
{
	std::set<std::string>& scope = search.scopes.emplace_back();

	for (const parameterinfo& parameter : function.parameters)
	{
		scope.insert(parameter.name);
	}

	read_block(search, *function.body);
	search.scopes.pop_back();
}

void read_block(searchinfo& search, const blockinfo& block)
{
	search.scopes.emplace_back();

	for (const statement_ptr& statement : block.statements)
	{
		read_statement(search, *statement);
	}

	search.scopes.pop_back();
}

void read_statement(searchinfo& search, const statementinfo& statement)
{
	bool is_variable = statement.kind == enumitem_statement::Let;
	if (!is_variable)
	{
		search.scopes.emplace_back();
	}

	for (const expression_ptr& item : statement.items)
	{
		if (item)
		{
			read_expression(search, *item);
		}
	}

	if (is_variable)
	{
		search.scopes.back().insert(statement.text);

		return;
	}

	if (statement.kind == enumitem_statement::For)
	{
		search.scopes.back().insert({statement.text, statement.second});
	}

	for (const block_ptr& block : statement.blocks)
	{
		if (block)
		{
			read_block(search, *block);
		}
	}

	search.scopes.pop_back();
}

void read_expression(searchinfo& search, const expressioninfo& expression)
{
	if (expression.kind == enumitem_expression::Name)
	{
		add_name(search, expression.text == "super" ? "self" : expression.text);
	}

	for (const expression_ptr& item : expression.items)
	{
		if (item)
		{
			read_expression(search, *item);
		}
	}

	if (expression.kind == enumitem_expression::LetCondition)
	{
		search.scopes.back().insert(expression.text);
	}

	if (expression.function)
	{
		read_function(search, *expression.function);
	}

	for (const matcharminfo& arm : expression.arms)
	{
		std::set<std::string>& scope = search.scopes.emplace_back();

		for (const patterninfo& pattern : arm.patterns)
		{
			scope.insert(pattern.bindings.begin(), pattern.bindings.end());
			if (pattern.first)
			{
				read_expression(search, *pattern.first);
			}

			if (pattern.last)
			{
				read_expression(search, *pattern.last);
			}
		}

		read_block(search, *arm.body);
		search.scopes.pop_back();
	}

	for (const block_ptr& block : expression.blocks)
	{
		if (block)
		{
			read_block(search, *block);
		}
	}
}
}
}

}
