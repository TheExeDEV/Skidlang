#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <format>

namespace skidlang
{

namespace
{
namespace priv
{
constexpr std::uint64_t hash_prime = 0x100000001b3ULL;
constexpr std::uint32_t replacement_code = 0xFFFD;
constexpr std::uint32_t surrogate_offset = 0x10000;

std::uint32_t read_code(std::string_view text, std::size_t& position);
}
}

namespace strings
{

std::string to_escaped(std::string_view text)
{
	std::string output;

	for (char character : text)
	{
		unsigned char code = static_cast<unsigned char>(character);
		if (code < 0x20 || code >= 0x7F || code == '"' || code == '\\')
		{
			output += std::format("\\{:02X}", code);
		}
		else
		{
			output += character;
		}
	}

	return output;
}

std::vector<std::uint16_t> to_wide(std::string_view text)
{
	std::vector<std::uint16_t> output;
	std::size_t position = 0;

	while (position < text.size())
	{
		std::uint32_t code = priv::read_code(text, position);
		if (code < priv::surrogate_offset)
		{
			output.push_back(static_cast<std::uint16_t>(code));

			continue;
		}

		code -= priv::surrogate_offset;
		output.push_back(static_cast<std::uint16_t>(0xD800 + (code >> 10)));
		output.push_back(static_cast<std::uint16_t>(0xDC00 + (code & 0x3FF)));
	}

	return output;
}

std::string to_utf8(std::uint32_t code)
{
	std::string output;
	if (code < 0x80)
	{
		output += static_cast<char>(code);
	}
	else if (code < 0x800)
	{
		output += static_cast<char>(0xC0 | (code >> 6));
		output += static_cast<char>(0x80 | (code & 0x3F));
	}
	else if (code < priv::surrogate_offset)
	{
		output += static_cast<char>(0xE0 | (code >> 12));
		output += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
		output += static_cast<char>(0x80 | (code & 0x3F));
	}
	else
	{
		output += static_cast<char>(0xF0 | (code >> 18));
		output += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
		output += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
		output += static_cast<char>(0x80 | (code & 0x3F));
	}

	return output;
}

std::string to_hexadecimal(std::uint64_t value)
{
	return std::format("{:016x}", value);
}

std::uint64_t get_hash(std::string_view text, std::uint64_t seed)
{
	std::uint64_t hash = seed;

	for (char character : text)
	{
		hash = (hash ^ static_cast<unsigned char>(character)) * priv::hash_prime;
	}

	return hash;
}

bool is_identifier(std::string_view text)
{
	if (text.empty() || (text[0] >= '0' && text[0] <= '9'))
	{
		return false;
	}

	for (char character : text)
	{
		bool is_letter = (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || character == '_';
		bool is_digit = character >= '0' && character <= '9';
		if (!is_letter && !is_digit)
		{
			return false;
		}
	}

	return true;
}

}

namespace
{
namespace priv
{
std::uint32_t read_code(std::string_view text, std::size_t& position)
{
	unsigned char first = static_cast<unsigned char>(text[position++]);
	if (first < 0x80)
	{
		return first;
	}

	int count = first >= 0xF0 ? 3 : first >= 0xE0 ? 2 : first >= 0xC0 ? 1 : 0;
	if (count == 0 || position + count > text.size())
	{
		return replacement_code;
	}

	std::uint32_t code = first & (0x3F >> count);

	for (int index = 0; index < count; ++index)
	{
		code = (code << 6) | (static_cast<unsigned char>(text[position++]) & 0x3F);
	}

	return code;
}
}
}

}
