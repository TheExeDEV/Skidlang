#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <format>
#include <sstream>

namespace skidlang
{

namespace
{
namespace priv
{
constexpr std::size_t visible_limit = 20;
constexpr std::string_view color_error = "\x1b[1;31m";
constexpr std::string_view color_place = "\x1b[36m";
constexpr std::string_view color_reset = "\x1b[0m";

std::string get_line(const std::string& text, int line);
}
}

int diagnostics::add_source(std::string path, std::string text)
{
	sources.push_back({std::move(path), std::move(text)});

	return static_cast<int>(sources.size()) - 1;
}

void diagnostics::add_error(const spaninfo& span, const std::string& message)
{
	std::string key = std::format("{}:{}:{}:{}", span.file, span.line, span.column, message);
	if (known.insert(key).second)
	{
		entries.push_back({span, message});
	}
}

void diagnostics::add_note(const std::string& message)
{
	notes.push_back(message);
}

bool diagnostics::has_errors() const
{
	return !entries.empty();
}

int diagnostics::get_error_count() const
{
	return static_cast<int>(entries.size());
}

const sourceinfo& diagnostics::get_source(int file) const
{
	return sources[static_cast<std::size_t>(file)];
}

const std::vector<sourceinfo>& diagnostics::get_sources() const
{
	return sources;
}

std::string diagnostics::to_text(bool is_colored) const
{
	std::string_view error = is_colored ? priv::color_error : "";
	std::string_view place = is_colored ? priv::color_place : "";
	std::string_view reset = is_colored ? priv::color_reset : "";
	std::string output;

	for (std::size_t index = 0; index < entries.size() && index < priv::visible_limit; ++index)
	{
		const entryinfo& entry = entries[index];
		output += std::format("{}error{}: {}\n", error, reset, entry.message);
		if (entry.span.file < 0)
		{
			continue;
		}

		const sourceinfo& source = get_source(entry.span.file);
		std::string line = priv::get_line(source.text, entry.span.line);
		std::string number = std::to_string(entry.span.line);
		std::string padding(number.size(), ' ');
		std::string marker;

		for (int column = 1; column < entry.span.column && static_cast<std::size_t>(column) <= line.size(); ++column)
		{
			char character = line[static_cast<std::size_t>(column) - 1];
			if (character == '\t')
			{
				marker += '\t';
			}
			else if ((static_cast<unsigned char>(character) & 0xC0) != 0x80)
			{
				marker += ' ';
			}
		}

		output += std::format("{}  --> {}{}:{}:{}{}\n", padding, place, source.path, entry.span.line, entry.span.column, reset);
		output += std::format("{} |\n{} | {}\n{} | {}{}^{}\n", padding, number, line, padding, marker, error, reset);
	}

	if (entries.size() > priv::visible_limit)
	{
		output += std::format("... and {} more\n", entries.size() - priv::visible_limit);
	}

	for (const std::string& note : notes)
	{
		output += std::format("note: {}\n", note);
	}

	return output;
}

namespace
{
namespace priv
{
std::string get_line(const std::string& text, int line)
{
	std::istringstream stream(text);
	std::string output;

	for (int index = 0; index < line; ++index)
	{
		output.clear();
		std::getline(stream, output);
	}

	if (!output.empty() && output.back() == '\r')
	{
		output.pop_back();
	}

	return output;
}
}
}

}
