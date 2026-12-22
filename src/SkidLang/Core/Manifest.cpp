#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <toml++/toml.hpp>

#include <algorithm>
#include <format>

namespace skidlang
{

namespace
{
namespace priv
{
constexpr std::string_view default_entry = "Main";
constexpr std::string_view default_packages = "SkidPackages";
constexpr std::string_view map_file = "packages.toml";
constexpr std::string_view path_mark = "@path:";
constexpr std::string_view name_characters = "abcdefghijklmnopqrstuvwxyz0123456789_-";

using setting_handler = result<emptyinfo> (*)(manifestinfo&, const toml::node&);
using settings_table = std::unordered_map<std::string_view, setting_handler>;

result<emptyinfo> set_text(std::string& field, const toml::node& value);
result<emptyinfo> set_output(manifestinfo& manifest, const toml::node& value);
result<emptyinfo> set_entry(manifestinfo& manifest, const toml::node& value);
result<emptyinfo> set_name(manifestinfo& manifest, const toml::node& value);
result<emptyinfo> set_windowed(manifestinfo& manifest, const toml::node& value);
result<emptyinfo> set_checked(manifestinfo& manifest, const toml::node& value);
result<emptyinfo> set_processor(manifestinfo& manifest, const toml::node& value);
result<emptyinfo> set_libraries(manifestinfo& manifest, const toml::node& value);
result<emptyinfo> set_packages(manifestinfo& manifest, const toml::node& value);

const settings_table relevant_package_settings = {{"type", set_output}, {"entry", set_entry}};
const settings_table relevant_build_settings = {{"output", set_name}, {"windowed", set_windowed}, {"bounds_checks", set_checked},
	{"cpu", set_processor}, {"libraries", set_libraries}, {"packages", set_packages}};

std::string make_output_name(std::string_view name);
result<toml::table> read_table(const std::filesystem::path& path);
result<emptyinfo> apply_settings(
	manifestinfo& manifest, const toml::table& document, std::string_view section, const settings_table& settings, bool is_strict);
result<emptyinfo> add_dependencies(manifestinfo& manifest, const toml::table& document);
result<dependencyinfo> read_dependency(const manifestinfo& manifest, std::string name, const std::string& text);
}
}

namespace manifests
{

result<std::filesystem::path> find_manifest(const std::filesystem::path& directory)
{
	std::filesystem::path found;
	std::error_code error;

	for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(directory, error))
	{
		if (entry.path().extension() != PROJECT_MANIFEST_EXTENSION || !entry.is_regular_file(error))
		{
			continue;
		}

		if (!found.empty())
		{
			return result<std::filesystem::path>::make_failure(
				std::format("{} has more than one {} file, keep one of them", directory.string(), PROJECT_MANIFEST_EXTENSION));
		}

		found = entry.path();
	}

