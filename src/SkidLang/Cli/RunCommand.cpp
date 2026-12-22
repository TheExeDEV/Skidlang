#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

namespace skidlang::commands
{

int invoke_run(const argumentsinfo& arguments)
{
	result<manifestinfo> manifest = read_target(arguments);
	if (!manifest.state)
	{
		return show_failure(manifest.message);
	}

	if (manifest.value.options.output != enumitem_output::Executable)
	{
		return show_failure("only programs can be run, use 'build' for a dll or a driver and 'test' for a package");
	}

	result<artifactinfo> artifact = builds::make_artifact(manifest.value, false);
	if (!artifact.state)
	{
		return show_failure(artifact.message);
	}

	result<int> code = processes::invoke_attached(artifact.value.path.string(), arguments.trailing);

	return code.state ? code.value : show_failure(code.message);
}

int invoke_test(const argumentsinfo& arguments)
{
	result<manifestinfo> manifest = read_target(arguments);
	if (!manifest.state)
	{
		return show_failure(manifest.message);
	}

	manifest.value.options.is_test = true;
	manifest.value.options.output = enumitem_output::Executable;
	result<artifactinfo> artifact = builds::make_artifact(manifest.value, false);
	if (!artifact.state)
	{
		return show_failure(artifact.message);
	}

	result<int> code = processes::invoke_attached(artifact.value.path.string(), {});

	return code.state ? code.value : show_failure(code.message);
}

}
