#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <algorithm>
#include <format>
#include <sstream>

namespace skidlang
{

namespace
{
namespace priv
{
constexpr std::string_view default_entry = "Main";

struct entryinfo
{
	std::string section;
	std::string key;
	std::string value;
};

using entry_handler = result<emptyinfo> (*)(manifestinfo&, const std::string&);

result<emptyinfo> set_name(manifestinfo& manifest, const std::string& value);
result<emptyinfo> set_version(manifestinfo& manifest, const std::string& value);
result<emptyinfo> set_entry(manifestinfo& manifest, const std::string& value);
result<emptyinfo> set_output(manifestinfo& manifest, const std::string& value);
result<emptyinfo> set_windowed(manifestinfo& manifest, const std::string& value);
result<emptyinfo> set_checked(manifestinfo& manifest, const std::string& value);
result<emptyinfo> set_processor(manifestinfo& manifest, const std::string& value);
result<emptyinfo> set_libraries(manifestinfo& manifest, const std::string& value);

const std::unordered_map<std::string_view, entry_handler> relevant_entries = {{"package.name", set_name}, {"package.version", set_version},
	{"package.entry", set_entry}, {"package.type", set_output}, {"build.windowed", set_windowed}, {"build.bounds_checks", set_checked},
	{"build.cpu", set_processor}, {"build.libraries", set_libraries}};

std::string get_trimmed(std::string_view text);
result<std::string> to_text(std::string_view value);
result<bool> to_boolean(std::string_view value);
result<std::vector<entryinfo>> read_entries(const std::string& text);
result<dependencyinfo> read_dependency(const manifestinfo& manifest, const entryinfo& entry);
}
}

namespace manifests
{

result<std::filesystem::path> find_root(const std::filesystem::path& start)
{
	std::error_code error;
	std::filesystem::path current = std::filesystem::absolute(start, error);

	while (true)
	{
		if (std::filesystem::exists(current / PROJECT_MANIFEST, error))
		{
			return result<std::filesystem::path>::make_success(current);
		}

		if (!current.has_parent_path() || current.parent_path() == current)
		{
			break;
		}

		current = current.parent_path();
	}

	return result<std::filesystem::path>::make_failure(
		std::format("no {} here or above, create a project with '{} new name'", PROJECT_MANIFEST, PROJECT_EXECUTABLE));
}

result<manifestinfo> read_manifest(const std::filesystem::path& directory)
{
	result<std::string> text = files::read_text(directory / PROJECT_MANIFEST);
	if (!text.state)
	{
		return result<manifestinfo>::make_failure(text.message);
	}

	result<std::vector<priv::entryinfo>> entries = priv::read_entries(text.value);
	if (!entries.state)
	{
		return result<manifestinfo>::make_failure(std::format("{}: {}", PROJECT_MANIFEST, entries.message));
	}

	manifestinfo manifest;
	manifest.root = directory;
	manifest.entry = priv::default_entry;

	for (const priv::entryinfo& entry : entries.value)
	{
		if (entry.section == "dependencies")
		{
			result<dependencyinfo> dependency = priv::read_dependency(manifest, entry);
			if (!dependency.state)
			{
				return result<manifestinfo>::make_failure(dependency.message);
			}

			manifest.dependencies.push_back(std::move(dependency.value));

			continue;
		}

		std::string name = entry.section + "." + entry.key;
		const std::unordered_map<std::string_view, priv::entry_handler>::const_iterator handler = priv::relevant_entries.find(name);
		if (handler == priv::relevant_entries.end())
		{
			return result<manifestinfo>::make_failure(std::format("{}: unknown setting '{}'", PROJECT_MANIFEST, name));
		}

		result<emptyinfo> applied = handler->second(manifest, entry.value);
		if (!applied.state)
		{
			return result<manifestinfo>::make_failure(std::format("{}: {}: {}", PROJECT_MANIFEST, name, applied.message));
		}
	}

	if (manifest.name.empty())
	{
		return result<manifestinfo>::make_failure(std::format("{}: 'package.name' is missing", PROJECT_MANIFEST));
	}

	return result<manifestinfo>::make_success(std::move(manifest));
}

result<manifestinfo> make_script(const std::filesystem::path& file)
{
	std::error_code error;
	if (!std::filesystem::exists(file, error))
	{
		return result<manifestinfo>::make_failure("cannot find " + file.string());
	}

	manifestinfo manifest;
	manifest.root = std::filesystem::absolute(file, error).parent_path();
	manifest.name = file.stem().string();
	manifest.entry = manifest.name;

	return result<manifestinfo>::make_success(std::move(manifest));
}

}

namespace
{
namespace priv
{
std::string get_trimmed(std::string_view text)
{
	std::size_t start = text.find_first_not_of(" \t\r");
	if (start == std::string_view::npos)
	{
		return {};
	}

	return std::string(text.substr(start, text.find_last_not_of(" \t\r") - start + 1));
}

result<std::string> to_text(std::string_view value)
{
	bool is_quoted = value.size() >= 2 && (value.front() == '"' || value.front() == '\'') && value.back() == value.front();
	if (!is_quoted)
	{
		return result<std::string>::make_failure("expected text in quotes");
	}

	std::string output;
	std::string_view content = value.substr(1, value.size() - 2);

	for (std::size_t index = 0; index < content.size(); ++index)
	{
		bool is_escape = value.front() == '"' && content[index] == '\\' && index + 1 < content.size();
		if (is_escape)
		{
			++index;
		}

		output += content[index];
	}

	return result<std::string>::make_success(std::move(output));
}

result<bool> to_boolean(std::string_view value)
{
	if (value != "true" && value != "false")
	{
		return result<bool>::make_failure("expected true or false");
	}

	return result<bool>::make_success(value == "true");
}

result<std::vector<entryinfo>> read_entries(const std::string& text)
{
	std::vector<entryinfo> entries;
	std::istringstream stream(text);
	std::string line;
	std::string section;
	int number = 0;

	while (std::getline(stream, line))
	{
		++number;
		bool is_quoted = false;

		for (std::size_t index = 0; index < line.size(); ++index)
		{
			if (line[index] == '"')
			{
				is_quoted = !is_quoted;
			}

			if (line[index] == '#' && !is_quoted)
			{
				line.resize(index);
			}
		}

		std::string content = get_trimmed(line);
		if (content.empty())
		{
			continue;
		}

		if (content.front() == '[' && content.back() == ']')
		{
			section = get_trimmed(std::string_view(content).substr(1, content.size() - 2));

			continue;
		}

		std::size_t split = content.find('=');
		if (split == std::string::npos)
		{
			return result<std::vector<entryinfo>>::make_failure(std::format("line {} is not 'key = value'", number));
		}

		entries.push_back(
			{section, get_trimmed(std::string_view(content).substr(0, split)), get_trimmed(std::string_view(content).substr(split + 1))});
	}

	return result<std::vector<entryinfo>>::make_success(std::move(entries));
}

result<dependencyinfo> read_dependency(const manifestinfo& manifest, const entryinfo& entry)
{
	std::string value = entry.value;
	if (value.starts_with("{") && value.ends_with("}"))
	{
		std::string inner = get_trimmed(std::string_view(value).substr(1, value.size() - 2));
		std::size_t split = inner.find('=');
		if (split == std::string::npos || get_trimmed(std::string_view(inner).substr(0, split)) != "path")
		{
			return result<dependencyinfo>::make_failure(std::format("dependency '{}' needs {{ path = \"...\" }}", entry.key));
		}

		value = get_trimmed(std::string_view(inner).substr(split + 1));
	}

	result<std::string> path = to_text(value);
	if (!path.state)
	{
		return result<dependencyinfo>::make_failure(std::format("dependency '{}': {}", entry.key, path.message));
	}

	std::error_code error;
	std::filesystem::path directory = manifest.root / path.value;
	if (!std::filesystem::exists(directory / PROJECT_MANIFEST, error))
	{
		return result<dependencyinfo>::make_failure(
			std::format("dependency '{}': no {} in {}", entry.key, PROJECT_MANIFEST, directory.string()));
	}

	return result<dependencyinfo>::make_success({entry.key, directory});
}

result<emptyinfo> set_field(std::string& field, const std::string& value)
{
	result<std::string> text = to_text(value);
	if (!text.state)
	{
		return result<emptyinfo>::make_failure(text.message);
	}

	field = std::move(text.value);

	return result<emptyinfo>::make_success({});
}

result<emptyinfo> set_flag(bool& field, const std::string& value)
{
	result<bool> flag = to_boolean(value);
	if (!flag.state)
	{
		return result<emptyinfo>::make_failure(flag.message);
	}

	field = flag.value;

	return result<emptyinfo>::make_success({});
}

result<emptyinfo> set_name(manifestinfo& manifest, const std::string& value)
{
	return set_field(manifest.name, value);
}

result<emptyinfo> set_version(manifestinfo& manifest, const std::string& value)
{
	return set_field(manifest.version, value);
}

result<emptyinfo> set_entry(manifestinfo& manifest, const std::string& value)
{
	return set_field(manifest.entry, value);
}

result<emptyinfo> set_output(manifestinfo& manifest, const std::string& value)
{
	std::string text;
	result<emptyinfo> read = set_field(text, value);
	if (!read.state)
	{
		return read;
	}

	std::optional<enumitem_output> output = enum_output::from_string(text);
	if (!output)
	{
		return result<emptyinfo>::make_failure("expected \"exe\", \"dll\" or \"driver\"");
	}

	manifest.options.output = *output;

	return result<emptyinfo>::make_success({});
}

result<emptyinfo> set_windowed(manifestinfo& manifest, const std::string& value)
{
	return set_flag(manifest.options.is_windowed, value);
}

result<emptyinfo> set_checked(manifestinfo& manifest, const std::string& value)
{
	return set_flag(manifest.options.is_bounds_checked, value);
}

result<emptyinfo> set_processor(manifestinfo& manifest, const std::string& value)
{
	return set_field(manifest.options.cpu, value);
}

result<emptyinfo> set_libraries(manifestinfo& manifest, const std::string& value)
{
	if (!value.starts_with("[") || !value.ends_with("]"))
	{
		return result<emptyinfo>::make_failure("expected a list such as [\"foo.lib\"]");
	}

	std::istringstream stream(value.substr(1, value.size() - 2));
	std::string part;

	while (std::getline(stream, part, ','))
	{
		std::string item = get_trimmed(part);
		if (item.empty())
		{
			continue;
		}

		result<std::string> text = to_text(item);
		if (!text.state)
		{
			return result<emptyinfo>::make_failure(text.message);
		}

		manifest.libraries.push_back(std::move(text.value));
	}

	return result<emptyinfo>::make_success({});
}
}
}

}
