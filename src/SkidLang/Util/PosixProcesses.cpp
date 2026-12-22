#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#ifndef _WIN32
#include <cstdlib>
#include <sstream>

#include <sys/wait.h>
#include <unistd.h>

namespace skidlang::processes
{

namespace
{
namespace priv
{
constexpr std::size_t buffer_size = 4096;
}
}

result<processinfo> invoke_process(const std::vector<std::string>& arguments, bool is_captured)
{
	int channel[2] = {-1, -1};
	if (is_captured && pipe(channel) != 0)
	{
		return result<processinfo>::make_failure("cannot create a pipe");
	}

	pid_t child = fork();
	if (child < 0)
	{
		return result<processinfo>::make_failure("cannot start " + arguments[0]);
	}

	if (child == 0)
	{
		std::vector<char*> values;

		for (const std::string& argument : arguments)
		{
			values.push_back(const_cast<char*>(argument.c_str()));
		}

		values.push_back(nullptr);
		if (is_captured)
		{
			dup2(channel[1], STDOUT_FILENO);
			dup2(channel[1], STDERR_FILENO);
			close(channel[0]);
			close(channel[1]);
		}

		execvp(values[0], values.data());
		_exit(127);
	}

	processinfo process;
	if (is_captured)
	{
		close(channel[1]);
		char buffer[priv::buffer_size];
		ssize_t count = 0;

		while ((count = read(channel[0], buffer, sizeof(buffer))) > 0)
		{
			process.output.append(buffer, static_cast<std::size_t>(count));
		}

		close(channel[0]);
	}

	int status = 0;
	waitpid(child, &status, 0);
	process.code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);

	return result<processinfo>::make_success(std::move(process));
}

std::vector<std::string> get_directories()
{
	std::vector<std::string> directories;
	const char* path = std::getenv("PATH");
	std::istringstream stream(path ? path : "");
	std::string part;

	while (std::getline(stream, part, ':'))
	{
		directories.push_back(part);
	}

	directories.push_back("/usr/lib/llvm/bin");

	return directories;
}

std::filesystem::path get_program_directory()
{
	std::error_code error;

	return std::filesystem::read_symlink("/proc/self/exe", error).parent_path();
}

std::string get_program_name(const std::string& name)
{
	return name;
}

std::vector<std::string> get_launch_line(const std::string& path)
{
	return {"wine", path};
}

std::vector<std::string> read_console(int count, char** values)
{
	return std::vector<std::string>(values + 1, values + count);
}

bool has_colors()
{
	return isatty(STDERR_FILENO) != 0;
}

}
#endif
