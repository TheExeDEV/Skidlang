#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <format>
#include <utility>

namespace skidlang
{

namespace
{
namespace priv
{
constexpr std::string_view empty_environment = ", ptr null }";
}
}

valueinfo emitter::add_failure(const spaninfo& span, const std::string& message)
{
	output.add_error(span, message);

	return make_value(get_simple(enumitem_type::Error), "poison");
}

std::string emitter::make_name()
{
	return std::format("%v{}", frame.counter++);
}

std::string emitter::make_label(std::string_view hint)
{
	return std::format("{}.{}", hint, frame.counter++);
}

void emitter::add_code(const std::string& code)
{
	if (frame.is_terminated)
	{
		add_label(make_label("dead"));
	}

	frame.body += "\t" + code + "\n";
}

std::string emitter::add_value(const std::string& code)
{
	std::string name = make_name();
	add_code(name + " = " + code);

	return name;
}

void emitter::add_label(const std::string& label)
{
	frame.body += label + ":\n";
	frame.is_terminated = false;
}

void emitter::set_terminated(const std::string& code)
{
	add_code(code);
	frame.is_terminated = true;
}

void emitter::add_jump(const std::string& label)
{
	if (!frame.is_terminated)
	{
		set_terminated("br label %" + label);
	}
}

void emitter::add_branch(const std::string& condition, const std::string& first, const std::string& second)
{
	set_terminated(std::format("br i1 {}, label %{}, label %{}", condition, first, second));
}

std::string emitter::add_slot(const typeinfo* type)
{
	std::string name = make_name();
	frame.allocations += std::format("\t{} = alloca {}, align {}\n", name, get_storage(type), get_alignment(type));

	return name;
}

std::string emitter::add_offset(const std::string& address, std::int64_t offset)
{
	return offset == 0 ? address : add_value(std::format("getelementptr inbounds i8, ptr {}, i64 {}", address, offset));
}

void emitter::add_zero(const std::string& address, std::int64_t size)
{
	add_code(std::format("call void @llvm.memset.p0.i64(ptr {}, i8 0, i64 {}, i1 false)", address, size));
}

void emitter::add_copy(const std::string& target, const std::string& source, std::int64_t size, std::int64_t alignment)
{
	if (target == source)
	{
		return;
	}

	add_code(std::format("call void @llvm.memcpy.p0.p0.i64(ptr align {} {}, ptr align {} {}, i64 {}, i1 false)", alignment, target,
		alignment, source, size));
}

std::string emitter::get_location(const spaninfo& span)
{
	if (span.file < 0)
	{
		return "unknown";
	}

	std::string name = std::filesystem::path(output.get_source(span.file).path).filename().string();

	return std::format("{}:{}:{}", name, span.line, span.column);
}

std::size_t emitter::add_scope()
{
	frame.scopes.emplace_back();

	return frame.scopes.size() - 1;
}

void emitter::rem_scope()
{
	std::vector<cleanupinfo> cleanups = frame.scopes.back().cleanups;
	if (frame.flow.is_reachable)
	{
		for (std::size_t index = cleanups.size(); index > 0; --index)
		{
			apply_cleanup(cleanups[index - 1]);
		}
	}

	frame.scopes.pop_back();
}

void emitter::add_cleanup(std::size_t depth)
{
	std::vector<scopeinfo> scopes = frame.scopes;
	flowinfo flow = frame.flow;

	while (frame.scopes.size() > depth)
	{
		rem_scope();
	}

	frame.scopes = std::move(scopes);
	set_flow(std::move(flow));
}

void emitter::apply_cleanup(const cleanupinfo& cleanup)
{
	if (cleanup.deferred)
	{
		add_block(*cleanup.deferred);

		return;
	}

	const localinfo local = frame.locals[static_cast<std::size_t>(cleanup.local)];
	if (get_state(cleanup.local) == enumitem_state::Initialized)
	{
		add_local_drop(local);

		return;
	}

	std::string flag = add_value("load i1, ptr " + local.flag);
	std::string first = make_label("drop");
	std::string second = make_label("kept");
	add_branch(flag, first, second);
	add_label(first);
	add_local_drop(local);
	add_jump(second);
	add_label(second);
}

int emitter::add_local(const std::string& name, const typeinfo* type, const std::string& address, bool is_mutable, bool is_borrowed)
{
	int index = static_cast<int>(frame.locals.size());
	localinfo local;
	local.name = name;
	local.type = type;
	local.address = address;
	local.is_mutable = is_mutable;
	local.is_borrowed = is_borrowed;
	local.depth = frame.scopes.size();
	if (!is_borrowed && is_droppable(type))
	{
		local.flag = make_name();
		frame.allocations += std::format("\t{} = alloca i1\n", local.flag);
		frame.scopes.back().cleanups.push_back({index, nullptr});
	}

	frame.locals.push_back(local);
	frame.flow.states.resize(frame.locals.size(), enumitem_state::Initialized);
	if (!name.empty())
	{
		frame.scopes.back().names[name] = index;
	}

	set_state(index, enumitem_state::Initialized);

	return index;
}

int emitter::add_guard(const valueinfo& value)
{
	if (!value.is_owned || !is_droppable(value.type))
	{
		return -1;
	}

	std::string address = value.text;
	if (!is_memory(value.type))
	{
		address = add_slot(value.type);
		set_value(address, value);
	}

	return add_local("", value.type, address, false, false);
}

int emitter::add_memory_guard(const std::string& memory)
{
	int index = add_local("", get_pointer(get_simple(enumitem_type::Void)), memory, false, true);
	localinfo& local = frame.locals[static_cast<std::size_t>(index)];
	local.is_memory = true;
	local.flag = make_name();
	frame.allocations += std::format("\t{} = alloca i1\n", local.flag);
	frame.scopes.back().cleanups.push_back({index, nullptr});
	set_state(index, enumitem_state::Initialized);

	return index;
}

void emitter::rem_guards(const std::vector<int>& guards)
{
	for (int guard : guards)
	{
		if (guard >= 0)
		{
			set_state(guard, enumitem_state::Moved);
		}
	}
}

void emitter::add_local_drop(const localinfo& local)
{
	if (local.is_memory)
	{
		add_core_call("heap_release", {make_value(local.type, local.address)}, {});

		return;
	}

	add_drop(local.type, local.address);
}

int emitter::find_local(const std::string& name) const
{
	for (std::size_t index = frame.scopes.size(); index > frame.hidden_scopes; --index)
	{
		const std::map<std::string, int>& names = frame.scopes[index - 1].names;
		const std::map<std::string, int>::const_iterator found = names.find(name);
		if (found != names.end())
		{
			return found->second;
		}
	}

	return -1;
}

void emitter::set_state(int local, enumitem_state state)
{
	std::size_t index = static_cast<std::size_t>(local);
	frame.flow.states[index] = state;
	const std::string& flag = frame.locals[index].flag;
	if (!flag.empty())
	{
		add_code(std::format("store i1 {}, ptr {}", state == enumitem_state::Initialized, flag));
	}
}

enumitem_state emitter::get_state(int local) const
{
	return frame.flow.states[static_cast<std::size_t>(local)];
}

void emitter::set_flow(flowinfo flow)
{
	frame.flow = std::move(flow);
	frame.flow.states.resize(frame.locals.size(), enumitem_state::Moved);
}

void emitter::set_merged(const flowinfo& other)
{
	if (!other.is_reachable)
	{
		return;
	}

	if (!frame.flow.is_reachable)
	{
		set_flow(other);

		return;
	}

	for (std::size_t index = 0; index < frame.flow.states.size() && index < other.states.size(); ++index)
	{
		if (frame.flow.states[index] != other.states[index])
		{
			frame.flow.states[index] = enumitem_state::Maybe;
		}
	}
}

void emitter::check_repeat(const flowinfo& start, const spaninfo& span)
{
	if (!frame.flow.is_reachable)
	{
		return;
	}

	for (std::size_t index = 0; index < start.states.size(); ++index)
	{
		bool is_lost = start.states[index] == enumitem_state::Initialized && frame.flow.states[index] != enumitem_state::Initialized;
		if (is_lost && !frame.locals[index].name.empty())
		{
			add_failure(span, std::format("'{}' is moved in one pass of the loop and is gone in the next one", frame.locals[index].name));
		}
	}
}

void emitter::add_drop(const typeinfo* type, const std::string& address)
{
	if (is_droppable(type))
	{
		add_code(std::format("call void {}(ptr {})", get_drop_function(type), address));
	}
}

std::string emitter::get_drop_function(const typeinfo* type)
{
	return add_generated("drop:" + type->name,
		[this, type]()
		{
			add_drop_function(type);
		});
}

valueinfo emitter::make_value(const typeinfo* type, std::string text) const
{
	valueinfo value;
	value.type = type;
	value.text = std::move(text);

	return value;
}

valueinfo emitter::make_place(const typeinfo* type, std::string address, bool is_mutable) const
{
	valueinfo value = make_value(type, std::move(address));
	value.is_place = true;
	value.is_mutable = is_mutable;

	return value;
}

valueinfo emitter::make_owned(const typeinfo* type, std::string text)
{
	valueinfo value = make_value(type, std::move(text));
	value.is_place = is_memory(type);
	value.is_mutable = true;
	value.is_owned = is_droppable(type);

	return value;
}

valueinfo emitter::make_void() const
{
	return make_value(get_simple(enumitem_type::Void), {});
}

valueinfo emitter::load(const valueinfo& value)
{
	if (value.type->kind == enumitem_type::Void)
	{
		return make_void();
	}

	if (!value.is_place || is_memory(value.type))
	{
		return value;
	}

	valueinfo loaded = value;
	loaded.is_place = false;
	loaded.is_mutable = false;
	loaded.local = -1;
	loaded.is_field = false;
	std::string text = add_value(std::format("load {}, ptr {}, align {}", get_storage(value.type), value.text, get_alignment(value.type)));
	loaded.text = value.type->kind == enumitem_type::Boolean ? add_value("trunc i8 " + text + " to i1") : text;

	return loaded;
}

valueinfo emitter::get_place(const valueinfo& value)
{
	if (value.is_owned)
	{
		return get_borrowed(value);
	}

	if (value.is_place)
	{
		return value;
	}

	std::string slot = add_slot(value.type);
	set_value(slot, value);

	return make_place(value.type, slot, true);
}

valueinfo emitter::get_borrowed(const valueinfo& value)
{
	if (!value.is_owned)
	{
		return value;
	}

	bool is_empty_closure = value.type->kind == enumitem_type::Closure && !value.is_place && value.text.ends_with(priv::empty_environment);
	if (is_empty_closure)
	{
		valueinfo borrowed = value;
		borrowed.is_owned = false;

		return borrowed;
	}

	std::string address = value.text;
	if (!value.is_place)
	{
		address = add_slot(value.type);
		valueinfo stored = value;
		set_value(address, stored);
	}

	valueinfo stored = make_place(value.type, address, true);
	stored.root = add_local("", value.type, address, true, false);

	return stored;
}

valueinfo emitter::take_value(const valueinfo& value, const spaninfo& span)
{
	if (value.is_owned)
	{
		return value;
	}

	if (!is_droppable(value.type))
	{
		return load(value);
	}

	if (value.local < 0 || value.is_field)
	{
		std::string advice = "borrow it, clone it, or keep it in an optional and call 'take()'";

		return add_failure(span, std::format("cannot move '{}' out of here, {}", value.type->name, advice));
	}

	const localinfo local = frame.locals[static_cast<std::size_t>(value.local)];
	if (local.is_borrowed)
	{
		return add_failure(span, std::format("cannot move '{}', it is only borrowed here, declare it as 'own {}'", local.name, local.name));
	}

	valueinfo taken = load(value);
	taken.is_owned = true;
	taken.local = -1;
	set_state(value.local, enumitem_state::Moved);

	return taken;
}

void emitter::set_value(const std::string& address, const valueinfo& value)
{
	if (value.type->kind == enumitem_type::Error || value.type->kind == enumitem_type::Void || value.type->kind == enumitem_type::Never)
	{
		return;
	}

	if (is_memory(value.type))
	{
		add_copy(address, value.text, get_size(value.type), get_alignment(value.type));

		return;
	}

	std::string text = load(value).text;
	if (value.type->kind == enumitem_type::Boolean)
	{
		text = add_value("zext i1 " + text + " to i8");
	}

	add_code(std::format("store {} {}, ptr {}, align {}", get_storage(value.type), text, address, get_alignment(value.type)));
}

valueinfo emitter::make_option(const typeinfo* type, const valueinfo* value, const spaninfo& span)
{
	std::string slot = add_slot(type);
	const layoutinfo& layout = get_layout(type, span);
	add_code(std::format("store i32 {}, ptr {}, align {}", value ? 1 : 0, slot, layout.alignment));
	if (value)
	{
		set_value(add_offset(slot, layout.payload_offset), *value);
	}

	return make_owned(type, slot);
}

valueinfo emitter::coerce(const valueinfo& value, const typeinfo* type, const spaninfo& span, enumitem_mode mode, bool is_argument)
{
	if (value.type == type || value.type->kind == enumitem_type::Error || value.type->kind == enumitem_type::Never)
	{
		return value;
	}

	if (type->kind == enumitem_type::Error)
	{
		return make_value(type, "poison");
	}

	if (value.type->kind == enumitem_type::Null)
	{
		if (is_core(type, "Option"))
		{
			return make_option(type, nullptr, span);
		}

		if (type->kind == enumitem_type::Pointer || type->kind == enumitem_type::Function)
		{
			return make_value(type, "null");
		}

		return add_failure(span, std::format("'null' needs an optional type, write '{}?'", type->name));
	}

	std::optional<valueinfo> converted = coerce_scalar(value, type);
	if (!converted)
	{
		converted = coerce_class(value, type, span, mode);
	}

	if (!converted)
	{
		converted = coerce_view(value, type, span, is_argument);
	}

	if (converted)
	{
		return *converted;
	}

	if (is_core(type, "Option"))
	{
		valueinfo inner = take_value(coerce(value, type->arguments[0], span, enumitem_mode::Own, is_argument), span);
		if (inner.type->kind == enumitem_type::Error)
		{
			return inner;
		}

		return set_root(make_option(type, &inner, span), inner);
	}

	bool is_convertible = is_numeric(value.type) && is_numeric(type);
	std::string advice = is_convertible ? std::format(", convert it with 'as {}'", type->name) : "";

	return add_failure(span, std::format("expected '{}', found '{}'{}", type->name, value.type->name, advice));
}

std::optional<valueinfo> emitter::coerce_scalar(const valueinfo& value, const typeinfo* type)
{
	const typeinfo* source = value.type;
	if (source->kind == enumitem_type::Pointer && type->kind == enumitem_type::Pointer)
	{
		if (type->element->kind != enumitem_type::Void)
		{
			return std::nullopt;
		}

		return make_value(type, load(value).text);
	}

	if (source->kind == enumitem_type::Float && type->kind == enumitem_type::Float && type->bits > source->bits)
	{
		return make_value(type, add_value(std::format("fpext float {} to double", load(value).text)));
	}

	if (source->kind != enumitem_type::Integer || type->kind != enumitem_type::Integer || type->bits <= source->bits)
	{
		return std::nullopt;
	}

	if (source->is_signed && !type->is_signed)
	{
		return std::nullopt;
	}

	std::string_view operation = source->is_signed ? "sext" : "zext";

	return make_value(type, add_value(std::format("{} {} {} to {}", operation, get_llvm(source), load(value).text, get_llvm(type))));
}

std::optional<valueinfo> emitter::coerce_class(const valueinfo& value, const typeinfo* type, const spaninfo& span, enumitem_mode mode)
{
	bool is_reference = value.type->kind == enumitem_type::Reference;
	const typeinfo* source = is_reference ? value.type->element : value.type;
	if (source->kind != enumitem_type::Class)
	{
		return std::nullopt;
	}

	if (type->kind == enumitem_type::Reference && is_subclass(source, type->element))
	{
		valueinfo object = get_borrowed(value);

		return set_root(make_value(type, load(object).text), object);
	}

	if (is_reference && mode == enumitem_mode::Own)
	{
		return std::nullopt;
	}

	if (type->kind == enumitem_type::Class && is_subclass(source, type))
	{
		valueinfo converted = value;
		converted.type = type;
		if (is_reference)
		{
			converted.is_owned = false;
		}

		return converted;
	}

	if (type->kind != enumitem_type::Interface || !has_interface(source, type))
	{
		return std::nullopt;
	}

	valueinfo object = mode == enumitem_mode::Own ? take_value(value, span) : load(get_borrowed(value));
	if (object.type->kind == enumitem_type::Error)
	{
		return object;
	}

	std::string first = add_value(std::format("insertvalue {{ ptr, ptr }} poison, ptr {}, 0", object.text));
	valueinfo converted =
		make_value(type, add_value(std::format("insertvalue {{ ptr, ptr }} {}, ptr {}, 1", first, add_interface_table(source, type))));
	converted.is_owned = mode == enumitem_mode::Own;

	return converted;
}

std::optional<valueinfo> emitter::coerce_view(const valueinfo& value, const typeinfo* type, const spaninfo& span, bool is_argument)
{
	if (type->kind != enumitem_type::Slice && type->kind != enumitem_type::String)
	{
		return std::nullopt;
	}

	if (value.type->kind == enumitem_type::Array)
	{
		if (type->kind != enumitem_type::Slice || value.type->element != type->element)
		{
			return std::nullopt;
		}

		if (value.is_owned && !is_argument)
		{
			return add_failure(span, "this array is temporary, store it in a variable first");
		}

		std::string first = add_value(std::format("insertvalue {{ ptr, i64 }} poison, ptr {}, 0", get_place(value).text));

		return set_root(
			make_value(type, add_value(std::format("insertvalue {{ ptr, i64 }} {}, i64 {}, 1", first, value.type->length))), value);
	}

	if (value.type->kind != enumitem_type::Struct)
	{
		return std::nullopt;
	}

	std::optional<methodinfo> method = find_method(value.type, "op view");
	if (!method || get_type(*method->function->returns, method->environment) != type)
	{
		return std::nullopt;
	}

	if (value.is_owned && !is_argument)
	{
		return add_failure(span, std::format("this '{}' is temporary and dies here, store it in a variable or use '{}' as the type",
									 value.type->name, value.type->name));
	}

	return add_simple_method_call(value, *method, {}, span);
}

}
