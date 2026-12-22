#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <fstream>
#include <iterator>

namespace skidlang::files
{

result<std::string> read_text(const std::filesystem::path& path)
{
	std::ifstream stream(path, std::ios::binary);
	if (!stream)
	{
		return result<std::string>::make_failure("cannot read " + path.string());
	}

	std::string text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};

	return result<std::string>::make_success(std::move(text));
}

result<emptyinfo> set_text(const std::filesystem::path& path, std::string_view text)
{
	std::error_code error;
	if (path.has_parent_path())
	{
		std::filesystem::create_directories(path.parent_path(), error);
	}

	std::ofstream stream(path, std::ios::binary | std::ios::trunc);
	stream.write(text.data(), static_cast<std::streamsize>(text.size()));
	stream.close();
	if (!stream)
	{
		return result<emptyinfo>::make_failure("cannot write " + path.string());
	}

	return result<emptyinfo>::make_success({});
}

}
