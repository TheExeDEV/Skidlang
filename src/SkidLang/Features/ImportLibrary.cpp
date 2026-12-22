#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <format>

namespace skidlang::importlibraries
{

namespace
{
namespace priv
{
constexpr std::uint16_t machine_x64 = 0x8664;
constexpr std::uint16_t import_signature = 0xFFFF;
constexpr std::uint16_t name_type = 1 << 2;
constexpr std::size_t header_size = 60;
constexpr std::string_view archive_magic = "!<arch>\n";
constexpr std::string_view import_prefix = "__imp_";

void add_number(std::string& output, std::uint64_t value, int size, bool is_big_endian = false);
void add_member(std::string& output, std::string_view name, const std::string& content);
std::string make_import(const std::string& library, const std::string& symbol);
}
}

std::string make_library(const std::string& library, const std::vector<std::string>& symbols)
{
	std::vector<std::string> members;
	std::string names;

	for (const std::string& symbol : symbols)
	{
		members.push_back(priv::make_import(library, symbol));
		names += symbol + '\0' + std::string(priv::import_prefix) + symbol + '\0';
	}

	std::size_t index_size = 4 + symbols.size() * 8 + names.size();
	std::size_t offset = priv::archive_magic.size() + priv::header_size + index_size + index_size % 2;
	std::string index;
	priv::add_number(index, symbols.size() * 2, 4, true);

	for (const std::string& member : members)
	{
		priv::add_number(index, offset, 4, true);
		priv::add_number(index, offset, 4, true);
		offset += priv::header_size + member.size() + member.size() % 2;
	}

	index += names;
	std::string output(priv::archive_magic);
	priv::add_member(output, "/", index);

	for (const std::string& member : members)
	{
		priv::add_member(output, "import.obj/", member);
	}

	return output;
}

namespace
{
namespace priv
{
void add_number(std::string& output, std::uint64_t value, int size, bool is_big_endian)
{
	for (int index = 0; index < size; ++index)
	{
		int shift = 8 * (is_big_endian ? size - 1 - index : index);
		output += static_cast<char>((value >> shift) & 0xFF);
	}
}

void add_member(std::string& output, std::string_view name, const std::string& content)
{
	output += std::format("{:<16}{:<12}{:<6}{:<6}{:<8}{:<10}`\n", name, 0, 0, 0, 644, content.size());
	output += content;
	if (content.size() % 2 != 0)
	{
		output += '\n';
	}
}

std::string make_import(const std::string& library, const std::string& symbol)
{
	std::string names = symbol + '\0' + library + '\0';
	std::string output;
	add_number(output, 0, 2);
	add_number(output, import_signature, 2);
	add_number(output, 0, 2);
	add_number(output, machine_x64, 2);
	add_number(output, 0, 4);
	add_number(output, names.size(), 4);
	add_number(output, 0, 2);
	add_number(output, name_type, 2);

	return output + names;
}
}
}

}
