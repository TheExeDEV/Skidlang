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
constexpr std::size_t outlined_size = 1 << 20;

const std::unordered_map<enumitem_output, std::string_view> relevant_conditions = {{enumitem_output::Executable, "program"},
	{enumitem_output::Library, "library"}, {enumitem_output::Driver, "kernel"}, {enumitem_output::Package, "program"}};

std::filesystem::path get_source_directory(const manifestinfo& manifest);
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
	return core;
}

const moduleinfo* workspace::get_entry() const
{
	return entry;
}

const optionsinfo& workspace::get_options() const
{
	return manifest.options;
}

const declarationinfo* workspace::find_symbol(const moduleinfo& module, const std::string& name) const
{
	const std::unordered_map<std::string, const declarationinfo*>::const_iterator found = module.symbols.find(name);
	if (found != module.symbols.end())
	{
		return found->second;
	}

	const std::unordered_map<const moduleinfo*, std::unique_ptr<outline>>::const_iterator outlined = outlines.find(&module);

	return outlined == outlines.end() ? nullptr : outlined->second->find_symbol(name);
}

result<emptyinfo> workspace::read_modules()
{
	result<std::map<std::string, std::filesystem::path>> directories = manifests::read_packages(manifest);
	if (!directories.state)
	{
		output.add_error({}, directories.message);

		return result<emptyinfo>::make_failure(directories.message);
	}

	installed = std::move(directories.value);
	const packageinfo& root = packages.emplace(manifest.root.lexically_normal(), packageinfo{{}, manifest}).first->second;
	core = read_module(root, PROJECT_CORE_MODULE, {});
	entry = read_module(root, manifest.entry, {});
	std::filesystem::path directory = manifest.root / priv::source_directory;
	std::error_code error;
	if (manifest.options.is_test && std::filesystem::is_directory(directory, error))
	{
		for (const std::filesystem::directory_entry& file : std::filesystem::recursive_directory_iterator(directory, error))
		{
			if (file.path().extension() != PROJECT_SOURCE_EXTENSION)
			{
				continue;
			}

			std::filesystem::path relative = file.path().lexically_relative(directory);
			relative.replace_extension();
			std::string name;

			for (const std::filesystem::path& part : relative)
			{
				name += (name.empty() ? "" : ".") + part.string();
			}

			read_module(root, name, {});
		}
	}

	return output.has_errors() ? result<emptyinfo>::make_failure("the program has errors") : result<emptyinfo>::make_success({});
}

result<const packageinfo*> workspace::find_package(const packageinfo& owner, const dependencyinfo& dependency)
{
	const std::map<std::string, std::filesystem::path>::const_iterator known_path = installed.find(dependency.package);
	std::filesystem::path directory = known_path != installed.end() ? known_path->second : dependency.path;
	if (directory.empty())
	{
		return result<const packageinfo*>::make_failure(
			std::format("package '{}' is not installed, run 'crater install'", dependency.package));
	}

	const std::map<std::filesystem::path, packageinfo>::const_iterator found = packages.find(directory);
	if (found != packages.end())
	{
		return result<const packageinfo*>::make_success(&found->second);
	}

	result<manifestinfo> loaded = manifests::read_manifest(directory);
	if (!loaded.state)
	{
		return result<const packageinfo*>::make_failure(std::format("package '{}': {}", dependency.package, loaded.message));
	}

	std::string name = owner.name.empty() ? dependency.name : owner.name + "." + dependency.name;

	return result<const packageinfo*>::make_success(
		&packages.emplace(directory, packageinfo{std::move(name), std::move(loaded.value)}).first->second);
}

result<targetinfo> workspace::find_target(const packageinfo& owner, const std::string& name)
{
	if (name.starts_with(priv::library_prefix))
	{
		return result<targetinfo>::make_success({nullptr, name, std::format("<{}>", name)});
	}

	std::size_t split = std::min(name.find('.'), name.size());
	std::string first = name.substr(0, split);
	std::string rest = name.substr(std::min(split + 1, name.size()));
	const packageinfo* package = &owner;
	const std::vector<dependencyinfo>::const_iterator dependency =
		std::ranges::find(owner.manifest.dependencies, first, &dependencyinfo::name);
	if (dependency != owner.manifest.dependencies.end())
	{
		result<const packageinfo*> found = find_package(owner, *dependency);
		if (!found.state)
		{
			return result<targetinfo>::make_failure(found.message);
		}

		package = found.value;
	}
	else
	{
		rest = name;
	}

	std::string module = rest.empty() ? package->manifest.entry : rest;
	std::string path = module;
	std::ranges::replace(path, '.', '/');
	path += PROJECT_SOURCE_EXTENSION;
	bool is_entry = module == package->manifest.entry;
	targetinfo target;
	target.package = package;
	target.path = (priv::get_source_directory(package->manifest) / path).make_preferred().string();
	target.name = package->name.empty() ? module : is_entry ? package->name : package->name + "." + module;

	return result<targetinfo>::make_success(std::move(target));
}

result<std::string> workspace::read_source(const targetinfo& target) const
{
	if (target.package)
	{
		result<std::string> text = files::read_text(target.path);

		return text.state
				   ? text
				   : result<std::string>::make_failure(std::format("cannot find module '{}', expected it at {}", target.name, target.path));
	}

	for (const embeddedinfo& module : embedded::get_library())
	{
		if (module.name == target.name)
		{
			return result<std::string>::make_success(std::string(module.text));
		}
	}

	return result<std::string>::make_failure(std::format("the standard library has no module '{}'", target.name));
}

moduleinfo* workspace::read_module(const packageinfo& owner, const std::string& name, const spaninfo& span)
{
	result<targetinfo> target = find_target(owner, name);
	if (!target.state)
	{
		output.add_error(span, target.message);

		return nullptr;
	}

	const std::unordered_map<std::string, moduleinfo*>::const_iterator found = known.find(target.value.path);
	if (found != known.end())
	{
		return found->second;
	}

	result<std::string> source = read_source(target.value);
	if (!source.state)
	{
		output.add_error(span, source.message);
		known[target.value.path] = nullptr;

		return nullptr;
	}

	std::string unique = target.value.name;

	while (!names.insert(unique).second)
	{
		unique += "'";
	}

	int file = output.add_source(target.value.path, std::move(source.value));
	std::string text = output.get_source(file).text;
	bool is_outlined = !target.value.package && text.size() > priv::outlined_size;
	lexer scanner(output, file, is_outlined ? std::string_view() : std::string_view(text));
	parser reader(output, scanner.read_tokens());
	std::unique_ptr<moduleinfo> module = reader.read_module(std::move(unique), target.value.path, conditions);
	const packageinfo& package = target.value.package ? *target.value.package : owner;
	module->is_root = target.value.package && package.name.empty();
	moduleinfo* stored = module.get();
	known[target.value.path] = stored;
	modules.push_back(std::move(module));
	if (is_outlined)
	{
		outlines.emplace(stored, std::make_unique<outline>(output, file, std::move(text), *stored));
	}

	for (importinfo& nested : stored->imports)
	{
		nested.module = read_module(package, nested.path, nested.span);
	}

	return stored;
}

namespace
{
namespace priv
{
std::filesystem::path get_source_directory(const manifestinfo& manifest)
{
	std::error_code error;
	std::filesystem::path directory = manifest.root / source_directory;

	return std::filesystem::is_directory(directory, error) ? directory : manifest.root;
}
}
}

}
