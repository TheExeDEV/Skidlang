#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <format>

namespace skidlang::headers
{

namespace
{
namespace priv
{
std::string to_c_type(const typeinfo* type, enumitem_mode mode);
}
}

std::string make_header(const std::string& name, const std::vector<exportinfo>& exports)
{
	std::string output = "#pragma once\n\n#include <stdbool.h>\n#include <stdint.h>\n\n#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n";

	for (const exportinfo& entry : exports)
	{
		std::string parameters;

		for (std::size_t index = 0; index < entry.names.size(); ++index)
		{
			parameters += std::format("{}{} {}", index > 0 ? ", " : "",
				priv::to_c_type(entry.signature.types[index], entry.signature.modes[index]), entry.names[index]);
		}

		output += std::format("__declspec(dllimport) {} {}({});\n", priv::to_c_type(entry.signature.returns, enumitem_mode::Borrow),
			entry.symbol, parameters.empty() ? "void" : parameters);
	}

	return output + std::format("\n#ifdef __cplusplus\n}}\n#endif\n\n#pragma comment(lib, \"{}.lib\")\n", name);
}

namespace
{
namespace priv
{
std::string to_c_type(const typeinfo* type, enumitem_mode mode)
{
	std::string text = "void*";
	if (type->kind == enumitem_type::Void)
	{
		text = "void";
	}

	if (type->kind == enumitem_type::Boolean)
	{
		text = "bool";
	}

	if (type->kind == enumitem_type::Integer)
	{
		text = std::format("{}int{}_t", type->is_signed ? "" : "u", type->bits);
	}

	if (type->kind == enumitem_type::Float)
	{
		text = type->bits == 32 ? "float" : "double";
	}

	if (type->kind == enumitem_type::Pointer)
	{
		text = to_c_type(type->element, enumitem_mode::Borrow) + "*";
	}

	return mode == enumitem_mode::Mutable ? text + "*" : text;
}
}
}

}
