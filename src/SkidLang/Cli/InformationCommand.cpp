#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <cstdio>
#include <format>

namespace skidlang::commands
{

int invoke_doctor(const argumentsinfo&)
{
	result<toolchaininfo> toolchain = toolchains::find_toolchain();
	if (!toolchain.state)
	{
		return show_failure(toolchain.message);
	}

	std::printf("compiler: %s\nlinker:   %s\neverything is ready\n", toolchain.value.compiler.c_str(), toolchain.value.linker.c_str());

	return 0;
}

int invoke_version(const argumentsinfo&)
{
	std::printf("%s %s\n", PROJECT_NAME, BUILD_VERSION);

	return 0;
}

int invoke_help(const argumentsinfo&)
{
	std::printf("%s %s\n\n"
				"  new <name> [--dll | --driver | --web | --package]\n"
				"                                          create a project\n"
				"  build [path] [--release]                build a project or a single file\n"
				"  run [path] [--release] [-- arguments]   build and run\n"
				"  test [path]                             run the 'test' blocks\n"
				"  check [path]                            look for errors without building\n"
				"  clean [path]                            delete build files\n"
				"  doctor                                  show the compiler and the linker in use\n"
				"  version                                 show the version\n\n"
				"  --verbose shows the commands of LLVM\n",
		PROJECT_NAME, BUILD_VERSION);

	return 0;
}

}
