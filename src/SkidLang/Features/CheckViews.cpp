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
const std::set<enumitem_type> relevant_views = {
	enumitem_type::Slice, enumitem_type::String, enumitem_type::Pointer, enumitem_type::Reference};
}
}

bool emitter::is_view(const typeinfo* type) const
{
	if (is_core(type, "Option"))
	{
		return is_view(type->arguments[0]);
	}

	return priv::relevant_views.contains(type->kind);
}

bool emitter::is_rooted(const typeinfo* type) const
{
	return type->kind == enumitem_type::Closure || is_view(type);
}

valueinfo emitter::set_root(valueinfo value, const valueinfo& source)
{
	bool is_source = is_view(source.type) || source.type->kind == enumitem_type::Array || is_droppable(source.type);
	if (is_source && is_view(value.type))
	{
		value.root = source.root;
	}

	return value;
}

bool emitter::check_view(const valueinfo& value, std::size_t depth, const spaninfo& span)
{
	if (value.root < 0 || !is_rooted(value.type))
	{
		return true;
	}

	const localinfo& root = frame.locals[static_cast<std::size_t>(value.root)];
	if (root.depth <= depth)
	{
		return true;
	}

	std::string owner = root.name.empty() ? std::format("a temporary '{}'", root.type->name) : std::format("local '{}'", root.name);
	std::string advice =
		root.name.empty() ? "store the owner in a variable first" : "return or keep an owning type such as 'String' or 'List' instead";
	add_failure(span, std::format("this '{}' points into {} that dies here, {}", value.type->name, owner, advice));

	return false;
}

bool emitter::check_root(const localinfo& local, const spaninfo& span)
{
	if (local.root < 0 || !frame.flow.is_reachable)
	{
		return true;
	}

	const localinfo& root = frame.locals[static_cast<std::size_t>(local.root)];
	bool is_checked = root.type->kind == enumitem_type::Struct && is_droppable(root.type) && get_state(local.root) == enumitem_state::Moved;
	if (!is_checked || local.type->kind == enumitem_type::Pointer)
	{
		return true;
	}

	add_failure(span, std::format("'{}' points into '{}', which was moved away", local.name, root.name));

	return false;
}

}