	return result<std::filesystem::path>::make_success(std::move(found));
}

result<std::filesystem::path> find_root(const std::filesystem::path& start)
{
	std::error_code error;
	std::filesystem::path current = std::filesystem::absolute(start, error);

	while (true)
	{
		result<std::filesystem::path> manifest = find_manifest(current);
		if (!manifest.state)
		{
			return manifest;
		}

		if (!manifest.value.empty())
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
		std::format("no {} file here or above, create a project with '{} new name'", PROJECT_MANIFEST_EXTENSION, PROJECT_EXECUTABLE));
}

result<manifestinfo> read_manifest(const std::filesystem::path& directory)
{
	result<std::filesystem::path> path = find_manifest(directory);
	if (!path.state)
	{
		return result<manifestinfo>::make_failure(path.message);
	}

	if (path.value.empty())
	{
		return result<manifestinfo>::make_failure(std::format("no {} file in {}", PROJECT_MANIFEST_EXTENSION, directory.string()));
	}

	std::string file = path.value.string();
	result<toml::table> document = priv::read_table(path.value);
	if (!document.state)
	{
		return result<manifestinfo>::make_failure(document.message);
	}

	std::optional<std::string> name = document.value["package"]["name"].value_exact<std::string>();
	bool has_type = document.value["package"]["type"].is_value();
	if (document.value.contains("workspace") && !has_type)
	{
		return result<manifestinfo>::make_failure(
			std::format("{}: this is a set of projects, choose one of them or use 'crater build'", file));
	}

	if (!name)
	{
		return result<manifestinfo>::make_failure(std::format("{}: 'name' is missing in [package]", file));
	}

	manifestinfo manifest;
	manifest.root = directory;
	manifest.name = priv::make_output_name(*name);
	manifest.entry = priv::default_entry;
	manifest.packages = directory / priv::default_packages;

	for (const result<emptyinfo>& applied :
		{priv::apply_settings(manifest, document.value, "package", priv::relevant_package_settings, false),
			priv::apply_settings(manifest, document.value, "build", priv::relevant_build_settings, true),
			priv::add_dependencies(manifest, document.value)})
	{
		if (!applied.state)
		{
			return result<manifestinfo>::make_failure(std::format("{}:{}", file, applied.message));
		}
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

result<std::map<std::string, std::filesystem::path>> read_packages(const manifestinfo& manifest)
{
	using packages_result = result<std::map<std::string, std::filesystem::path>>;

	std::map<std::string, std::filesystem::path> packages;
	std::filesystem::path path = manifest.packages / priv::map_file;
	std::error_code error;
	if (manifest.packages.empty() || !std::filesystem::exists(path, error))
	{
		return packages_result::make_success(std::move(packages));
	}

	result<toml::table> document = priv::read_table(path);
	if (!document.state)
	{
		return packages_result::make_failure(document.message + ", run 'crater install' again");
	}

	const toml::table* entries = document.value["packages"].as_table();
	if (!entries)
	{
		return packages_result::make_success(std::move(packages));
	}

	for (const auto& [name, entry] : *entries)
	{
		std::optional<std::string> directory = toml::node_view(entry)["path"].value_exact<std::string>();
		if (!directory)
		{
			return packages_result::make_failure(
				std::format("{}: '{}' has no path, run 'crater install' again", path.string(), name.str()));
		}

		packages[std::string(name.str())] = (manifest.root / *directory).lexically_normal();
	}

	return packages_result::make_success(std::move(packages));
}

std::string make_package_name(std::string_view name)
{
	std::string output;
	bool was_lower = false;

	for (char character : name)
	{
		bool is_upper = character >= 'A' && character <= 'Z';
		bool is_inner_word = is_upper && was_lower;
		was_lower = character >= 'a' && character <= 'z';
		char lower = is_upper ? static_cast<char>(character - 'A' + 'a') : character;
		bool is_known = priv::name_characters.contains(lower);
		if (is_inner_word)
		{
			output += '-';
		}

		if (is_known)
		{
			output += lower;
		}
		else if (!output.empty() && output.back() != '-')
		{
			output += '-';
		}
	}

	while (output.ends_with('-'))
	{
		output.pop_back();
	}

	return output.empty() ? "project" : output;
}

}

namespace
{
namespace priv
{
std::string make_output_name(std::string_view name)
{
	std::string output;
	bool is_start = true;

	for (char character : name.substr(name.find('/') + 1))
	{
		if (character == '-' || character == '_')
		{
			is_start = true;

			continue;
		}

		bool is_lower = character >= 'a' && character <= 'z';
		output += is_start && is_lower ? static_cast<char>(character - 'a' + 'A') : character;
		is_start = false;
	}

	return output;
}

result<toml::table> read_table(const std::filesystem::path& path)
{
	result<std::string> text = files::read_text(path);
	if (!text.state)
	{
		return result<toml::table>::make_failure(text.message);
	}

	toml::parse_result document = toml::parse(text.value);
	if (!document)
	{
		return result<toml::table>::make_failure(
			std::format("{}:{}: {}", path.string(), document.error().source().begin.line, document.error().description()));
	}

	return result<toml::table>::make_success(std::move(document).table());
}

result<emptyinfo> apply_settings(
	manifestinfo& manifest, const toml::table& document, std::string_view section, const settings_table& settings, bool is_strict)
{
	const toml::table* values = document[section].as_table();
	if (!values)
	{
		return result<emptyinfo>::make_success({});
	}

	for (const auto& [key, value] : *values)
	{
		const settings_table::const_iterator handler = settings.find(key.str());
		if (handler == settings.end() && !is_strict)
		{
			continue;
		}

		result<emptyinfo> applied =
			handler == settings.end() ? result<emptyinfo>::make_failure("there is no such setting") : handler->second(manifest, value);
		if (!applied.state)
		{
			return result<emptyinfo>::make_failure(
				std::format("{}: '{}' in [{}]: {}", key.source().begin.line, key.str(), section, applied.message));
		}
	}

	return result<emptyinfo>::make_success({});
}

result<emptyinfo> add_dependencies(manifestinfo& manifest, const toml::table& document)
{
	const toml::table* values = document["dependencies"].as_table();
	if (!values)
	{
		return result<emptyinfo>::make_success({});
	}

	for (const auto& [key, value] : *values)
	{
		std::string text;
		result<emptyinfo> read = set_text(text, value);
		result<dependencyinfo> dependency =
			read.state ? read_dependency(manifest, std::string(key.str()), text) : result<dependencyinfo>::make_failure(read.message);
		if (!dependency.state)
		{
			return result<emptyinfo>::make_failure(
				std::format("{}: '{}' in [dependencies]: {}", key.source().begin.line, key.str(), dependency.message));
		}

		manifest.dependencies.push_back(std::move(dependency.value));
	}

	return result<emptyinfo>::make_success({});
}

result<dependencyinfo> read_dependency(const manifestinfo& manifest, std::string name, const std::string& text)
{
	if (!strings::is_identifier(name))
	{
		return result<dependencyinfo>::make_failure("the name is used in 'import', so it can only have letters, digits and '_'");
	}

	std::size_t slash = text.find('/');
	std::size_t end = slash == std::string::npos ? slash : std::min(text.find_first_not_of(name_characters, slash + 1), text.size());
	std::size_t start = text.substr(0, slash).find('#') + 1;
	if (slash == std::string::npos || slash == start || end == slash + 1)
	{
		return result<dependencyinfo>::make_failure(std::format("\"{}\" is not a package, write it as \"scope/name^1\"", text));
	}

	dependencyinfo dependency;
	dependency.name = std::move(name);
	dependency.package = text.substr(start, end - start);
	std::string version = text.substr(end);
	if (version.starts_with(path_mark))
	{
		dependency.path = (manifest.root / version.substr(path_mark.size())).lexically_normal();
	}

	return result<dependencyinfo>::make_success(std::move(dependency));
}

result<emptyinfo> set_text(std::string& field, const toml::node& value)
{
	std::optional<std::string> text = value.value_exact<std::string>();
	if (!text || text->empty())
	{
		return result<emptyinfo>::make_failure("expected text in quotes");
	}

	field = *text;

	return result<emptyinfo>::make_success({});
}

result<emptyinfo> set_flag(bool& field, const toml::node& value)
{
	std::optional<bool> flag = value.value_exact<bool>();
	if (!flag)
	{
		return result<emptyinfo>::make_failure("expected true or false");
	}

	field = *flag;

	return result<emptyinfo>::make_success({});
}

result<std::vector<std::string>> read_list(const toml::node& value)
{
	const toml::array* items = value.as_array();
	if (!items)
	{
		return result<std::vector<std::string>>::make_failure("expected a list of texts in quotes");
	}

	std::vector<std::string> output;

	for (const toml::node& item : *items)
	{
		result<emptyinfo> read = set_text(output.emplace_back(), item);
		if (!read.state)
		{
			return result<std::vector<std::string>>::make_failure(read.message);
		}
	}

	return result<std::vector<std::string>>::make_success(std::move(output));
}

result<emptyinfo> set_output(manifestinfo& manifest, const toml::node& value)
{
	std::optional<enumitem_output> output = enum_output::from_string(value.value_or(std::string_view()));
	if (!output)
	{
		return result<emptyinfo>::make_failure("expected \"exe\", \"dll\", \"driver\" or \"package\"");
	}

	manifest.options.output = *output;

	return result<emptyinfo>::make_success({});
}

result<emptyinfo> set_entry(manifestinfo& manifest, const toml::node& value)
{
	return set_text(manifest.entry, value);
}

result<emptyinfo> set_name(manifestinfo& manifest, const toml::node& value)
{
	return set_text(manifest.name, value);
}

result<emptyinfo> set_windowed(manifestinfo& manifest, const toml::node& value)
{
	return set_flag(manifest.options.is_windowed, value);
}

result<emptyinfo> set_checked(manifestinfo& manifest, const toml::node& value)
{
	return set_flag(manifest.options.is_bounds_checked, value);
}

result<emptyinfo> set_processor(manifestinfo& manifest, const toml::node& value)
{
	return set_text(manifest.options.cpu, value);
}

result<emptyinfo> set_libraries(manifestinfo& manifest, const toml::node& value)
{
	result<std::vector<std::string>> libraries = read_list(value);
	manifest.libraries = std::move(libraries.value);

	return libraries.state ? result<emptyinfo>::make_success({}) : result<emptyinfo>::make_failure(libraries.message);
}

result<emptyinfo> set_packages(manifestinfo& manifest, const toml::node& value)
{
	std::string directory;
	result<emptyinfo> read = set_text(directory, value);
	manifest.packages = manifest.root / directory;

	return read;
}
}
}

}
