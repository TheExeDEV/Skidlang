#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

namespace skidlang::enum_output
{

namespace
{
namespace priv
{
const std::unordered_map<std::string_view, enumitem_output> relevant_names = {{"exe", enumitem_output::Executable},
	{"dll", enumitem_output::Library}, {"driver", enumitem_output::Driver}, {"package", enumitem_output::Package}};

const std::unordered_map<enumitem_output, std::string_view> relevant_extensions = {{enumitem_output::Executable, ".exe"},
	{enumitem_output::Library, ".dll"}, {enumitem_output::Driver, ".sys"}, {enumitem_output::Package, ""}};
}
}

std::optional<enumitem_output> from_string(std::string_view text)
{
	const std::unordered_map<std::string_view, enumitem_output>::const_iterator found = priv::relevant_names.find(text);

	return found == priv::relevant_names.end() ? std::nullopt : std::optional(found->second);
}

std::string_view to_string(enumitem_output output)
{
	for (const std::pair<const std::string_view, enumitem_output>& entry : priv::relevant_names)
	{
		if (entry.second == output)
		{
			return entry.first;
		}
	}

	return {};
}

std::string_view get_extension(enumitem_output output)
{
	return priv::relevant_extensions.at(output);
}

}
