#include "../project.hpp"
#include "build.hpp"
#include "../fflag_core.hpp"
#include "../fflag.hpp"
#include "../core.d.hpp"

#include <algorithm>
#include <format>
#include <utility>

namespace skidlang
{

namespace
{
namespace priv
{
constexpr std::int64_t pointer_size = 8;
constexpr std::string_view self_name = "self";
}
}

valueinfo emitter::add_lambda(const expressioninfo& expression, const typeinfo* expected)
{
	bool is_kept = !std::exchange(is_lambda_borrowed, false);
	const functioninfo& function = *expression.function;
	const typeinfo* target = is_core(expected, "Option") ? expected->arguments[0] : expected;
	bool is_raw = target && target->kind == enumitem_type::Function;
	bool is_callable = is_raw || (target && target->kind == enumitem_type::Closure);
	bool is_known = is_callable && target->arguments.size() == function.parameters.size();
	instanceinfo instance;
	instance.function = &function;
	instance.environment = frame.environment;

	for (std::size_t index = 0; index < function.parameters.size(); ++index)
	{
		const parameterinfo& parameter = function.parameters[index];
		if (!parameter.type && !is_known)
		{
			return add_failure(
				parameter.span, std::format("the type of '{}' is not known here, write '{}: type'", parameter.name, parameter.name));
		}

		instance.signature.types.push_back(parameter.type ? get_type(*parameter.type, frame.environment) : target->arguments[index]);
		bool is_inherited = is_known && parameter.mode == enumitem_mode::Borrow;
		instance.signature.modes.push_back(is_inherited ? target->modes[index] : parameter.mode);
		if (instance.signature.types.back()->kind == enumitem_type::Error)
		{
			return make_value(instance.signature.types.back(), "poison");
		}
	}

	const typeinfo* returns = function.returns ? get_type(*function.returns, frame.environment) : is_known ? target->returns : nullptr;
	const statementinfo* first = function.body->statements.size() == 1 ? function.body->statements[0].get() : nullptr;
	bool is_arrow = first && first->is_mutable && first->kind == enumitem_statement::Return;
	if (!returns && is_arrow)
	{
		frameinfo outer = frame;
		add_scope();

		for (std::size_t index = 0; index < function.parameters.size(); ++index)
		{
			add_local(function.parameters[index].name, instance.signature.types[index], "null", true, true);
		}

		returns = add_expression(*first->items[0]).type;
		frame = std::move(outer);
	}

	instance.signature.returns = returns ? returns : get_simple(enumitem_type::Void);
	instance.signature.has_environment = !is_raw;
	instance.symbol = std::format("@\"{}.lambda.{}\"", frame.environment.module->name, lambda_counter++);
	const typeinfo* type = get_function_type(instance.signature.types, instance.signature.modes, instance.signature.returns, is_raw);
	std::vector<valueinfo> values;
	int root = -1;

	for (const std::string& name : captures::find_names(function))
	{
		int local = find_local(name);
		if (local < 0)
		{
			continue;
		}

		if (is_raw)
		{
			return add_failure(expression.span, std::format("this lambda becomes a C function pointer and cannot use local '{}'", name));
		}

		valueinfo value = add_capture(name, expression.span);
		if (is_kept && value.type->kind != enumitem_type::Error)
		{
			bool is_object = name == priv::self_name && value.type->kind == enumitem_type::Class;
			value = is_object ? make_value(get_reference(value.type), load(value).text) : take_value(value, expression.span);
			root = is_rooted(value.type) && value.root >= 0 ? value.root : root;
		}

		if (value.type->kind == enumitem_type::Error)
		{
			return value;
		}

		const localinfo& captured = frame.locals[static_cast<std::size_t>(local)];
		instance.captures.push_back({name, value.type, 0, captured.loop_count, captured.is_mutable && !is_kept, is_kept});
		values.push_back(value);
	}

	std::string symbol = instance.symbol;
	std::string environment;
	if (!values.empty())
	{
		environment = is_kept ? add_kept_environment(values, instance.captures) : add_borrowed_environment(values);
	}

	instances.emplace(symbol, std::move(instance));
	pending.push_back(symbol);
	if (is_raw)
	{
		return make_value(type, symbol);
	}

	valueinfo closure = make_value(type, std::format("{{ ptr {}, ptr null }}", symbol));
	if (!environment.empty())
	{
		closure.text = add_value(std::format("insertvalue {{ ptr, ptr }} {{ ptr {}, ptr poison }}, ptr {}, 1", symbol, environment));
	}

	closure.is_owned = is_kept;
	closure.root = root;

	return closure;
}

valueinfo emitter::add_capture(const std::string& name, const spaninfo& span)
{
	expressioninfo expression;
	expression.kind = enumitem_expression::Name;
	expression.span = span;
	expression.text = name;

	return add_name(expression, nullptr);
}

std::string emitter::add_borrowed_environment(const std::vector<valueinfo>& values)
{
	const typeinfo* pointer = get_pointer(get_simple(enumitem_type::Void));
	std::string slot = add_slot(get_array(pointer, static_cast<std::int64_t>(values.size())));

	for (std::size_t index = 0; index < values.size(); ++index)
	{
		std::string address = add_offset(slot, static_cast<std::int64_t>(index) * priv::pointer_size);
		add_code(std::format("store ptr {}, ptr {}, align {}", values[index].text, address, priv::pointer_size));
	}

	return slot;
}

std::string emitter::add_kept_environment(const std::vector<valueinfo>& values, std::vector<captureinfo>& captures)
{
	std::int64_t size = priv::pointer_size;

	for (captureinfo& capture : captures)
	{
		std::int64_t alignment = get_alignment(capture.type);
		capture.offset = (size + alignment - 1) / alignment * alignment;
		size = capture.offset + get_size(capture.type);
	}

	std::string memory = add_core_call("heap_allocate", {make_value(get_integer(64, true), std::to_string(size))}, {}).text;
	std::string name = std::format("drop:environment:{}", lambda_counter++);
	std::string symbol = add_generated(name,
		[this, name, captures]()
		{
			add_environment_drop(name, captures);
		});
	add_code(std::format("store ptr {}, ptr {}, align {}", symbol, memory, priv::pointer_size));

	for (std::size_t index = 0; index < values.size(); ++index)
	{
		set_value(add_offset(memory, captures[index].offset), values[index]);
	}

	return memory;
}

void emitter::add_environment_drop(const std::string& symbol, const std::vector<captureinfo>& captures)
{
	set_frame({space.get_core(), {}, nullptr}, get_simple(enumitem_type::Void));

	for (std::size_t index = captures.size(); index > 0; --index)
	{
		add_drop(captures[index - 1].type, add_offset("%environment", captures[index - 1].offset));
	}

	add_core_call("heap_release", {make_value(get_pointer(get_simple(enumitem_type::Void)), "%environment")}, {});
	add_finished_function(std::format("define internal void @\"{}\"(ptr %environment) #0", strings::to_escaped(symbol)));
}

void emitter::add_captured_locals(const std::vector<captureinfo>& captures)
{
	for (std::size_t index = 0; index < captures.size(); ++index)
	{
		const captureinfo& capture = captures[index];
		std::string address = add_offset("%environment", capture.offset);
		if (!capture.is_kept)
		{
			address = add_value("load ptr, ptr " + add_offset("%environment", static_cast<std::int64_t>(index) * priv::pointer_size));
		}

		int local = add_local(capture.name, capture.type, address, capture.is_mutable, true);
		frame.locals[static_cast<std::size_t>(local)].is_captured = capture.is_kept;
		frame.locals[static_cast<std::size_t>(local)].loop_count = capture.loop_count;
	}
}

valueinfo emitter::make_closure(const typeinfo* type, const std::string& symbol)
{
	std::string name = "closure:" + symbol.substr(1);
	std::erase(name, '"');
	signatureinfo signature;
	signature.types = type->arguments;
	signature.modes = type->modes;
	signature.returns = type->returns;
	std::string thunk = add_generated(name,
		[this, name, symbol, signature]()
		{
			add_closure_thunk(name, symbol, signature);
		});
	valueinfo closure = make_value(type, std::format("{{ ptr {}, ptr null }}", thunk));
	closure.is_owned = true;

	return closure;
}

void emitter::add_closure_thunk(const std::string& symbol, const std::string& callee, signatureinfo signature)
{
	set_frame({space.get_core(), {}, nullptr}, signature.returns);
	std::string returns = get_return(signature.returns);
	std::string code = std::format("call {} {}({})", returns, callee, get_parameters(signature, true));
	if (returns == "void")
	{
		add_code(code);
		set_terminated("ret void");
	}
	else
	{
		set_terminated(std::format("ret {} {}", returns, add_value(code)));
	}

	signature.has_environment = true;
	add_finished_function(
		std::format("define internal {} @\"{}\"({}) #0", returns, strings::to_escaped(symbol), get_parameters(signature, true)));
}

void emitter::add_closure_drop()
{
	std::string environment = add_value("load ptr, ptr " + add_offset("%place", priv::pointer_size));
	std::string present = make_label("present");
	std::string end = make_label("end");
	add_branch(add_value(std::format("icmp eq ptr {}, null", environment)), end, present);
	add_label(present);
	add_code(std::format("call void {}(ptr {})", add_value("load ptr, ptr " + environment), environment));
	add_jump(end);
	add_label(end);
}

}
