#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <chrono>
#include <cstdio>
#include <format>

namespace skidlang
{

namespace
{
namespace priv
{
constexpr std::string_view build_directory = "build";
constexpr std::string_view target_triple = "x86_64-pc-windows-msvc";
constexpr std::string_view entry_symbol = "skid_entry";
constexpr std::string_view default_processor = "x86-64-v2";
constexpr std::uint64_t hash_seed = 0xcbf29ce484222325ULL;

const std::unordered_map<enumitem_output, std::vector<std::string>> relevant_link_flags = {{enumitem_output::Executable, {}},
	{enumitem_output::Library, {"/dll"}}, {enumitem_output::Driver, {"/driver", "/subsystem:native", "/release"}}};

std::string get_fingerprint(const manifestinfo& manifest, const std::string& code);
std::string get_library_file(const std::string& library);
result<emptyinfo> invoke_tool(const std::vector<std::string>& arguments, bool is_verbose);
result<std::vector<std::string>> add_libraries(const std::filesystem::path& directory, const std::vector<externalinfo>& externals);
}
}

namespace toolchains
{

result<toolchaininfo> find_toolchain()
{
	std::optional<std::string> compiler = processes::find_program({"clang"});
	std::optional<std::string> linker = processes::find_program({"lld-link"});
	if (!compiler || !linker)
	{
		return result<toolchaininfo>::make_failure(
			std::format("{} was not found. Copy the '{}' directory of the release next to {} or install LLVM: winget install LLVM.LLVM",
				compiler ? "lld-link" : "clang", PROJECT_TOOLCHAIN_DIRECTORY, PROJECT_EXECUTABLE));
	}

	return result<toolchaininfo>::make_success({*compiler, *linker});
}

}

namespace builds
{

result<artifactinfo> make_artifact(const manifestinfo& manifest, bool is_check_only)
{
	std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
	diagnostics output;
	workspace space(output, manifest);
	result<emptyinfo> loaded = space.read_modules();
	if (!loaded.state)
	{
		return result<artifactinfo>::make_failure(output.to_text(processes::has_colors()));
	}

	emitter writer(output, space);
	result<unitinfo> unit = writer.make_unit();
	if (!unit.state)
	{
		return result<artifactinfo>::make_failure(output.to_text(processes::has_colors()));
	}

	artifactinfo artifact;
	if (is_check_only)
	{
		return result<artifactinfo>::make_success(std::move(artifact));
	}

	result<toolchaininfo> toolchain = toolchains::find_toolchain();
	if (!toolchain.state)
	{
		return result<artifactinfo>::make_failure(toolchain.message);
	}

	std::string profile = manifest.options.is_test ? "test" : manifest.options.is_release ? "release" : "debug";
	std::filesystem::path directory = manifest.root / priv::build_directory / profile;
	std::filesystem::path work = directory / "work" / manifest.name;
	artifact.path =
		directory / (manifest.name + std::string(manifest.options.is_test ? ".exe" : enum_output::get_extension(manifest.options.output)));
	std::string fingerprint = priv::get_fingerprint(manifest, unit.value.code);
	std::filesystem::path stamp = work / (manifest.name + ".stamp");
	std::error_code error;
	result<std::string> previous = files::read_text(stamp);
	if (previous.state && previous.value == fingerprint && std::filesystem::exists(artifact.path, error))
	{
		artifact.is_cached = true;

		return result<artifactinfo>::make_success(std::move(artifact));
	}

	std::filesystem::path code = work / (manifest.name + ".ll");
	std::filesystem::path object = work / (manifest.name + ".obj");
	result<emptyinfo> written = files::set_text(code, unit.value.code);
	if (!written.state)
	{
		return result<artifactinfo>::make_failure(written.message);
	}

	std::vector<std::string> compile = {toolchain.value.compiler, "-target", std::string(priv::target_triple), "-c", "-Wno-override-module",
		manifest.options.is_release ? "-O3" : "-O1", "-o", object.string(), code.string()};
	compile.push_back("-march=" + (manifest.options.cpu.empty() ? std::string(priv::default_processor) : manifest.options.cpu));
	result<emptyinfo> compiled = priv::invoke_tool(compile, manifest.options.is_verbose);
	if (!compiled.state)
	{
		return result<artifactinfo>::make_failure(compiled.message);
	}

	result<std::vector<std::string>> libraries = priv::add_libraries(work, unit.value.externals);
	if (!libraries.state)
	{
		return result<artifactinfo>::make_failure(libraries.message);
	}

	std::vector<std::string> link = {toolchain.value.linker, "/nologo", "/nodefaultlib", "/opt:ref", "/opt:icf",
		"/entry:" + std::string(priv::entry_symbol), "/out:" + artifact.path.string(), object.string()};
	const std::vector<std::string>& flags = priv::relevant_link_flags.at(manifest.options.output);
	link.insert(link.end(), flags.begin(), flags.end());
	if (manifest.options.output != enumitem_output::Driver)
	{
		link.push_back(manifest.options.is_windowed ? "/subsystem:windows" : "/subsystem:console");
	}

	link.insert(link.end(), libraries.value.begin(), libraries.value.end());

	for (const std::string& library : manifest.libraries)
	{
		link.push_back((manifest.root / library).string());
	}

	result<emptyinfo> linked = priv::invoke_tool(link, manifest.options.is_verbose);
	if (!linked.state)
	{
		return result<artifactinfo>::make_failure(linked.message);
	}
#if FFLAG_C_HEADER_EXPORT
	if (manifest.options.output == enumitem_output::Library)
	{
		result<emptyinfo> header =
			files::set_text(directory / (manifest.name + ".h"), headers::make_header(manifest.name, unit.value.exports));
		if (!header.state)
		{
			return result<artifactinfo>::make_failure(header.message);
		}
	}
#endif
	result<emptyinfo> stamped = files::set_text(stamp, fingerprint);
	if (!stamped.state)
	{
		return result<artifactinfo>::make_failure(stamped.message);
	}

	artifact.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();

	return result<artifactinfo>::make_success(std::move(artifact));
}

}

namespace
{
namespace priv
{
std::string get_fingerprint(const manifestinfo& manifest, const std::string& code)
{
	std::string options = std::format("{}:{}:{}:{}:{}", BUILD_VERSION, static_cast<int>(manifest.options.output),
		manifest.options.is_release, manifest.options.is_windowed, manifest.options.cpu);

	for (const std::string& library : manifest.libraries)
	{
		options += ":" + library;
	}

	return strings::to_hexadecimal(strings::get_hash(code, strings::get_hash(options, hash_seed)));
}

std::string get_library_file(const std::string& library)
{
	std::string name;

	for (char character : library)
	{
		bool is_plain =
			(character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || (character >= '0' && character <= '9');
		name += is_plain || character == '-' || character == '_' ? character : '_';
	}

	return name + ".lib";
}

result<emptyinfo> invoke_tool(const std::vector<std::string>& arguments, bool is_verbose)
{
	if (is_verbose)
	{
		std::string line;

		for (const std::string& argument : arguments)
		{
			line += argument + " ";
		}

		std::fprintf(stderr, "%s\n", line.c_str());
	}

	result<processinfo> process = processes::invoke_captured(arguments);
	if (!process.state)
	{
		return result<emptyinfo>::make_failure(process.message);
	}

	if (process.value.code == 0)
	{
		return result<emptyinfo>::make_success({});
	}

	return result<emptyinfo>::make_failure(std::format(
		"{} failed with code {}\n{}", std::filesystem::path(arguments[0]).filename().string(), process.value.code, process.value.output));
}

result<std::vector<std::string>> add_libraries(const std::filesystem::path& directory, const std::vector<externalinfo>& externals)
{
	std::map<std::string, std::vector<std::string>> grouped;
	std::set<std::string> known;

	for (const externalinfo& external : externals)
	{
		if (known.insert(external.symbol).second)
		{
			grouped[external.library].push_back(external.symbol);
		}
	}

	std::vector<std::string> paths;

	for (const std::pair<const std::string, std::vector<std::string>>& entry : grouped)
	{
		std::filesystem::path path = directory / get_library_file(entry.first);
		result<emptyinfo> written = files::set_text(path, importlibraries::make_library(entry.first, entry.second));
		if (!written.state)
		{
			return result<std::vector<std::string>>::make_failure(written.message);
		}

		paths.push_back(path.string());
	}

	return result<std::vector<std::string>>::make_success(std::move(paths));
}
}
}

}
