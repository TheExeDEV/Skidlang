#include "project.hpp"
#include "build.hpp"
#include "fflag_core.hpp"
#include "fflag.hpp"
#include "core.d.hpp"

#include <cstdio>

namespace skidlang
{

namespace
{
namespace priv
{
const std::unordered_map<std::string_view, commands::handler> relevant_commands = {{"new", commands::invoke_new},
	{"build", commands::invoke_build}, {"run", commands::invoke_run}, {"test", commands::invoke_test}, {"check", commands::invoke_check},
	{"clean", commands::invoke_clean}, {"doctor", commands::invoke_doctor}, {"version", commands::invoke_version},
	{"help", commands::invoke_help}, {"", commands::invoke_help}};
}
}

int invoke_program(const std::vector<std::string>& values)
{
	argumentsinfo arguments = commands::read_arguments(values);
	const std::unordered_map<std::string_view, commands::handler>::const_iterator command = priv::relevant_commands.find(arguments.command);
	if (command != priv::relevant_commands.end())
	{
		return command->second(arguments);
	}

	std::fprintf(stderr, "unknown command '%s', try '%s help'\n", arguments.command.c_str(), PROJECT_EXECUTABLE);

	return 1;
}

}

int main(int count, char** values)
{
	return skidlang::invoke_program(skidlang::processes::read_console(count, values));
}
