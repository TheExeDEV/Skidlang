#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <bit>
#include <format>
#include <utility>

namespace skidlang
{

namespace
{
namespace priv
{
constexpr std::uint64_t largest_alignment = 16;

const std::unordered_map<std::string_view, enumitem_access> relevant_access = {
	{"public", enumitem_access::Public}, {"protected", enumitem_access::Protected}, {"private", enumitem_access::Private}};

const std::unordered_map<std::string_view, bool functioninfo::*> relevant_modifiers = {{"static", &functioninfo::is_static},
	{"virtual", &functioninfo::is_virtual}, {"override", &functioninfo::is_override}, {"abstract", &functioninfo::is_abstract},
	{"mut", &functioninfo::is_mutating}};

const std::set<std::string_view> relevant_operators = {
	"+", "-", "*", "/", "%", "&", "|", "^", "<<", "==", "<", "[", "+=", "-=", "*=", "/="};
}
}

const std::unordered_map<std::string_view, parser::declaration_reader> parser::relevant_declarations = {{"import", &parser::read_import},
	{"fn", &parser::read_function_declaration}, {"export", &parser::read_export}, {"extern", &parser::read_external},
	{"struct", &parser::read_struct}, {"class", &parser::read_class}, {"abstract", &parser::read_abstract},
	{"interface", &parser::read_interface}, {"enum", &parser::read_enum}, {"const", &parser::read_constant}, {"var", &parser::read_global},
	{"type", &parser::read_alias}, {"extend", &parser::read_extension}, {"test", &parser::read_test},
	{"when", &parser::read_when_declaration}};

parser::parser(diagnostics& output, std::vector<tokeninfo> tokens) : output(output), tokens(std::move(tokens))
{
}

const tokeninfo& parser::get_token(std::size_t offset) const
{
	return tokens[std::min(position + offset, tokens.size() - 1)];
}

bool parser::is_at(std::string_view text, std::size_t offset) const
{
	const tokeninfo& token = get_token(offset);
	bool is_textual =
		token.kind == enumitem_token::Symbol || token.kind == enumitem_token::Keyword || token.kind == enumitem_token::Identifier;

	return is_textual && token.text == text;
}

bool parser::is_finished() const
{
	return get_token().kind == enumitem_token::End;
}

tokeninfo parser::move_next()
{
	tokeninfo token = get_token();
	if (position + 1 < tokens.size())
	{
		++position;
	}

	return token;
}

bool parser::read_optional(std::string_view text)
{
	if (!is_at(text))
	{
		return false;
	}

	move_next();

	return true;
}

void parser::add_failure(const spaninfo& span, const std::string& message)
{
	if (!is_speculative && !has_failed)
	{
		output.add_error(span, message);
	}

	has_failed = true;
	if (!is_speculative)
	{
		position = tokens.size() - 1;
	}
}

void parser::read_expected(std::string_view text)
{
	if (read_optional(text))
	{
		return;
	}

	std::string found = is_finished() ? "the end of the file" : std::format("'{}'", get_token().text);
	add_failure(get_token().span, std::format("expected '{}', found {}", text, found));
}

std::string parser::read_name(std::string_view purpose)
{
	if (get_token().kind == enumitem_token::Identifier)
	{
		return move_next().text;
	}

	add_failure(
		get_token().span, std::format("expected {}, found '{}'", purpose, is_finished() ? "the end of the file" : get_token().text));

	return {};
}

bool parser::is_statement_end() const
{
	return is_finished() || get_token().has_newline_before || is_at(";") || is_at("}") || is_at(",");
}

void parser::read_statement_end()
{
	if (!is_statement_end())
	{
		add_failure(get_token().span, std::format("expected a new line before '{}'", get_token().text));
	}

	while (read_optional(";"))
	{
		continue;
	}
}

std::unique_ptr<moduleinfo> parser::read_module(std::string name, std::string path, const std::set<std::string>& active)
{
	std::unique_ptr<moduleinfo> module = std::make_unique<moduleinfo>();
	module->name = std::move(name);
	module->path = std::move(path);
	conditions = active;

	while (!is_finished())
	{
		read_declaration(*module);
	}

	return module;
}

void parser::read_symbol(moduleinfo& module, const std::string& library)
{
	if (library.empty())
	{
		read_declaration(module);

		return;
	}

	read_external_function(module, false, library);
}

void parser::read_declaration(moduleinfo& module)
{
	if (read_optional(";"))
	{
		return;
	}

	bool is_private = false;
	if (is_at("private") || is_at("public"))
	{
		is_private = move_next().text == "private";
	}

	const std::unordered_map<std::string_view, declaration_reader>::const_iterator found = relevant_declarations.find(get_token().text);
	if (found == relevant_declarations.end() || get_token().kind == enumitem_token::String)
	{
		add_failure(get_token().span, std::format("expected a declaration such as 'fn' or 'class', found '{}'", get_token().text));

		return;
	}

	(this->*found->second)(module, is_private);
}

declaration_ptr parser::make_declaration(enumitem_declaration kind, bool is_private)
{
	declaration_ptr declaration = std::make_unique<declarationinfo>();
	declaration->kind = kind;
	declaration->is_private = is_private;
	declaration->span = get_token().span;

	return declaration;
}

void parser::add_declaration(moduleinfo& module, declaration_ptr declaration)
{
	if (has_failed)
	{
		return;
	}

	declaration->module = &module;
	bool is_named = declaration->kind != enumitem_declaration::Extension && declaration->kind != enumitem_declaration::Test;
	if (is_named && !module.symbols.emplace(declaration->name, declaration.get()).second)
	{
		output.add_error(declaration->span, std::format("'{}' is already declared in this module", declaration->name));
	}

	module.declarations.push_back(std::move(declaration));
}

void parser::read_import(moduleinfo& module, bool)
{
	move_next();
	importinfo entry;
	entry.span = get_token().span;
	entry.path = read_name("a module name");
	entry.alias = entry.path;

	while (read_optional("."))
	{
		entry.alias = read_name("a module name");
		entry.path += "." + entry.alias;
	}

	if (read_optional("as"))
	{
		entry.alias = read_name("a module alias");
	}

	read_statement_end();
	module.imports.push_back(std::move(entry));
}

void parser::read_function_declaration(moduleinfo& module, bool is_private)
{
	move_next();
	declaration_ptr declaration = make_declaration(enumitem_declaration::Function, is_private);
	declaration->function = read_function(true);
	declaration->name = declaration->function->name;
	add_declaration(module, std::move(declaration));
}

void parser::read_export(moduleinfo& module, bool is_private)
{
	move_next();
	read_expected("fn");
	declaration_ptr declaration = make_declaration(enumitem_declaration::Function, is_private);
	declaration->function = read_function(true);
	declaration->function->is_exported = true;
	declaration->name = declaration->function->name;
	add_declaration(module, std::move(declaration));
}

void parser::read_external(moduleinfo& module, bool is_private)
{
	move_next();
	std::string library;
	if (get_token().kind == enumitem_token::String)
	{
		library = move_next().text;
	}

	read_expected("{");

	while (!is_at("}") && !is_finished())
	{
		read_external_function(module, is_private, library);
	}

	read_expected("}");
}

void parser::read_external_function(moduleinfo& module, bool is_private, const std::string& library)
{
	read_expected("fn");
	declaration_ptr declaration = make_declaration(enumitem_declaration::Function, is_private);
	declaration->function = read_function(false);
	declaration->function->is_external = true;
	declaration->function->library = library;
	declaration->name = declaration->function->name;
	read_statement_end();
	add_declaration(module, std::move(declaration));
}

void parser::read_struct(moduleinfo& module, bool is_private)
{
	move_next();
	declaration_ptr declaration = make_declaration(enumitem_declaration::Struct, is_private);
	declaration->name = read_name("a struct name");
	declaration->generics = read_generics();
	if (read_optional("align"))
	{
		declaration->alignment = read_alignment();
	}

	read_members(*declaration);
	add_declaration(module, std::move(declaration));
}

std::int64_t parser::read_alignment()
{
	read_expected("(");
	tokeninfo token = move_next();
	if (token.kind != enumitem_token::Integer || !std::has_single_bit(token.integer) || token.integer > priv::largest_alignment)
	{
		add_failure(token.span, std::format("an alignment is a power of two up to {}", priv::largest_alignment));
		token.integer = 1;
	}

	read_expected(")");

	return static_cast<std::int64_t>(token.integer);
}

void parser::read_class(moduleinfo& module, bool is_private)
{
	bool is_abstract = read_optional("abstract");
	read_expected("class");
	declaration_ptr declaration = make_declaration(enumitem_declaration::Class, is_private);
	declaration->is_abstract = is_abstract;
	declaration->name = read_name("a class name");
	declaration->generics = read_generics();
	if (read_optional(":"))
	{
		do
		{
			declaration->bases.push_back(read_type());
		} while (read_optional(","));
	}

	read_members(*declaration);
	add_declaration(module, std::move(declaration));
}

void parser::read_abstract(moduleinfo& module, bool is_private)
{
	read_class(module, is_private);
}

void parser::read_interface(moduleinfo& module, bool is_private)
{
	move_next();
	declaration_ptr declaration = make_declaration(enumitem_declaration::Interface, is_private);
	declaration->name = read_name("an interface name");
	declaration->generics = read_generics();
	read_expected("{");

	while (!is_at("}") && !is_finished())
	{
		read_expected("fn");
		function_ptr function = read_function(false);
		function->is_abstract = true;
		read_statement_end();
		declaration->methods.push_back(std::move(function));
	}

	read_expected("}");
	add_declaration(module, std::move(declaration));
}

void parser::read_enum(moduleinfo& module, bool is_private)
{
	move_next();
	declaration_ptr declaration = make_declaration(enumitem_declaration::Enum, is_private);
	declaration->name = read_name("an enum name");
	declaration->generics = read_generics();
	if (read_optional(":"))
	{
		declaration->type = read_type();
	}

	read_expected("{");

	while (!is_at("}") && !is_finished())
	{
		if (is_at("fn") || priv::relevant_access.contains(get_token().text) || is_at("static") || is_at("mut"))
		{
			bool is_static = false;
			bool is_mutating = false;

			while (!is_at("fn") && !is_finished())
			{
				std::string word = move_next().text;
				is_static = is_static || word == "static";
				is_mutating = is_mutating || word == "mut";
			}

			read_expected("fn");
			function_ptr function = read_function(true);
			function->is_static = is_static;
			function->is_mutating = is_mutating;
			declaration->methods.push_back(std::move(function));

			continue;
		}

		variantsyntaxinfo variant;
		variant.span = get_token().span;
		variant.name = read_name("a variant name");
		bool is_variadic = false;
		if (is_at("("))
		{
			variant.payload = read_parameters(is_variadic, true);
		}

		if (read_optional("="))
		{
			variant.value = read_expression();
		}

		read_optional(",");
		declaration->variants.push_back(std::move(variant));
	}

	read_expected("}");
	add_declaration(module, std::move(declaration));
}

void parser::read_constant(moduleinfo& module, bool is_private)
{
	move_next();
	declaration_ptr declaration = make_declaration(enumitem_declaration::Constant, is_private);
	declaration->name = read_name("a constant name");
	if (read_optional(":"))
	{
		declaration->type = read_type();
	}

	read_expected("=");
	declaration->value = read_expression();
	read_statement_end();
	add_declaration(module, std::move(declaration));
}

void parser::read_global(moduleinfo& module, bool is_private)
{
	move_next();
	declaration_ptr declaration = make_declaration(enumitem_declaration::Global, is_private);
	declaration->is_mutable = true;
	declaration->name = read_name("a variable name");
	if (read_optional(":"))
	{
		declaration->type = read_type();
	}

	if (read_optional("="))
	{
		declaration->value = read_expression();
	}

	if (!declaration->type && !declaration->value)
	{
		add_failure(declaration->span, "a global variable needs a type or a value");
	}

	read_statement_end();
	add_declaration(module, std::move(declaration));
}

void parser::read_alias(moduleinfo& module, bool is_private)
{
	move_next();
	declaration_ptr declaration = make_declaration(enumitem_declaration::Alias, is_private);
	declaration->name = read_name("a type name");
	read_expected("=");
	declaration->type = read_type();
	read_statement_end();
	add_declaration(module, std::move(declaration));
}

void parser::read_extension(moduleinfo& module, bool is_private)
{
	move_next();
	declaration_ptr declaration = make_declaration(enumitem_declaration::Extension, is_private);
	declaration->generics = read_generics();
	declaration->type = read_type();
	read_members(*declaration);
	add_declaration(module, std::move(declaration));
}

void parser::read_test(moduleinfo& module, bool is_private)
{
	move_next();
	declaration_ptr declaration = make_declaration(enumitem_declaration::Test, is_private);
	if (get_token().kind != enumitem_token::String)
	{
		add_failure(get_token().span, "a test needs a name in quotes");
	}

	declaration->name = move_next().text;
	declaration->function = std::make_unique<functioninfo>();
	declaration->function->name = std::format("test {}", declaration->name);
	declaration->function->span = declaration->span;
	declaration->function->body = read_block();
	add_declaration(module, std::move(declaration));
}

void parser::read_when_declaration(moduleinfo& module, bool is_private)
{
	move_next();
	bool is_active = read_condition();
	moduleinfo ignored;
	moduleinfo& first = is_active ? module : ignored;
	read_expected("{");

	while (!is_at("}") && !is_finished())
	{
		read_declaration(first);
	}

	read_expected("}");
	if (!read_optional("else"))
	{
		return;
	}

	moduleinfo& second = is_active ? ignored : module;
	if (is_at("when"))
	{
		read_when_declaration(second, is_private);

		return;
	}

	read_expected("{");

	while (!is_at("}") && !is_finished())
	{
		read_declaration(second);
	}

	read_expected("}");
}

bool parser::read_condition()
{
	bool value = read_condition_term();

	while (is_at("&&") || is_at("||"))
	{
		bool is_and = move_next().text == "&&";
		bool other = read_condition_term();
		value = is_and ? value && other : value || other;
	}

	return value;
}

bool parser::read_condition_term()
{
	if (read_optional("!"))
	{
		return !read_condition_term();
	}

	return conditions.contains(read_name("a build condition such as 'kernel' or 'release'"));
}

void parser::read_members(declarationinfo& declaration)
{
	read_expected("{");

	while (!is_at("}") && !is_finished())
	{
		functioninfo modifiers;

		while (get_token().kind == enumitem_token::Keyword && !is_at("fn"))
		{
			std::string word = move_next().text;
			const std::unordered_map<std::string_view, enumitem_access>::const_iterator access = priv::relevant_access.find(word);
			const std::unordered_map<std::string_view, bool functioninfo::*>::const_iterator modifier = priv::relevant_modifiers.find(word);
			if (access != priv::relevant_access.end())
			{
				modifiers.access = access->second;
			}
			else if (modifier != priv::relevant_modifiers.end())
			{
				modifiers.*modifier->second = true;
			}
			else
			{
				add_failure(get_token().span, std::format("'{}' cannot start a member", word));
			}
		}

		bool is_constructor = is_at("init") && is_at("(", 1);
		bool is_destructor = is_at("drop") && is_at("{", 1);
		if (is_destructor)
		{
			function_ptr function = std::make_unique<functioninfo>();
			function->span = get_token().span;
			function->name = move_next().text;
			function->is_mutating = true;
			function->body = read_block();
			declaration.methods.push_back(std::move(function));

			continue;
		}

		if (is_constructor || read_optional("fn"))
		{
			function_ptr function = read_function(!modifiers.is_abstract);
			function->access = modifiers.access;
			function->is_static = modifiers.is_static;
			function->is_virtual = modifiers.is_virtual || modifiers.is_abstract;
			function->is_override = modifiers.is_override;
			function->is_abstract = modifiers.is_abstract;
			function->is_mutating = modifiers.is_mutating || is_constructor;
			if (modifiers.is_abstract)
			{
				read_statement_end();
			}

			declaration.methods.push_back(std::move(function));

			continue;
		}

		fieldsyntaxinfo field;
		field.span = get_token().span;
		field.access = modifiers.access;
		field.name = read_name("a field, 'fn', 'init' or 'drop'");
		read_expected(":");
		field.type = read_type();
		if (read_optional("="))
		{
			field.fallback = read_expression();
		}

		read_optional(",");
		if (!has_failed && !is_statement_end())
		{
			read_statement_end();
		}

		read_optional(";");
		declaration.fields.push_back(std::move(field));
	}

	read_expected("}");
}

std::vector<std::string> parser::read_generics()
{
	std::vector<std::string> generics;
	if (!read_optional("<"))
	{
		return generics;
	}

	do
	{
		generics.push_back(read_name("a type parameter"));
	} while (read_optional(","));
	read_expected(">");

	return generics;
}

function_ptr parser::read_function(bool is_body_required)
{
	function_ptr function = std::make_unique<functioninfo>();
	function->span = get_token().span;
	if (is_at("op") && !is_at("(", 1))
	{
		move_next();
		std::string symbol = move_next().text;
		if (symbol == "[")
		{
			read_expected("]");
		}

		if (!priv::relevant_operators.contains(symbol) && symbol != "view")
		{
			add_failure(function->span, std::format("operator '{}' cannot be overloaded", symbol));
		}

		function->name = "op " + symbol;
	}
	else
	{
		function->name = read_name("a function name");
	}

	function->generics = read_generics();
	function->parameters = read_parameters(function->is_variadic, true);
	if (function->name == "init" && read_optional(":"))
	{
		if (!is_at("super"))
		{
			add_failure(get_token().span, "expected 'super(...)' after ':'");
		}

		function->base_call = make_expression(enumitem_expression::Call, move_next().span);
		read_expected("(");
		function->base_call->items.push_back(nullptr);
		read_arguments(*function->base_call, ")");
	}

	if (read_optional("->"))
	{
		function->returns = read_type();
	}

	if (is_body_required)
	{
		function->body = read_function_body();
	}

	return function;
}

std::vector<parameterinfo> parser::read_parameters(bool& is_variadic, bool is_type_required)
{
	std::vector<parameterinfo> parameters;
	read_expected("(");

	while (!is_at(")") && !is_finished())
	{
		if (read_optional("..."))
		{
			is_variadic = true;

			break;
		}

		parameterinfo parameter;
		if (read_optional("mut"))
		{
			parameter.mode = enumitem_mode::Mutable;
		}
		else if (is_at("own") && get_token(1).kind == enumitem_token::Identifier)
		{
			move_next();
			parameter.mode = enumitem_mode::Own;
		}

		parameter.span = get_token().span;
		parameter.name = read_name("a parameter name");
		if (is_type_required || is_at(":"))
		{
			read_expected(":");
			parameter.type = read_type();
		}

		if (read_optional("="))
		{
			parameter.fallback = read_expression();
		}

		parameters.push_back(std::move(parameter));
		if (!read_optional(","))
		{
			break;
		}
	}

	read_expected(")");

	return parameters;
}

block_ptr parser::read_function_body()
{
	if (read_optional("=>"))
	{
		return make_return_block(read_expression());
	}

	return read_block();
}

block_ptr parser::make_return_block(expression_ptr value)
{
	block_ptr block = std::make_unique<blockinfo>();
	block->start = value->span;
	block->end = value->span;
	statement_ptr statement = std::make_unique<statementinfo>();
	statement->kind = enumitem_statement::Return;
	statement->is_mutable = true;
	statement->span = value->span;
	statement->items.push_back(std::move(value));
	block->statements.push_back(std::move(statement));

	return block;
}

typesyntax_ptr parser::make_type(enumitem_typesyntax kind, const spaninfo& span)
{
	typesyntax_ptr type = std::make_unique<typesyntaxinfo>();
	type->kind = kind;
	type->span = span;

	return type;
}

typesyntax_ptr parser::read_type()
{
	typesyntax_ptr type = read_type_base();

	while (is_at("?") && !get_token().has_newline_before)
	{
		typesyntax_ptr wrapped = make_type(enumitem_typesyntax::Optional, move_next().span);
		wrapped->arguments.push_back(std::move(type));
		type = std::move(wrapped);
	}

	return type;
}

typesyntax_ptr parser::read_type_base()
{
	spaninfo span = get_token().span;
	if (read_optional("*"))
	{
		typesyntax_ptr type = make_type(enumitem_typesyntax::Pointer, span);
		type->arguments.push_back(read_type_base());

		return type;
	}

	if (is_at("ref") && !is_at(">", 1) && !is_at(",", 1))
	{
		move_next();
		typesyntax_ptr type = make_type(enumitem_typesyntax::Reference, span);
		type->arguments.push_back(read_type_base());

		return type;
	}

	if (read_optional("["))
	{
		typesyntax_ptr type = make_type(is_at("]") ? enumitem_typesyntax::Slice : enumitem_typesyntax::Array, span);
		if (!is_at("]"))
		{
			type->length = read_expression();
		}

		read_expected("]");
		type->arguments.push_back(read_type_base());

		return type;
	}

	bool is_raw = is_at("extern") && is_at("fn", 1);
	if (is_raw)
	{
		move_next();
	}

	if (read_optional("fn"))
	{
		typesyntax_ptr type = make_type(enumitem_typesyntax::Function, span);
		type->name = is_raw ? "extern" : "";
		read_expected("(");

		while (!is_at(")") && !is_finished())
		{
			enumitem_mode mode = enumitem_mode::Borrow;
			if (read_optional("mut"))
			{
				mode = enumitem_mode::Mutable;
			}
			else if (is_at("own") && !is_at(",", 1) && !is_at(")", 1))
			{
				move_next();
				mode = enumitem_mode::Own;
			}

			if (get_token().kind == enumitem_token::Identifier && is_at(":", 1))
			{
				move_next();
				move_next();
			}

			type->modes.push_back(mode);
			type->arguments.push_back(read_type());
			if (!read_optional(","))
			{
				break;
			}
		}

		read_expected(")");
		if (read_optional("->"))
		{
			type->arguments.push_back(read_type());
		}
		else
		{
			type->arguments.push_back(nullptr);
		}

		return type;
	}

	if (read_optional("("))
	{
		typesyntax_ptr type = read_type();
		read_expected(")");

		return type;
	}

	typesyntax_ptr type = make_type(enumitem_typesyntax::Name, span);
	type->name = read_name("a type");
	if (is_at(".") && !get_token().has_newline_before && get_token(1).kind == enumitem_token::Identifier)
	{
		move_next();
		type->qualifier = std::exchange(type->name, read_name("a type"));
	}

	if (is_at("<"))
	{
		type->arguments = read_type_arguments();
	}

	return type;
}

std::vector<typesyntax_ptr> parser::read_type_arguments()
{
	std::vector<typesyntax_ptr> arguments;
	read_expected("<");

	do
	{
		arguments.push_back(read_type());
	} while (read_optional(",") && !has_failed);
	read_expected(">");

	return arguments;
}

}
