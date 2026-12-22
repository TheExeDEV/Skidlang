#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <cstdio>

namespace skidlang::commands
{

int invoke_build(const argumentsinfo& arguments)
{
	result<manifestinfo> manifest = read_target(arguments);
	if (!manifest.state)
	{
		return show_failure(manifest.message);
	}

	return show_artifact(builds::make_artifact(manifest.value, false));
}

int invoke_check(const argumentsinfo& arguments)
{
	result<manifestinfo> manifest = read_target(arguments);
	if (!manifest.state)
	{
		return show_failure(manifest.message);
	}

	result<artifactinfo> artifact = builds::make_artifact(manifest.value, true);
	if (!artifact.state)
	{
		return show_failure(artifact.message);
	}

	std::printf("no errors\n");

	return 0;
}

int invoke_clean(const argumentsinfo& arguments)
{
	result<manifestinfo> manifest = read_target(arguments);
	if (!manifest.state)
	{
		return show_failure(manifest.message);
	}

	std::error_code error;
	std::filesystem::remove_all(manifest.value.root / "build", error);

	return error ? show_failure(error.message()) : 0;
}

}
