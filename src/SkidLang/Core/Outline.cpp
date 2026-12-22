#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"

#include "../core.d.hpp"

#include <algorithm>

namespace skidlang
{

namespace
{
namespace priv
{
constexpr std::string_view external_keyword = "extern";
constexpr std::string_view function_start = "\tfn ";

bool is_letter(char character);
std::string_view get_word(std::string_view line, std::size_t index);
std::string_view get_quoted(std::string_view line);
}
}

outline::outline(diagnostics& output, int file, std::string text, moduleinfo& module)
	: output(output), file(file), text(std::move(text)), module(module)
{
	add_entries();
}

const declarationinfo* outline::find_symbol(const std::string& name)
{
	const std::unordered_map<std::string_view, outlineinfo>::const_iterator found = entries.find(name);
	if (found == entries.end())
	{
		return nullptr;
	}

	const outlineinfo entry = found->second;
	entries.erase(found);
	lexer scanner(output, file, entry.text, entry.line, entry.column);
	parser reader(output, scanner.read_tokens());
	reader.read_symbol(module, std::string(entry.library));
	const std::unordered_map<std::string, const declarationinfo*>::const_iterator symbol = module.symbols.find(name);

	return symbol == module.symbols.end() ? nullptr : symbol->second;
}

void outline::add_entries()
{
	entries.reserve(static_cast<std::size_t>(std::ranges::count(text, '\n')));
	std::string_view rest = text;
	std::string_view name;
	std::string_view library;
	std::size_t start = 0;
	int start_line = 0;
	int line = 1;

	for (std::size_t position = 0; position < rest.size(); ++line)
	{
		std::size_t end = std::min(rest.find('\n', position), rest.size());
		std::string_view content = rest.substr(position, end - position);
		if (!content.empty() && priv::is_letter(content.front()))
		{
			if (!name.empty())
			{
				entries.emplace(name, outlineinfo{rest.substr(start, position - start), {}, start_line, 1});
			}

			bool is_external = content.starts_with(priv::external_keyword);
			library = is_external ? priv::get_quoted(content) : std::string_view();
			name = is_external ? std::string_view() : priv::get_word(content, content.find(' ') + 1);
			start = position;
			start_line = line;
		}
		else if (!library.empty() && content.starts_with(priv::function_start))
		{
			entries.emplace(priv::get_word(content, priv::function_start.size()), outlineinfo{content.substr(1), library, line, 2});
		}

		position = end + 1;
	}

	if (!name.empty())
	{
		entries.emplace(name, outlineinfo{rest.substr(start), {}, start_line, 1});
	}
}

namespace
{
namespace priv
{
bool is_letter(char character)
{
	return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || character == '_';
}

std::string_view get_word(std::string_view line, std::size_t index)
{
	std::size_t end = index;

	while (end < line.size() && (is_letter(line[end]) || (line[end] >= '0' && line[end] <= '9')))
	{
		++end;
	}

	return line.substr(index, end - index);
}

std::string_view get_quoted(std::string_view line)
{
	std::size_t first = line.find('"') + 1;

	return line.substr(first, line.find('"', first) - first);
}
}
}

}
