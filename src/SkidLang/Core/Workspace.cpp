#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <algorithm>
#include <format>

namespace skidlang
{

namespace
{
namespace priv
{
constexpr std::string_view source_directory = "src";
constexpr std::string_view library_prefix = "Std.";

const std::unordered_map<enumitem_output, std::string_view> relevant_conditions = {
	{enumitem_output::Executable, "program"}, {enumitem_output::Library, "library"}, {enumitem_output::Driver, "kernel"}};
}
}

workspace::workspace(diagnostics& output, const manifestinfo& manifest) : output(output), manifest(manifest)
{
	conditions.insert(std::string(priv::relevant_conditions.at(manifest.options.output)));
	conditions.insert(manifest.options.is_release ? "release" : "debug");
	conditions.insert("windows");
	if (manifest.options.is_test)
	{
		conditions.insert("test");
	}
}

const std::vector<std::unique_ptr<moduleinfo>>& workspace::get_modules() const
{
	return modules;
}

const moduleinfo* workspace::get_core() const
{
	return known.at(PROJECT_CORE_MODULE);
}

const moduleinfo* workspace::get_entry() const
{
	return known.at(manifest.entry);
}

const optionsinfo& workspace::get_options() const
{
	return manifest.options;
}

result<emptyinfo> workspace::read_modules()
{
	read_module(PROJECT_CORE_MODULE, {}, false);
	read_module(manifest.entry, {}, true);
	std::filesystem::path directory = manifest.root / priv::source_directory;
	std::error_code error;
	if (manifest.options.is_test && std::filesystem::is_directory(directory, error))
	{
		for (const std::filesystem::directory_entry& entry : std::filesystem::recursive_directory_iterator(directory, error))
		{
			if (entry.path().extension() != PROJECT_SOURCE_EXTENSION)
			{
				continue;
			}

			std::string name;

			for (const std::filesystem::path& part : entry.path().lexically_relative(directory).replace_extension())
			{
				name += (name.empty() ? "" : ".") + part.string();
			}

			read_module(name, {}, true);
		}
	}

	return output.has_errors() ? result<emptyinfo>::make_failure("the program has errors") : result<emptyinfo>::make_success({});
}

result<sourceinfo> workspace::find_source(const std::string& name) const
{
	if (name.starts_with(priv::library_prefix))
	{
		for (const embeddedinfo& entry : embedded::get_library())
		{
			if (entry.name == name)
			{
				return result<sourceinfo>::make_success({std::format("<{}>", name), std::string(entry.text)});
			}
		}

		return result<sourceinfo>::make_failure(std::format("the standard library has no module '{}'", name));
	}

	std::filesystem::path relative;
	std::filesystem::path root = manifest.root / priv::source_directory;
	std::size_t start = 0;

	while (start <= name.size())
	{
		std::size_t end = std::min(name.find('.', start), name.size());
		std::string part = name.substr(start, end - start);
		bool is_first = start == 0;
		start = end + 1;
		const std::vector<dependencyinfo>::const_iterator dependency = std::ranges::find_if(manifest.dependencies,
			[&](const dependencyinfo& entry)
			{
				return entry.name == part;
			});
		if (is_first && dependency != manifest.dependencies.end())
		{
			root = dependency->path / priv::source_directory;
		}
		else
		{
			relative /= part;
		}
	}

	std::error_code error;
	if (!std::filesystem::is_directory(root, error))
	{
		root = manifest.root;
	}

	std::filesystem::path path = root / relative;
	path += PROJECT_SOURCE_EXTENSION;
	result<std::string> text = files::read_text(path);
	if (!text.state)
	{
		return result<sourceinfo>::make_failure(std::format("cannot find module '{}', expected it at {}", name, path.string()));
	}

	return result<sourceinfo>::make_success({path.string(), std::move(text.value)});
}

moduleinfo* workspace::read_module(const std::string& name, const spaninfo& span, bool is_root)
{
	const std::unordered_map<std::string, moduleinfo*>::const_iterator found = known.find(name);
	if (found != known.end())
	{
		return found->second;
	}

	result<sourceinfo> source = find_source(name);
	if (!source.state)
	{
		output.add_error(span, source.message);
		known[name] = nullptr;

		return nullptr;
	}

	int file = output.add_source(source.value.path, std::move(source.value.text));
	std::string text = output.get_source(file).text;
	lexer scanner(output, file, text);
	parser reader(output, scanner.read_tokens());
	std::unique_ptr<moduleinfo> module = reader.read_module(name, source.value.path, conditions);
	module->is_root = is_root;
	moduleinfo* stored = module.get();
	known[name] = stored;
	modules.push_back(std::move(module));

	for (importinfo& entry : stored->imports)
	{
		bool is_nested_root = is_root && !entry.path.starts_with(priv::library_prefix);
		entry.module = read_module(entry.path, entry.span, is_nested_root);
	}

	return stored;
}

}
