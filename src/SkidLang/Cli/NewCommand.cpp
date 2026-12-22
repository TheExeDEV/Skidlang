#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <cstdio>
#include <format>

namespace skidlang::commands
{

namespace
{
namespace priv
{
constexpr std::string_view name_mark = "@NAME@";
constexpr std::string_view default_template = "Program";

const std::map<std::string, std::string_view> relevant_templates = {{"--dll", "Library"}, {"--driver", "Driver"}, {"--web", "Web"}};
}
}

int invoke_new(const argumentsinfo& arguments)
{
	if (arguments.values.empty())
	{
		return show_failure(std::format("write a name: {} new hello", PROJECT_EXECUTABLE));
	}

	std::filesystem::path directory = arguments.values[0];
	std::string name = directory.filename().string();
	std::error_code error;
	if (std::filesystem::exists(directory, error))
	{
		return show_failure(std::format("{} already exists", directory.string()));
	}

	std::string kind(priv::default_template);

	for (const std::pair<const std::string, std::string_view>& entry : priv::relevant_templates)
	{
		if (arguments.flags.contains(entry.first))
		{
			kind = entry.second;
		}
	}

	for (const embeddedinfo& entry : embedded::get_templates())
	{
		if (!entry.name.starts_with(kind + "/"))
		{
			continue;
		}

		std::string text(entry.text);
		std::size_t position = text.find(priv::name_mark);
		if (position != std::string::npos)
		{
			text.replace(position, priv::name_mark.size(), name);
		}

		result<emptyinfo> written = files::set_text(directory / entry.name.substr(kind.size() + 1), text);
		if (!written.state)
		{
			return show_failure(written.message);
		}
	}

	std::string_view action = kind == "Library" || kind == "Driver" ? "build" : "run";
	std::printf("created %s, next: cd %s && %s %s\n", name.c_str(), directory.string().c_str(), PROJECT_EXECUTABLE, action.data());

	return 0;
}

}
