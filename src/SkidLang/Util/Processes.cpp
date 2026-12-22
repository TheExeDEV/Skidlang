#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

namespace skidlang::processes
{

result<processinfo> invoke_captured(const std::vector<std::string>& arguments)
{
	return invoke_process(arguments, true);
}

result<int> invoke_attached(const std::string& path, const std::vector<std::string>& arguments)
{
	std::vector<std::string> line = get_launch_line(path);
	line.insert(line.end(), arguments.begin(), arguments.end());
	result<processinfo> process = invoke_process(line, false);

	return process.state ? result<int>::make_success(process.value.code) : result<int>::make_failure(process.message);
}

std::optional<std::string> find_program(const std::vector<std::string>& names)
{
	std::vector<std::string> directories = get_directories();
	directories.insert(directories.begin(), (get_program_directory() / PROJECT_TOOLCHAIN_DIRECTORY).string());
	std::error_code error;

	for (const std::string& name : names)
	{
		for (const std::string& directory : directories)
		{
			std::filesystem::path candidate = std::filesystem::path(directory) / get_program_name(name);
			if (std::filesystem::is_regular_file(candidate, error))
			{
				return candidate.string();
			}
		}
	}

	return std::nullopt;
}

}
