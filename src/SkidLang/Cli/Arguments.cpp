#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <cstdio>

namespace skidlang::commands
{

argumentsinfo read_arguments(const std::vector<std::string>& values)
{
	argumentsinfo arguments;
	bool is_trailing = false;

	for (const std::string& value : values)
	{
		if (is_trailing)
		{
			arguments.trailing.push_back(value);
		}
		else if (value == "--")
		{
			is_trailing = true;
		}
		else if (value.starts_with("-"))
		{
			arguments.flags.insert(value);
		}
		else if (arguments.command.empty())
		{
			arguments.command = value;
		}
		else
		{
			arguments.values.push_back(value);
		}
	}

	return arguments;
}

result<manifestinfo> read_target(const argumentsinfo& arguments)
{
	std::filesystem::path target = arguments.values.empty() ? std::filesystem::current_path() : std::filesystem::path(arguments.values[0]);
	result<manifestinfo> manifest;
	if (target.extension() == PROJECT_SOURCE_EXTENSION)
	{
		manifest = manifests::make_script(target);
	}
	else
	{
		result<std::filesystem::path> root = manifests::find_root(target);
		if (!root.state)
		{
			return result<manifestinfo>::make_failure(root.message);
		}

		manifest = manifests::read_manifest(root.value);
	}

	if (!manifest.state)
	{
		return manifest;
	}

	optionsinfo& options = manifest.value.options;
	options.is_release = arguments.flags.contains("--release");
	options.is_verbose = arguments.flags.contains("--verbose");
	if (arguments.flags.contains("--dll"))
	{
		options.output = enumitem_output::Library;
	}

	if (arguments.flags.contains("--driver"))
	{
		options.output = enumitem_output::Driver;
	}

	return manifest;
}

int show_failure(const std::string& message)
{
	std::fprintf(stderr, "%s%s", message.c_str(), message.ends_with("\n") ? "" : "\n");

	return 1;
}

int show_artifact(const result<artifactinfo>& artifact)
{
	if (!artifact.state)
	{
		return show_failure(artifact.message);
	}

	std::string path = artifact.value.path.string();
	if (artifact.value.is_cached)
	{
		std::printf("up to date: %s\n", path.c_str());
	}
	else
	{
		std::printf("built %s in %.2fs\n", path.c_str(), artifact.value.seconds);
	}

	return 0;
}

}
