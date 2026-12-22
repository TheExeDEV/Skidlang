#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <array>
#include <charconv>
#include <cstdlib>
#include <format>
#include <utility>

namespace skidlang
{

namespace
{
namespace priv
{
const std::set<std::string_view> relevant_keywords = {"fn", "let", "var", "const", "if", "else", "while", "loop", "for", "in", "return",
	"break", "continue", "defer", "match", "struct", "class", "interface", "enum", "extern", "new", "as", "is", "true", "false", "null",
	"mut", "static", "virtual", "override", "abstract", "private", "protected", "public"};

constexpr std::array<std::string_view, 41> relevant_symbols = {"<<=", "...", "..=", "=>", "->", "==", "!=", "<=", ">=", "&&", "||",
	"+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<", "..", "(", ")", "{", "}", "[", "]", ",", ":", ";", ".", "+", "-", "*", "/", "%",
	"&", "|", "^", "<", ">"};

constexpr std::string_view relevant_single = "=!?~@";

const std::unordered_map<char, char> relevant_escapes = {
	{'n', '\n'}, {'t', '\t'}, {'r', '\r'}, {'0', '\0'}, {'\\', '\\'}, {'"', '"'}, {'\'', '\''}, {'{', '{'}, {'}', '}'}};

const std::unordered_map<char, int> relevant_radixes = {{'x', 16}, {'b', 2}, {'o', 8}};

bool is_digit(char character);
bool is_letter(char character);
std::size_t find_format(std::string_view text);
}
}

lexer::lexer(diagnostics& output, int file, std::string_view text, int line, int column)
	: output(output), file(file), text(text), line(line), column(column)
{
}

std::vector<tokeninfo> lexer::read_tokens()
{
	std::vector<tokeninfo> tokens;

	while (true)
	{
		std::size_t start = position;
		bool has_newline = read_space();
		bool has_space = position != start;
		tokeninfo token;
		spaninfo span = get_span();
		if (position >= text.size())
		{
			token.kind = enumitem_token::End;
		}
		else if (priv::is_digit(get_character()))
		{
			token = read_number();
		}
		else if (get_character() == 'w' && get_character(1) == '"')
		{
			move_next();
			token = read_text(true);
		}
		else if (priv::is_letter(get_character()))
		{
			token = read_word();
		}
		else if (get_character() == '"')
		{
			token = read_text(false);
		}
		else if (get_character() == '`')
		{
			token = read_raw_text();
		}
		else if (get_character() == '\'')
		{
			token = read_character();
		}
		else
		{
			token = read_symbol();
		}

		token.span = span;
		token.has_newline_before = has_newline;
		token.has_space_before = has_space;
		tokens.push_back(token);
		if (token.kind == enumitem_token::End)
		{
			break;
		}
	}

	return tokens;
}

char lexer::get_character(std::size_t offset) const
{
	return position + offset < text.size() ? text[position + offset] : '\0';
}

void lexer::move_next(std::size_t count)
{
	for (std::size_t index = 0; index < count && position < text.size(); ++index)
	{
		if (text[position] == '\n')
		{
			++line;
			column = 1;
		}
		else
		{
			++column;
		}

		++position;
	}
}

bool lexer::read_space()
{
	bool has_newline = position == 0;

	while (position < text.size())
	{
		char character = get_character();
		if (character == '\n')
		{
			has_newline = true;
		}

		if (character == ' ' || character == '\t' || character == '\r' || character == '\n')
		{
			move_next();
		}
		else if (character == '/' && get_character(1) == '/')
		{
			while (position < text.size() && get_character() != '\n')
			{
				move_next();
			}
		}
		else if (character == '/' && get_character(1) == '*')
		{
			spaninfo span = get_span();

			while (position < text.size() && !(get_character() == '*' && get_character(1) == '/'))
			{
				move_next();
			}

			if (position >= text.size())
			{
				output.add_error(span, "this comment is never closed");
			}

			move_next(2);
		}
		else
		{
			break;
		}
	}

	return has_newline;
}

spaninfo lexer::get_span() const
{
	return {file, line, column};
}

tokeninfo lexer::read_number()
{
	tokeninfo token;
	token.kind = enumitem_token::Integer;
	spaninfo span = get_span();
	std::string digits;
	int radix = 10;
	const std::unordered_map<char, int>::const_iterator found = priv::relevant_radixes.find(get_character(1));
	if (get_character() == '0' && found != priv::relevant_radixes.end())
	{
		radix = found->second;
		move_next(2);
	}

	while (priv::is_digit(get_character()) || get_character() == '_' ||
		   (radix == 16 && std::isxdigit(static_cast<unsigned char>(get_character()))))
	{
		if (get_character() != '_')
		{
			digits += get_character();
		}

		move_next();
	}

	if (radix == 10 && get_character() == '.' && priv::is_digit(get_character(1)))
	{
		token.kind = enumitem_token::Float;
		digits += '.';
		move_next();

		while (priv::is_digit(get_character()) || get_character() == '_')
		{
			if (get_character() != '_')
			{
				digits += get_character();
			}

			move_next();
		}
	}

	bool has_sign = get_character(1) == '-' || get_character(1) == '+';
	if (radix == 10 && (get_character() == 'e' || get_character() == 'E') && priv::is_digit(get_character(has_sign ? 2 : 1)))
	{
		token.kind = enumitem_token::Float;
		digits += 'e';
		move_next();
		if (has_sign)
		{
			digits += get_character();
			move_next();
		}

		while (priv::is_digit(get_character()))
		{
			digits += get_character();
			move_next();
		}
	}

	token.text = digits;
	if (token.kind == enumitem_token::Float)
	{
		token.number = std::strtod(digits.c_str(), nullptr);

		return token;
	}

	std::from_chars_result parsed = std::from_chars(digits.data(), digits.data() + digits.size(), token.integer, radix);
	if (parsed.ec != std::errc() || parsed.ptr != digits.data() + digits.size())
	{
		output.add_error(span, "this number does not fit in 64 bits");
	}

	return token;
}

tokeninfo lexer::read_word()
{
	tokeninfo token;

	while (priv::is_letter(get_character()) || priv::is_digit(get_character()))
	{
		token.text += get_character();
		move_next();
	}

	token.kind = priv::relevant_keywords.contains(token.text) ? enumitem_token::Keyword : enumitem_token::Identifier;

	return token;
}

tokeninfo lexer::read_symbol()
{
	tokeninfo token;
	token.kind = enumitem_token::Symbol;

	for (std::string_view symbol : priv::relevant_symbols)
	{
		if (text.substr(position).starts_with(symbol))
		{
			token.text = symbol;
			move_next(symbol.size());

			return token;
		}
	}

	if (priv::relevant_single.find(get_character()) == std::string_view::npos)
	{
		output.add_error(get_span(), std::format("unexpected character '{}'", get_character()));
	}

	token.text = std::string(1, get_character());
	move_next();

	return token;
}

std::string lexer::read_escape()
{
	spaninfo span = get_span();
	move_next();
	char character = get_character();
	if (character == 'x' || character == 'u')
	{
		bool is_unicode = character == 'u';
		move_next();
		std::size_t limit = 2;
		if (is_unicode && get_character() == '{')
		{
			move_next();
			limit = 6;
		}

		std::string digits;

		while (digits.size() < limit && std::isxdigit(static_cast<unsigned char>(get_character())))
		{
			digits += get_character();
			move_next();
		}

		if (is_unicode && get_character() == '}')
		{
			move_next();
		}

		if (digits.empty())
		{
			output.add_error(span, "this escape needs hexadecimal digits");

			return {};
		}

		std::uint32_t code = static_cast<std::uint32_t>(std::stoul(digits, nullptr, 16));

		return is_unicode ? strings::to_utf8(code) : std::string(1, static_cast<char>(code));
	}

	const std::unordered_map<char, char>::const_iterator found = priv::relevant_escapes.find(character);
	move_next();
	if (found == priv::relevant_escapes.end())
	{
		output.add_error(span, std::format("unknown escape '\\{}'", character));

		return {};
	}

	return std::string(1, found->second);
}

tokeninfo lexer::read_text(bool is_wide)
{
	tokeninfo token;
	token.kind = is_wide ? enumitem_token::WideString : enumitem_token::String;
	spaninfo span = get_span();
	move_next();

	while (get_character() != '"')
	{
		if (position >= text.size() || get_character() == '\n')
		{
			output.add_error(span, "this string is never closed");

			return token;
		}

		if (get_character() == '\\')
		{
			token.text += read_escape();
		}
		else if (!is_wide && get_character() == '{' && get_character(1) == '{')
		{
			token.text += '{';
			move_next(2);
		}
		else if (!is_wide && get_character() == '}' && get_character(1) == '}')
		{
			token.text += '}';
			move_next(2);
		}
		else if (!is_wide && get_character() == '{')
		{
			if (!read_interpolation(token))
			{
				return token;
			}
		}
		else
		{
			token.text += get_character();
			move_next();
		}
	}

	move_next();
	if (token.kind == enumitem_token::Interpolated && !token.text.empty())
	{
		token.parts.push_back({std::exchange(token.text, {}), {}, {}});
	}

	return token;
}

bool lexer::read_interpolation(tokeninfo& token)
{
	token.kind = enumitem_token::Interpolated;
	if (!token.text.empty())
	{
		token.parts.push_back({std::exchange(token.text, {}), {}, {}});
	}

	spaninfo span = get_span();
	move_next();
	int start_line = line;
	int start_column = column;
	std::size_t start = position;
	int nesting = 1;

	while (nesting > 0)
	{
		if (position >= text.size() || get_character() == '\n')
		{
			output.add_error(span, "this '{' is never closed, write '{{' for a plain brace");

			return false;
		}

		if (get_character() == '"')
		{
			move_next();

			while (position < text.size() && get_character() != '"' && get_character() != '\n')
			{
				move_next(get_character() == '\\' ? 2 : 1);
			}
		}

		if (get_character() == '{')
		{
			++nesting;
		}

		if (get_character() == '}')
		{
			--nesting;
		}

		move_next();
	}

	std::string_view content = text.substr(start, position - start - 1);
	std::size_t separator = priv::find_format(content);
	interpolationinfo part;
	if (separator != std::string_view::npos)
	{
		part.format = content.substr(separator + 1);
		content = content.substr(0, separator);
	}

	lexer nested(output, file, content, start_line, start_column);
	part.tokens = nested.read_tokens();
	token.parts.push_back(std::move(part));

	return true;
}

tokeninfo lexer::read_raw_text()
{
	tokeninfo token;
	token.kind = enumitem_token::String;
	spaninfo span = get_span();
	move_next();

	while (position < text.size() && get_character() != '`')
	{
		if (get_character() != '\r')
		{
			token.text += get_character();
		}

		move_next();
	}

	if (position >= text.size())
	{
		output.add_error(span, "this raw string is never closed");
	}

	move_next();

	return token;
}

tokeninfo lexer::read_character()
{
	tokeninfo token;
	token.kind = enumitem_token::Integer;
	spaninfo span = get_span();
	move_next();
	std::string content;

	while (position < text.size() && get_character() != '\'' && get_character() != '\n')
	{
		if (get_character() == '\\')
		{
			content += read_escape();
		}
		else
		{
			content += get_character();
			move_next();
		}
	}

	if (get_character() != '\'')
	{
		output.add_error(span, "this character is never closed");
	}

	move_next();
	std::vector<std::uint16_t> wide = strings::to_wide(content);
	if (content.size() == 1)
	{
		token.integer = static_cast<unsigned char>(content[0]);
	}
	else if (wide.size() == 1)
	{
		token.integer = wide[0];
	}
	else
	{
		output.add_error(span, "a character literal holds exactly one character");
	}

	token.text = std::to_string(token.integer);

	return token;
}

namespace
{
namespace priv
{
bool is_digit(char character)
{
	return character >= '0' && character <= '9';
}

bool is_letter(char character)
{
	return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || character == '_';
}

std::size_t find_format(std::string_view text)
{
	int nesting = 0;
	bool is_quoted = false;

	for (std::size_t index = 0; index < text.size(); ++index)
	{
		char character = text[index];
		if (character == '"')
		{
			is_quoted = !is_quoted;
		}

		if (is_quoted)
		{
			continue;
		}

		if (character == '(' || character == '[' || character == '{')
		{
			++nesting;
		}

		if (character == ')' || character == ']' || character == '}')
		{
			--nesting;
		}

		if (character == ':' && nesting == 0)
		{
			return index;
		}
	}

	return std::string_view::npos;
}
}
}

}
