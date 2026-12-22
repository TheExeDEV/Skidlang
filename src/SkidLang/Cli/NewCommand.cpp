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
constexpr std::string_view default_template = "Program";

const std::map<std::string, std::string_view> relevant_templates = {
	{"--dll", "Library"}, {"--driver", "Driver"}, {"--web", "Web"}, {"--package", "Package"}};
const std::map<std::string_view, std::string_view> relevant_actions = {
	{"Program", "run"}, {"Web", "run"}, {"Library", "build"}, {"Driver", "build"}, {"Package", "test"}};

std::string make_text(std::string_view text, const std::map<std::string_view, std::string>& marks);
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

	const std::map<std::string_view, std::string> marks = {{"@NAME@", name}, {"@PACKAGE@", manifests::make_package_name(name)}};

	for (const embeddedinfo& entry : embedded::get_templates())
	{
		if (!entry.name.starts_with(kind + "/"))
		{
			continue;
		}

		result<emptyinfo> written =
			files::set_text(directory / priv::make_text(entry.name.substr(kind.size() + 1), marks), priv::make_text(entry.text, marks));
		if (!written.state)
		{
			return show_failure(written.message);
		}
	}

	std::string_view action = priv::relevant_actions.at(kind);
	std::printf("created %s, next: cd %s && %s %s\n", name.c_str(), directory.string().c_str(), PROJECT_EXECUTABLE, action.data());

	return 0;
}

namespace
{
namespace priv
{
std::string make_text(std::string_view text, const std::map<std::string_view, std::string>& marks)
{
	std::string output(text);

	for (const std::pair<const std::string_view, std::string>& mark : marks)
	{
		std::size_t position = output.find(mark.first);

		while (position != std::string::npos)
		{
			output.replace(position, mark.first.size(), mark.second);
			position = output.find(mark.first, position + mark.second.size());
		}
	}

	return output;
}
}
}

}
