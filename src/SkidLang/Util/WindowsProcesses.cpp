#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#ifdef _WIN32
#include <sstream>

#include <windows.h>
#include <shellapi.h>

namespace skidlang::processes
{

namespace
{
namespace priv
{
constexpr std::size_t buffer_size = 4096;
constexpr std::size_t path_size = 32768;

std::string get_quoted(const std::string& argument);
}
}

result<processinfo> invoke_process(const std::vector<std::string>& arguments, bool is_captured)
{
	std::string text;

	for (const std::string& argument : arguments)
	{
		text += (text.empty() ? "" : " ") + priv::get_quoted(argument);
	}

	std::vector<std::uint16_t> units = strings::to_wide(text);
	std::wstring line(units.begin(), units.end());
	SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
	HANDLE reader = nullptr;
	HANDLE writer = nullptr;
	STARTUPINFOW startup{};
	startup.cb = sizeof(startup);
	if (is_captured)
	{
		if (!CreatePipe(&reader, &writer, &attributes, 0))
		{
			return result<processinfo>::make_failure("cannot create a pipe");
		}

		SetHandleInformation(reader, HANDLE_FLAG_INHERIT, 0);
		startup.dwFlags = STARTF_USESTDHANDLES;
		startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
		startup.hStdOutput = writer;
		startup.hStdError = writer;
	}

	PROCESS_INFORMATION information{};
	BOOL is_started = CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &information);
	if (writer)
	{
		CloseHandle(writer);
	}

	if (!is_started)
	{
		if (reader)
		{
			CloseHandle(reader);
		}

		return result<processinfo>::make_failure("cannot start " + arguments[0]);
	}

	processinfo process;
	if (is_captured)
	{
		char buffer[priv::buffer_size];
		DWORD count = 0;

		while (ReadFile(reader, buffer, sizeof(buffer), &count, nullptr) && count > 0)
		{
			process.output.append(buffer, count);
		}

		CloseHandle(reader);
	}

	WaitForSingleObject(information.hProcess, INFINITE);
	DWORD code = 0;
	GetExitCodeProcess(information.hProcess, &code);
	CloseHandle(information.hThread);
	CloseHandle(information.hProcess);
	process.code = static_cast<int>(code);

	return result<processinfo>::make_success(std::move(process));
}

std::vector<std::string> get_directories()
{
	std::vector<std::string> directories;
	std::vector<wchar_t> buffer(GetEnvironmentVariableW(L"PATH", nullptr, 0) + 1);
	GetEnvironmentVariableW(L"PATH", buffer.data(), static_cast<DWORD>(buffer.size()));
	std::wistringstream stream(buffer.data());
	std::wstring part;

	while (std::getline(stream, part, L';'))
	{
		directories.push_back(std::filesystem::path(part).string());
	}

	directories.push_back("C:\\Program Files\\LLVM\\bin");

	return directories;
}

std::filesystem::path get_program_directory()
{
	std::vector<wchar_t> buffer(priv::path_size);
	DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));

	return std::filesystem::path(std::wstring_view(buffer.data(), length)).parent_path();
}

std::string get_program_name(const std::string& name)
{
	return name + ".exe";
}

std::vector<std::string> get_launch_line(const std::string& path)
{
	return {path};
}

std::vector<std::string> read_console(int, char**)
{
	int count = 0;
	wchar_t** units = CommandLineToArgvW(GetCommandLineW(), &count);
	std::vector<std::string> values;

	for (int index = 1; index < count; ++index)
	{
		values.push_back(std::filesystem::path(units[index]).string());
	}

	LocalFree(units);
	SetConsoleOutputCP(CP_UTF8);

	return values;
}

bool has_colors()
{
	HANDLE console = GetStdHandle(STD_ERROR_HANDLE);
	DWORD mode = 0;

	return GetConsoleMode(console, &mode) && SetConsoleMode(console, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
}

namespace
{
namespace priv
{
std::string get_quoted(const std::string& argument)
{
	if (!argument.empty() && argument.find_first_of(" \t\"") == std::string::npos)
	{
		return argument;
	}

	std::string output = "\"";
	std::size_t slashes = 0;

	for (char character : argument)
	{
		if (character == '\\')
		{
			++slashes;

			continue;
		}

		output.append(character == '"' ? slashes * 2 + 1 : slashes, '\\');
		slashes = 0;
		output += character;
	}

	output.append(slashes * 2, '\\');

	return output + "\"";
}
}
}

}
#endif
