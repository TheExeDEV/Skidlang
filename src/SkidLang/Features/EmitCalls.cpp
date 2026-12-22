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
const std::set<std::int64_t> relevant_register_sizes = {1, 2, 4, 8};
const std::set<enumitem_declaration> relevant_owners = {
	enumitem_declaration::Struct, enumitem_declaration::Class, enumitem_declaration::Enum, enumitem_declaration::Alias};
constexpr std::int64_t first_slot = 2;
constexpr std::int64_t pointer_size = 8;

bool has_generic(
	const typesyntaxinfo& syntax, const std::vector<std::string>& generics, const std::map<std::string, const typeinfo*>& bindings);
}
}

std::optional<methodinfo> emitter::find_method(const typeinfo* type, const std::string& name, const expressioninfo* call)
{
	if (type->kind == enumitem_type::Reference)
	{
		type = type->element;
	}

	const typeinfo* current = type->declaration ? type : nullptr;
	std::optional<methodinfo> fallback;

	while (current)
	{
		const std::vector<function_ptr>& methods = current->declaration->methods;

		for (std::size_t index = 0; index < methods.size(); ++index)
		{
			const functioninfo& function = *methods[index];
			if (function.name != name)
			{
				continue;
			}

			methodinfo method{&function, current, get_environment(current), -1};
			if (current->kind == enumitem_type::Interface)
			{
				method.slot = static_cast<int>(index);
			}
			else if (current->kind == enumitem_type::Class)
			{
				const std::vector<slotinfo>& slots = get_layout(type, function.span).slots;

				for (std::size_t slot = 0; slot < slots.size(); ++slot)
				{
					bool is_same = slots[slot].name == name && slots[slot].function->parameters.size() == function.parameters.size();
					if (is_same)
					{
						method.slot = static_cast<int>(slot);
					}
				}
			}

			if (!call || is_call_compatible(function, *call))
			{
				return method;
			}

			if (!fallback)
			{
				fallback = method;
			}
		}

		current = current->kind == enumitem_type::Class && name != "init" && name != "drop"
					  ? get_layout(current, current->declaration->span).base
					  : nullptr;
	}

	return fallback ? fallback : find_extension(type, name);
}

std::optional<methodinfo> emitter::find_extension(const typeinfo* type, const std::string& name)
{
	for (const declarationinfo* extension : extensions)
	{
		const std::vector<function_ptr>::const_iterator method = std::ranges::find_if(extension->methods,
			[&](const function_ptr& entry)
			{
				return entry->name == name;
			});
		if (method == extension->methods.end())
		{
			continue;
		}

		environmentinfo environment{extension->module, {}, nullptr};
		bool is_wrapped = extension->type->kind == enumitem_typesyntax::Optional && !is_core(type, "Option");
		if (is_wrapped || (extension->type->kind == enumitem_typesyntax::Slice && type->kind != enumitem_type::Slice))
		{
			continue;
		}

		if (!set_bindings(*extension->type, type, extension->generics, environment, environment.types))
		{
			continue;
		}

		environment.owner = type;

		return methodinfo{method->get(), type, environment, -1};
	}

	return std::nullopt;
}

bool emitter::is_call_compatible(const functioninfo& function, const expressioninfo& call) const
{
	std::size_t count = call.items.size() - 1;
	if (count > function.parameters.size())
	{
		return false;
	}

	std::set<std::string> given;

	for (std::size_t index = 0; index < count; ++index)
	{
		const std::string& name = call.names[index];
		bool is_known = name.empty() || std::ranges::any_of(function.parameters,
											[&](const parameterinfo& parameter)
											{
												return parameter.name == name;
											});
		if (!is_known)
		{
			return false;
		}

		given.insert(name.empty() ? function.parameters[index].name : name);
	}

	return std::ranges::all_of(function.parameters,
		[&](const parameterinfo& parameter)
		{
			return parameter.fallback || given.contains(parameter.name);
		});
}

const functioninfo* emitter::find_core_function(const std::string& name) const
{
	const std::unordered_map<std::string, const declarationinfo*>& symbols = space.get_core()->symbols;
	const std::unordered_map<std::string, const declarationinfo*>::const_iterator found = symbols.find(name);

	return found == symbols.end() ? nullptr : found->second->function.get();
}

const moduleinfo* emitter::find_module(const std::string& alias, const moduleinfo* module) const
{
	if (!module)
	{
		return nullptr;
	}

	for (const importinfo& entry : module->imports)
	{
		if (entry.alias == alias)
		{
			return entry.module;
		}
	}

	return nullptr;
}

const declarationinfo* emitter::find_declaration(const std::string& name, const moduleinfo* module)
{
	if (!module)
	{
		return nullptr;
	}

	const declarationinfo* own = space.find_symbol(*module, name);
	if (own)
	{
		return own;
	}

	const importinfo* source = nullptr;
	const declarationinfo* imported = nullptr;

	for (const importinfo& entry : module->imports)
	{
		if (!entry.module)
		{
			continue;
		}

		const declarationinfo* found = space.find_symbol(*entry.module, name);
		if (!found || found->is_private || found == imported)
		{
			continue;
		}

		if (!imported)
		{
			source = &entry;
			imported = found;
		}
		else if (known_symbols.insert(std::format("ambiguous:{}:{}", module->name, name)).second)
		{
			add_failure(entry.span, std::format("'{}' is in both '{}' and '{}', write '{}.{}' or '{}.{}'", name, source->path, entry.path,
										source->alias, name, entry.alias, name));
		}
	}

	if (imported)
	{
		return imported;
	}

	const std::unordered_map<std::string, const declarationinfo*>& core = space.get_core()->symbols;
	const std::unordered_map<std::string, const declarationinfo*>::const_iterator found = core.find(name);

	return found != core.end() && !found->second->is_private ? found->second : nullptr;
}

const declarationinfo* emitter::find_exported(const std::string& name, const moduleinfo* module) const
{
	const declarationinfo* found = space.find_symbol(*module, name);

	return found && !found->is_private ? found : nullptr;
}

const declarationinfo* emitter::find_qualified(const expressioninfo& source)
{
	if (source.kind != enumitem_expression::Member || source.items[0]->kind != enumitem_expression::Name)
	{
		return nullptr;
	}

	const std::string& alias = source.items[0]->text;
	bool is_shadowed = find_local(alias) >= 0 || find_declaration(alias, frame.environment.module);
	const moduleinfo* module = is_shadowed ? nullptr : find_module(alias, frame.environment.module);
	const declarationinfo* declaration = module ? find_exported(source.text, module) : nullptr;

	return declaration && priv::relevant_owners.contains(declaration->kind) ? declaration : nullptr;
}

bool emitter::is_accessible(enumitem_access access, const typeinfo* owner)
{
	if (access == enumitem_access::Public || !owner)
	{
		return true;
	}

	const typeinfo* current = frame.environment.owner;
	if (!current || !current->declaration)
	{
		return false;
	}

	if (current->declaration == owner->declaration)
	{
		return true;
	}

	return access == enumitem_access::Protected && is_subclass(current, owner);
}

std::vector<const expressioninfo*> emitter::get_bound_arguments(const functioninfo& function, const expressioninfo& call)
{
	std::vector<const expressioninfo*> bound(function.parameters.size(), nullptr);
	bool has_failed = false;

	for (std::size_t index = 0; index + 1 < call.items.size(); ++index)
	{
		const std::string& name = call.names[index];
		const expressioninfo* argument = call.items[index + 1].get();
		if (name.empty() && index >= function.parameters.size())
		{
			if (!function.is_variadic)
			{
				has_failed = true;
			}

			bound.push_back(argument);

			continue;
		}

		std::size_t position = index;
		if (!name.empty())
		{
			position = static_cast<std::size_t>(std::ranges::find_if(function.parameters,
													[&](const parameterinfo& parameter)
													{
														return parameter.name == name;
													}) -
												function.parameters.begin());
			if (position == function.parameters.size())
			{
				add_failure(argument->span, std::format("'{}' has no parameter '{}'", function.name, name));

				return {};
			}
		}

		if (bound[position])
		{
			add_failure(argument->span, std::format("parameter '{}' is given twice", function.parameters[position].name));

			return {};
		}

		bound[position] = argument;
	}

	if (has_failed)
	{
		add_failure(
			call.span, std::format("'{}' takes {} arguments, found {}", function.name, function.parameters.size(), call.items.size() - 1));

		return {};
	}

	for (std::size_t index = 0; index < function.parameters.size(); ++index)
	{
		if (bound[index] || function.parameters[index].fallback)
		{
			continue;
		}

		add_failure(call.span, std::format("'{}' needs an argument for '{}'", function.name, function.parameters[index].name));

		return {};
	}

	if (bound.empty())
	{
		bound.push_back(nullptr);
	}

	return bound;
}

valueinfo emitter::add_argument(const expressioninfo& expression, const typeinfo* type, enumitem_mode mode)
{
	bool is_marked = expression.kind == enumitem_expression::MutableArgument;
	if (mode != enumitem_mode::Mutable)
	{
		if (is_marked)
		{
			return add_failure(expression.span, "this parameter is not 'mut', remove 'mut' here");
		}

		is_lambda_borrowed =
			expression.kind == enumitem_expression::Lambda && mode == enumitem_mode::Borrow && type->kind == enumitem_type::Closure;

		return add_argument_value(add_expression(expression, type), type, mode, expression.span);
	}

	valueinfo value = add_expression(is_marked ? *expression.items[0] : expression);
	if (value.type->kind == enumitem_type::Error)
	{
		return value;
	}

	if (!is_marked)
	{
		return add_failure(expression.span, "this function changes its argument, write 'mut' before it");
	}

	return add_argument_value(value, type, mode, expression.span);
}

valueinfo emitter::add_argument_value(const valueinfo& value, const typeinfo* type, enumitem_mode mode, const spaninfo& span)
{
	if (value.type->kind == enumitem_type::Error)
	{
		return value;
	}

	if (mode == enumitem_mode::Own)
	{
		return take_value(coerce(value, type, span, mode, true), span);
	}

	if (mode == enumitem_mode::Borrow)
	{
		return get_borrowed(coerce(value, type, span, mode, true));
	}

	if (value.type != type)
	{
		return add_failure(span, std::format("expected a variable of type '{}', found '{}'", type->name, value.type->name));
	}

	if (!value.is_place)
	{
		return add_failure(span, "'mut' needs a variable, a field or an element");
	}

	if (!value.is_mutable)
	{
		return add_failure(span, "this value cannot change, declare it with 'var' or 'mut'");
	}

	return get_borrowed(value);
}

std::string emitter::get_argument(const valueinfo& value, const typeinfo* type, enumitem_mode mode, bool is_external)
{
	if (mode == enumitem_mode::Mutable)
	{
		return "ptr " + value.text;
	}

	if (!is_memory(type))
	{
		return std::format("{} {}", get_parameter(type, mode, false), load(value).text);
	}

	std::string parameter = get_parameter(type, mode, false);
	if (parameter != "ptr")
	{
		return std::format(
			"{} {}", parameter, add_value(std::format("load {}, ptr {}, align {}", parameter, value.text, get_alignment(type))));
	}

	bool is_copied = !value.is_owned && !is_droppable(type) && (is_external || mode == enumitem_mode::Own);
	if (!is_copied)
	{
		return "ptr " + value.text;
	}

	std::string slot = add_slot(type);
	set_value(slot, value);

	return "ptr " + slot;
}

std::string emitter::get_receiver(const valueinfo& receiver, const typeinfo* self, bool is_mutating, const spaninfo& span)
{
	valueinfo value = get_borrowed(receiver);
	if (value.type->kind == enumitem_type::Pointer && self != value.type)
	{
		value = make_place(value.type->element, load(value).text, true);
	}

	bool is_object = value.type->kind == enumitem_type::Class || value.type->kind == enumitem_type::Reference;
	if (is_object)
	{
		return "ptr " + load(value).text;
	}

	if (is_mutating && receiver.local >= 0 && frame.locals[static_cast<std::size_t>(receiver.local)].loop_count > 0)
	{
		const std::string& name = frame.locals[static_cast<std::size_t>(receiver.local)].name;
		add_failure(span,
			std::format("'{}' is being walked over, so it cannot be changed here, collect the changes and apply them after that", name));
	}

	if (is_mutating && value.is_place && !value.is_mutable)
	{
		add_failure(span, "this method changes the value, declare the variable with 'var' or the parameter with 'mut'");
	}

	if (is_mutating || is_memory(value.type))
	{
		return "ptr " + get_place(value).text;
	}

	return std::format("{} {}", get_parameter(value.type, enumitem_mode::Borrow, false), load(value).text);
}

bool emitter::is_indirect_return(const typeinfo* type)
{
	return is_memory(type) && !priv::relevant_register_sizes.contains(get_size(type));
}

std::string emitter::get_abi_integer(const typeinfo* type)
{
	return std::format("i{}", get_size(type) * 8);
}

std::string emitter::get_return(const typeinfo* type)
{
	if (is_memory(type))
	{
		return is_indirect_return(type) ? "void" : get_abi_integer(type);
	}

	return get_llvm(type);
}

std::string emitter::get_parameter(const typeinfo* type, enumitem_mode mode, bool is_self)
{
	if (mode == enumitem_mode::Mutable)
	{
		return "ptr";
	}

	if (type->kind == enumitem_type::Boolean)
	{
		return "i1 zeroext";
	}

	if (!is_memory(type))
	{
		return get_llvm(type);
	}

	bool is_borrowed = is_self || (mode == enumitem_mode::Borrow && is_droppable(type));

	return is_borrowed || !priv::relevant_register_sizes.contains(get_size(type)) ? "ptr" : get_abi_integer(type);
}

std::string emitter::get_parameters(const signatureinfo& signature, bool is_named)
{
	std::vector<std::string> parameters;
	if (is_indirect_return(signature.returns))
	{
		parameters.push_back(std::format(
			"ptr sret([{} x i8]) align {}{}", get_size(signature.returns), get_alignment(signature.returns), is_named ? " %result" : ""));
	}

	if (signature.has_environment)
	{
		parameters.push_back(is_named ? "ptr %environment" : "ptr");
	}

	if (signature.self)
	{
		enumitem_mode mode =
			signature.is_self_mutable && signature.self->kind != enumitem_type::Class ? enumitem_mode::Mutable : enumitem_mode::Borrow;
		parameters.push_back(get_parameter(signature.self, mode, true) + (is_named ? " %self" : ""));
	}

	for (std::size_t index = 0; index < signature.types.size(); ++index)
	{
		parameters.push_back(
			get_parameter(signature.types[index], signature.modes[index], false) + (is_named ? std::format(" %p{}", index) : ""));
	}

	if (signature.is_variadic)
	{
		parameters.push_back("...");
	}

	std::string text;

	for (const std::string& parameter : parameters)
	{
		text += (text.empty() ? "" : ", ") + parameter;
	}

	return text;
}

signatureinfo emitter::get_signature(const functioninfo& function, const environmentinfo& environment, const typeinfo* self)
{
	signatureinfo signature;

	for (const parameterinfo& parameter : function.parameters)
	{
		signature.types.push_back(get_type(*parameter.type, environment));
		signature.modes.push_back(parameter.mode);
	}

	signature.returns = function.returns ? get_type(*function.returns, environment) : get_simple(enumitem_type::Void);
	signature.self = function.is_static ? nullptr : self;
	signature.is_self_mutable = function.is_mutating;
	signature.is_variadic = function.is_variadic;
	signature.is_external = function.is_external;

	return signature;
}

valueinfo emitter::add_raw_call(const std::string& callee, const signatureinfo& signature, std::vector<std::string> arguments)
{
	const typeinfo* returns = signature.returns;
	if (returns->kind == enumitem_type::Error)
	{
		return make_value(returns, "poison");
	}

	bool is_indirect = is_indirect_return(returns);
	std::string slot = is_memory(returns) ? add_slot(returns) : "";
	if (is_indirect)
	{
		arguments.insert(
			arguments.begin(), std::format("ptr sret([{} x i8]) align {} {}", get_size(returns), get_alignment(returns), slot));
	}

	std::string text;

	for (const std::string& argument : arguments)
	{
		text += (text.empty() ? "" : ", ") + argument;
	}

	std::string type = get_return(returns);
	if (signature.is_variadic)
	{
		type += std::format(" ({})", get_parameters(signature, false));
	}

	std::string code = std::format("call {} {}({})", type, callee, text);
	if (returns->kind == enumitem_type::Never)
	{
		add_code(code);
		set_terminated("unreachable");
		frame.flow.is_reachable = false;

		return make_value(returns, "poison");
	}

	if (returns->kind == enumitem_type::Void || is_indirect)
	{
		add_code(code);

		return is_indirect ? make_owned(returns, slot) : make_void();
	}

	std::string name = add_value(code);
	if (!is_memory(returns))
	{
		return make_owned(returns, name);
	}

	add_code(std::format("store {} {}, ptr {}, align {}", type, name, slot, get_alignment(returns)));

	return make_owned(returns, slot);
}

valueinfo emitter::add_core_call(const std::string& name, const std::vector<valueinfo>& values, const spaninfo& span)
{
	const functioninfo* function = find_core_function(name);
	if (!function)
	{
		return add_failure(span, std::format("the core library has no function '{}'", name));
	}

	environmentinfo environment{space.get_core(), {}, nullptr};
	signatureinfo signature = get_signature(*function, environment, nullptr);
	std::vector<std::string> arguments;

	for (std::size_t index = 0; index < values.size(); ++index)
	{
		valueinfo value = add_argument_value(values[index], signature.types[index], signature.modes[index], span);
		if (value.type->kind == enumitem_type::Error)
		{
			return value;
		}

		arguments.push_back(get_argument(value, signature.types[index], signature.modes[index], false));
	}

	return add_raw_call(
		add_instance(*function, environment, nullptr, std::string(PROJECT_CORE_MODULE) + "." + name), signature, std::move(arguments));
}

valueinfo emitter::add_simple_method_call(
	const valueinfo& receiver, const methodinfo& method, const std::vector<valueinfo>& values, const spaninfo& span)
{
	signatureinfo signature = get_signature(*method.function, method.environment, method.owner);
	std::vector<std::string> arguments = {get_receiver(receiver, method.owner, method.function->is_mutating, span)};

	for (std::size_t index = 0; index < values.size(); ++index)
	{
		valueinfo value = add_argument_value(values[index], signature.types[index], signature.modes[index], span);
		if (value.type->kind == enumitem_type::Error)
		{
			return value;
		}

		arguments.push_back(get_argument(value, signature.types[index], signature.modes[index], false));
	}

	std::string name = std::format(
		"{}.{}.{}/{}", method.environment.module->name, method.owner->name, method.function->name, method.function->parameters.size());

	return set_root(
		add_raw_call(add_instance(*method.function, method.environment, method.owner, name), signature, std::move(arguments)), receiver);
}

valueinfo emitter::add_function_call(const functioninfo& function, environmentinfo environment, const typeinfo* self,
	const std::string& name, const expressioninfo& call, const std::vector<typesyntax_ptr>& types, const std::optional<valueinfo>& receiver,
	int slot, const typeinfo* expected)
{
	const typeinfo* error = get_simple(enumitem_type::Error);
	std::vector<const expressioninfo*> bound = get_bound_arguments(function, call);
	if (bound.empty())
	{
		return make_value(error, "poison");
	}

	if (types.size() > function.generics.size())
	{
		return add_failure(call.span, std::format("'{}' takes {} type arguments", function.name, function.generics.size()));
	}

	for (std::size_t index = 0; index < types.size(); ++index)
	{
		environment.types[function.generics[index]] = get_type(*types[index], frame.environment);
	}

	std::map<std::string, const typeinfo*>& bindings = environment.types;
	std::vector<valueinfo> values(function.parameters.size());
	std::optional<valueinfo> object = receiver;
	std::vector<int> guards;
	bool has_failed = false;
	if (object && object->is_owned && !values.empty())
	{
		object = get_borrowed(*object);
	}

	for (std::size_t index = 0; index < function.parameters.size(); ++index)
	{
		const parameterinfo& parameter = function.parameters[index];
		const expressioninfo* argument = bound[index];
		if (!argument)
		{
			environmentinfo outer = std::exchange(frame.environment, environment);
			std::size_t hidden = std::exchange(frame.hidden_scopes, frame.scopes.size());
			values[index] = add_argument(*parameter.fallback, get_type(*parameter.type, environment), parameter.mode);
			frame.environment = std::move(outer);
			frame.hidden_scopes = hidden;

			continue;
		}

		if (priv::has_generic(*parameter.type, function.generics, bindings))
		{
			const expressioninfo& source = argument->kind == enumitem_expression::MutableArgument ? *argument->items[0] : *argument;
			const typeinfo* hint = nullptr;
			if (source.kind == enumitem_expression::Lambda && parameter.type->kind == enumitem_typesyntax::Function)
			{
				std::vector<const typeinfo*> parts;

				for (std::size_t part = 0; part + 1 < parameter.type->arguments.size(); ++part)
				{
					bool is_open = priv::has_generic(*parameter.type->arguments[part], function.generics, bindings);
					if (!is_open)
					{
						parts.push_back(get_type(*parameter.type->arguments[part], environment));
					}
				}

				if (parts.size() + 1 == parameter.type->arguments.size())
				{
					hint = get_function_type(parts, parameter.type->modes, nullptr, !parameter.type->name.empty());
				}
			}

			is_lambda_borrowed = source.kind == enumitem_expression::Lambda && parameter.mode == enumitem_mode::Borrow && hint;
			valueinfo value = add_expression(source, hint);
			if (value.type->kind == enumitem_type::Error)
			{
				has_failed = true;

				continue;
			}

			set_bindings(*parameter.type, value.type, function.generics, environment, bindings);
			if (priv::has_generic(*parameter.type, function.generics, bindings))
			{
				add_failure(
					argument->span, std::format("cannot tell the type parameters of '{}' from '{}'", function.name, value.type->name));
				has_failed = true;

				continue;
			}

			values[index] = add_argument_value(value, get_type(*parameter.type, environment), parameter.mode, argument->span);
		}
		else
		{
			values[index] = add_argument(*argument, get_type(*parameter.type, environment), parameter.mode);
		}

		has_failed = has_failed || values[index].type->kind == enumitem_type::Error;
		if (!has_failed && index + 1 < values.size())
		{
			guards.push_back(add_guard(values[index]));
		}
	}

	rem_guards(guards);

	if (has_failed)
	{
		return make_value(error, "poison");
	}

	if (expected && function.returns && priv::has_generic(*function.returns, function.generics, bindings))
	{
		set_bindings(*function.returns, expected, function.generics, environment, bindings);
	}

	std::string full = name;

	for (std::size_t index = 0; index < function.generics.size(); ++index)
	{
		const std::map<std::string, const typeinfo*>::const_iterator found = bindings.find(function.generics[index]);
		if (found == bindings.end())
		{
			return add_failure(call.span,
				std::format("cannot tell type '{}' of '{}', write '{}<...>(...)'", function.generics[index], function.name, function.name));
		}

		if (found->second->kind == enumitem_type::Error)
		{
			return make_value(error, "poison");
		}

		full += (index == 0 ? "<" : ", ") + found->second->name + (index + 1 == function.generics.size() ? ">" : "");
	}

	signatureinfo signature = get_signature(function, environment, self);
	std::vector<std::string> arguments;
	std::string callee;
	if (object && signature.self)
	{
		if (object->type->kind == enumitem_type::Interface)
		{
			std::string fat = load(get_borrowed(*object)).text;
			std::string target = add_value(std::format("extractvalue {{ ptr, ptr }} {}, 0", fat));
			std::string table = add_value(std::format("extractvalue {{ ptr, ptr }} {}, 1", fat));
			arguments.push_back("ptr " + target);
			callee = add_value("load ptr, ptr " + add_offset(table, slot * priv::pointer_size));
		}
		else
		{
			arguments.push_back(get_receiver(*object, self, function.is_mutating, call.span));
			bool is_dynamic =
				slot >= 0 && parents.contains(object->type->kind == enumitem_type::Reference ? object->type->element->declaration
																							 : object->type->declaration);
			if (is_dynamic || (slot >= 0 && function.is_abstract))
			{
				std::string table = add_value("load ptr, ptr " + arguments[0].substr(4));
				callee = add_value("load ptr, ptr " + add_offset(table, (slot + priv::first_slot) * priv::pointer_size));
			}
		}
	}

	for (std::size_t index = 0; index < values.size(); ++index)
	{
		arguments.push_back(get_argument(values[index], signature.types[index], signature.modes[index], function.is_external));
	}

	for (std::size_t index = values.size(); index < bound.size() && function.is_variadic; ++index)
	{
		valueinfo value = load(add_expression(*bound[index]));
		if (value.type->kind == enumitem_type::Error)
		{
			return value;
		}

		if (value.type->kind == enumitem_type::Float && value.type->bits == 32)
		{
			value = *coerce_scalar(value, get_float(64));
		}

		if (is_memory(value.type) || get_size(value.type) > priv::pointer_size)
		{
			return add_failure(bound[index]->span, std::format("'{}' cannot be passed to a C function here", value.type->name));
		}

		arguments.push_back(std::format("{} {}", get_llvm(value.type), value.text));
	}

	if (callee.empty())
	{
		callee = function.is_external ? add_external(function, signature) : add_instance(function, environment, self, full);
	}

	return add_raw_call(callee, signature, std::move(arguments));
}

valueinfo emitter::add_method_call(const valueinfo& receiver, const methodinfo& method, const expressioninfo& call,
	const std::vector<typesyntax_ptr>& types, const typeinfo* expected)
{
	const functioninfo& function = *method.function;
	if (!is_accessible(function.access, method.owner))
	{
		return add_failure(call.span, std::format("'{}' of '{}' is not accessible here", function.name, method.owner->name));
	}

	std::string name =
		std::format("{}.{}.{}/{}", method.environment.module->name, method.owner->name, function.name, function.parameters.size());

	bool is_guarded = receiver.local >= 0 && !is_view(frame.locals[static_cast<std::size_t>(receiver.local)].type) &&
					  std::ranges::any_of(call.items,
						  [](const expression_ptr& item)
						  {
							  return item->kind == enumitem_expression::Lambda;
						  });
	std::size_t guarded = static_cast<std::size_t>(receiver.local);
	if (is_guarded)
	{
		++frame.locals[guarded].loop_count;
	}

	valueinfo receiving = receiver;
	receiving.local = is_guarded ? -1 : receiver.local;
	valueinfo value = add_function_call(function, method.environment, method.owner, name, call, types, receiving, method.slot, expected);
	if (is_guarded)
	{
		--frame.locals[guarded].loop_count;
	}

	return set_root(value, receiver);
}

valueinfo emitter::add_pointer_call(const valueinfo& callee, const expressioninfo& call)
{
	if (callee.type->kind == enumitem_type::Error)
	{
		return callee;
	}

	bool is_closure = callee.type->kind == enumitem_type::Closure;
	if (!is_closure && callee.type->kind != enumitem_type::Function)
	{
		return add_failure(call.span, std::format("'{}' cannot be called", callee.type->name));
	}

	const typeinfo& type = *callee.type;
	if (call.items.size() - 1 != type.arguments.size())
	{
		return add_failure(
			call.span, std::format("this function takes {} arguments, found {}", type.arguments.size(), call.items.size() - 1));
	}

	std::string target = load(callee).text;
	signatureinfo signature;
	signature.types = type.arguments;
	signature.modes = type.modes;
	signature.returns = type.returns;
	std::vector<std::string> arguments;
	if (is_closure)
	{
		std::string pair = std::exchange(target, add_value(std::format("extractvalue {{ ptr, ptr }} {}, 0", target)));
		arguments.push_back("ptr " + add_value(std::format("extractvalue {{ ptr, ptr }} {}, 1", pair)));
	}

	std::vector<int> guards;

	for (std::size_t index = 0; index < type.arguments.size(); ++index)
	{
		valueinfo value = add_argument(*call.items[index + 1], type.arguments[index], type.modes[index]);
		if (value.type->kind == enumitem_type::Error)
		{
			return value;
		}

		arguments.push_back(get_argument(value, type.arguments[index], type.modes[index], !is_closure));
		if (index + 1 < type.arguments.size())
		{
			guards.push_back(add_guard(value));
		}
	}

	rem_guards(guards);

	return add_raw_call(target, signature, std::move(arguments));
}

valueinfo emitter::add_call(const expressioninfo& expression, const typeinfo* expected)
{
	const expressioninfo& callee = *expression.items[0];
	if (callee.kind == enumitem_expression::Name && find_local(callee.text) < 0)
	{
		return add_named_call(expression, expected);
	}

	if (callee.kind == enumitem_expression::Member)
	{
		return add_member_call(expression, expected);
	}

	if (callee.kind == enumitem_expression::Variant)
	{
		if (!expected || expected->kind != enumitem_type::Enum)
		{
			return add_failure(callee.span, std::format("the enum of '.{}' is not known here", callee.text));
		}

		return add_variant(expected, callee.text, &expression, expression.span);
	}

	return add_pointer_call(add_expression(callee), expression);
}

valueinfo emitter::add_named_call(const expressioninfo& expression, const typeinfo* expected)
{
	const expressioninfo& callee = *expression.items[0];
	const std::unordered_map<std::string_view, intrinsic_handler>::const_iterator intrinsic = relevant_intrinsics.find(callee.text);
	const declarationinfo* declaration = find_declaration(callee.text, frame.environment.module);
	if (!declaration && intrinsic != relevant_intrinsics.end())
	{
		std::vector<const typeinfo*> types;

		for (const typesyntax_ptr& type : callee.types)
		{
			types.push_back(get_type(*type, frame.environment));
		}

		return (this->*intrinsic->second)(expression, types, expected);
	}

	const std::unordered_map<std::string_view, std::string_view> relevant_variants = {
		{"Some", "Option"}, {"Ok", "Result"}, {"Err", "Result"}};
	const std::unordered_map<std::string_view, std::string_view>::const_iterator variant = relevant_variants.find(callee.text);
	if (!declaration && variant != relevant_variants.end())
	{
		if (expected && is_core(expected, "Option") && variant->second != "Option")
		{
			expected = expected->arguments[0];
		}

		if (is_core(expected, variant->second))
		{
			return add_variant(expected, callee.text, &expression, expression.span);
		}

		if (callee.text != "Some" || expression.items.size() != 2)
		{
			return add_failure(callee.span, std::format("the full type of this '{}' is not known here", callee.text));
		}

		valueinfo value = take_value(add_expression(*expression.items[1]), expression.items[1]->span);
		if (value.type->kind == enumitem_type::Error)
		{
			return value;
		}

		return make_option(get_option(value.type), &value, expression.span);
	}

	if (frame.environment.types.contains(callee.text))
	{
		const typeinfo* type = frame.environment.types.at(callee.text);
		if (type->kind != enumitem_type::Struct)
		{
			return add_failure(callee.span, std::format("'{}' cannot be created this way", type->name));
		}

		std::string slot = add_slot(type);
		add_initialization(type, slot, expression);

		return make_owned(type, slot);
	}

	if (!declaration)
	{
		return add_failure(callee.span, std::format("unknown function '{}'", callee.text));
	}

	if (declaration->kind == enumitem_declaration::Alias)
	{
		const typeinfo* type = get_type(*declaration->type, {declaration->module, {}, nullptr});
		if (type->declaration)
		{
			return add_struct_value(*type->declaration, callee.types, expression, type);
		}
	}

	if (declaration->kind == enumitem_declaration::Struct || declaration->kind == enumitem_declaration::Class)
	{
		return add_struct_value(*declaration, callee.types, expression, expected);
	}

	if (declaration->kind != enumitem_declaration::Function)
	{
		return add_pointer_call(add_expression(callee), expression);
	}

	std::string name = declaration->module->name + "." + declaration->name;

	return add_function_call(
		*declaration->function, {declaration->module, {}, nullptr}, nullptr, name, expression, callee.types, std::nullopt, -1, expected);
}

valueinfo emitter::add_member_call(const expressioninfo& expression, const typeinfo* expected)
{
	const expressioninfo& callee = *expression.items[0];
	const expressioninfo& source = *callee.items[0];
	bool is_plain = source.kind == enumitem_expression::Name && find_local(source.text) < 0;
	if (is_plain && source.text == "super")
	{
		int self = find_local("self");
		if (self < 0 || frame.locals[static_cast<std::size_t>(self)].type->kind != enumitem_type::Class)
		{
			return add_failure(source.span, "'super' works only inside a class method");
		}

		const typeinfo* base = get_layout(frame.locals[static_cast<std::size_t>(self)].type, source.span).base;
		std::optional<methodinfo> method = base ? find_method(base, callee.text, &expression) : std::nullopt;
		if (!method)
		{
			return add_failure(callee.span, std::format("the base class has no method '{}'", callee.text));
		}

		if (method->function->is_abstract)
		{
			return add_failure(callee.span, std::format("'{}' is abstract in the base class", callee.text));
		}

		method->slot = -1;

		return add_method_call(
			make_place(base, frame.locals[static_cast<std::size_t>(self)].address, true), *method, expression, callee.types, expected);
	}

	const declarationinfo* qualified = find_qualified(source);
	if (is_plain || qualified)
	{
		const declarationinfo* declaration = qualified ? qualified : find_declaration(source.text, frame.environment.module);
		const moduleinfo* module = declaration ? nullptr : find_module(source.text, frame.environment.module);
		if (module)
		{
			const declarationinfo* target = find_exported(callee.text, module);
			if (!target)
			{
				return add_failure(callee.span, std::format("module '{}' has no '{}'", module->name, callee.text));
			}

			if (target->kind == enumitem_declaration::Struct || target->kind == enumitem_declaration::Class)
			{
				return add_struct_value(*target, callee.types, expression, expected);
			}

			if (target->kind != enumitem_declaration::Function)
			{
				return add_failure(callee.span, std::format("'{}' is not a function", callee.text));
			}

			return add_function_call(*target->function, {module, {}, nullptr}, nullptr, module->name + "." + callee.text, expression,
				callee.types, std::nullopt, -1, expected);
		}

		bool is_generic = !qualified && frame.environment.types.contains(source.text);
		if (is_generic || (declaration && priv::relevant_owners.contains(declaration->kind)))
		{
			const typeinfo* type = is_generic ? frame.environment.types.at(source.text) : nullptr;
			if (!is_generic && declaration->kind == enumitem_declaration::Alias)
			{
				type = get_type(*declaration->type, {declaration->module, {}, nullptr});
			}

			const declarationinfo* target = type ? type->declaration : declaration;
			if (!target)
			{
				return add_failure(callee.span, std::format("'{}' has no function '{}'", source.text, callee.text));
			}

			if (!type && expected && expected->declaration == target && source.types.empty())
			{
				type = expected;
			}

			const std::vector<function_ptr>::const_iterator method = std::ranges::find_if(target->methods,
				[&](const function_ptr& entry)
				{
					return entry->name == callee.text && is_call_compatible(*entry, expression);
				});
			const std::vector<function_ptr>::const_iterator named = std::ranges::find_if(target->methods,
				[&](const function_ptr& entry)
				{
					return entry->name == callee.text;
				});
			const functioninfo* function = method != target->methods.end()  ? method->get()
										   : named != target->methods.end() ? named->get()
																			: nullptr;
			if (!function && target->kind == enumitem_declaration::Enum)
			{
				if (!type && target->generics.size() == source.types.size())
				{
					std::vector<const typeinfo*> arguments;

					for (const typesyntax_ptr& argument : source.types)
					{
						arguments.push_back(get_type(*argument, frame.environment));
					}

					type = get_nominal(*target, arguments);
				}

				if (!type)
				{
					return add_failure(
						source.span, std::format("write the type arguments, such as '{}<...>.{}'", source.text, callee.text));
				}

				return add_variant(type, callee.text, &expression, expression.span);
			}

			if (!function)
			{
				return add_failure(callee.span, std::format("'{}' has no function '{}'", source.text, callee.text));
			}

			if (!function->is_static)
			{
				return add_failure(callee.span, std::format("'{}' needs an object, it is not static", callee.text));
			}

			if (!type)
			{
				type = get_inferred(*target, source.types, expression, expected, function);
			}

			if (type->kind == enumitem_type::Error)
			{
				return make_value(type, "poison");
			}

			if (!is_accessible(function->access, type))
			{
				return add_failure(callee.span, std::format("'{}' of '{}' is not accessible here", callee.text, type->name));
			}

			std::string name = std::format("{}.{}.{}/{}", target->module->name, type->name, function->name, function->parameters.size());

			return add_function_call(*function, get_environment(type), type, name, expression, callee.types, std::nullopt, -1, expected);
		}
	}

	valueinfo receiver = add_expression(source);
	if (receiver.type->kind == enumitem_type::Error)
	{
		return receiver;
	}

	receiver = get_borrowed(receiver);
	const typeinfo* type = receiver.type;
	if (type->kind == enumitem_type::Pointer && !find_method(type, callee.text))
	{
		type = type->element;
		receiver = make_place(type, load(receiver).text, true);
	}

	std::optional<methodinfo> method = find_method(type, callee.text, &expression);
	if (!method && type->kind == enumitem_type::Struct)
	{
		std::optional<methodinfo> view = find_method(type, "op view");
		if (view)
		{
			const typeinfo* viewed = get_type(*view->function->returns, view->environment);
			method = find_method(viewed, callee.text, &expression);
			if (method)
			{
				int owner = receiver.local;
				receiver = add_simple_method_call(receiver, *view, {}, expression.span);
				receiver.local = owner;
			}
		}
	}

	if (!method && type->kind == enumitem_type::Array)
	{
		const typeinfo* slice = get_slice(type->element);
		method = find_method(slice, callee.text, &expression);
		if (method)
		{
			receiver = coerce(receiver, slice, expression.span, enumitem_mode::Borrow, true);
		}
	}

	if (method)
	{
		if (method->function->is_static)
		{
			return add_failure(callee.span, std::format("'{}' is static, call it as '{}.{}()'", callee.text, type->name, callee.text));
		}

		return add_method_call(receiver, *method, expression, callee.types, expected);
	}

	const typeinfo* object = type->kind == enumitem_type::Reference ? type->element : type;
	if (object->kind == enumitem_type::Struct || object->kind == enumitem_type::Class)
	{
		const std::vector<fieldinfo>& fields = get_layout(object, callee.span).fields;
		if (std::ranges::any_of(fields,
				[&](const fieldinfo& field)
				{
					return field.name == callee.text;
				}))
		{
			return add_pointer_call(add_field_access(receiver, callee.text, callee.span), expression);
		}
	}

	return add_failure(callee.span, std::format("'{}' has no method '{}'", type->name, callee.text));
}

const typeinfo* emitter::get_inferred(const declarationinfo& declaration, const std::vector<typesyntax_ptr>& types,
	const expressioninfo& call, const typeinfo* expected, const functioninfo* constructor)
{
	std::vector<const typeinfo*> arguments;
	if (types.size() == declaration.generics.size())
	{
		for (const typesyntax_ptr& type : types)
		{
			arguments.push_back(get_type(*type, frame.environment));
		}

		return get_nominal(declaration, arguments);
	}

	if (is_core(expected, "Option"))
	{
		expected = expected->arguments[0];
	}

	if (types.empty() && expected && expected->declaration == &declaration)
	{
		return expected;
	}

	std::map<std::string, const typeinfo*> bindings;
	environmentinfo environment{declaration.module, {}, nullptr};
	bool is_given = constructor != nullptr;

	for (const function_ptr& method : declaration.methods)
	{
		if (!is_given && method->name == "init" && (!constructor || is_call_compatible(*method, call)))
		{
			constructor = method.get();
		}
	}

	for (std::size_t index = 0; index + 1 < call.items.size(); ++index)
	{
		const typesyntaxinfo* pattern = nullptr;
		if (constructor)
		{
			for (std::size_t position = 0; position < constructor->parameters.size(); ++position)
			{
				bool is_matched =
					call.names[index].empty() ? position == index : constructor->parameters[position].name == call.names[index];
				if (is_matched)
				{
					pattern = constructor->parameters[position].type.get();
				}
			}
		}
		else
		{
			for (std::size_t position = 0; position < declaration.fields.size(); ++position)
			{
				bool is_matched = call.names[index].empty() ? position == index : declaration.fields[position].name == call.names[index];
				if (is_matched)
				{
					pattern = declaration.fields[position].type.get();
				}
			}
		}

		if (pattern && priv::has_generic(*pattern, declaration.generics, bindings))
		{
			set_bindings(*pattern, get_expression_type(*call.items[index + 1]), declaration.generics, environment, bindings);
		}
	}

	for (const std::string& generic : declaration.generics)
	{
		const std::map<std::string, const typeinfo*>::const_iterator found = bindings.find(generic);
		if (found == bindings.end())
		{
			return add_failure(
				call.span, std::format("cannot tell type '{}' of '{}', write '{}<...>(...)'", generic, declaration.name, declaration.name))
				.type;
		}

		arguments.push_back(found->second);
	}

	return get_nominal(declaration, arguments);
}

valueinfo emitter::add_struct_value(
	const declarationinfo& declaration, const std::vector<typesyntax_ptr>& types, const expressioninfo& call, const typeinfo* expected)
{
	if (declaration.kind == enumitem_declaration::Class)
	{
		return add_failure(call.span, std::format("'{}' is a class, create it with 'new {}(...)'", declaration.name, declaration.name));
	}

	const typeinfo* type = get_inferred(declaration, types, call, expected);
	if (type->kind == enumitem_type::Error)
	{
		return make_value(type, "poison");
	}

	std::string slot = add_slot(type);
	add_initialization(type, slot, call);

	return make_owned(type, slot);
}

valueinfo emitter::add_construction(const expressioninfo& expression, const typeinfo* expected)
{
	const typesyntaxinfo& syntax = *expression.types[0];
	const typeinfo* type = nullptr;
	const moduleinfo* module =
		syntax.qualifier.empty() ? frame.environment.module : find_module(syntax.qualifier, frame.environment.module);
	const declarationinfo* declaration =
		syntax.kind == enumitem_typesyntax::Name && module && !frame.environment.types.contains(syntax.name)
			? find_declaration(syntax.name, module)
			: nullptr;
	bool is_open = declaration && !declaration->generics.empty() && syntax.arguments.empty();
	type = is_open ? get_inferred(*declaration, {}, expression, expected) : get_type(syntax, frame.environment);
	if (type->kind == enumitem_type::Error)
	{
		return make_value(type, "poison");
	}

	if (type->kind != enumitem_type::Class)
	{
		return add_failure(syntax.span, std::format("'new' creates classes, write '{}(...)' for a struct", type->name));
	}

	if (type->declaration->is_abstract)
	{
		return add_failure(syntax.span, std::format("'{}' is abstract and cannot be created", type->name));
	}

	const layoutinfo& layout = get_layout(type, expression.span);
	valueinfo memory = add_core_call("heap_allocate", {make_value(get_integer(64, true), std::to_string(layout.size))}, expression.span);
	if (memory.type->kind == enumitem_type::Error)
	{
		return memory;
	}

	add_zero(memory.text, layout.size);
	add_code(std::format("store ptr {}, ptr {}", add_table(type), memory.text));
	int guard = add_memory_guard(memory.text);
	add_initialization(type, memory.text, expression);
	rem_guards({guard});

	return make_owned(type, memory.text);
}

void emitter::add_initialization(const typeinfo* type, const std::string& address, const expressioninfo& call)
{
	const std::vector<function_ptr>& methods = type->declaration->methods;
	bool has_constructor = std::ranges::any_of(methods,
		[](const function_ptr& method)
		{
			return method->name == "init";
		});
	if (!has_constructor)
	{
		add_memberwise(type, address, call);

		return;
	}

	std::optional<methodinfo> method = find_method(type, "init", &call);
	method->slot = -1;
	valueinfo receiver = make_place(type, address, true);
	if (type->kind == enumitem_type::Class)
	{
		receiver = make_value(type, address);
	}

	add_method_call(receiver, *method, call, {}, nullptr);
}

void emitter::add_memberwise(const typeinfo* type, const std::string& address, const expressioninfo& call)
{
	const std::vector<fieldinfo>& fields = get_layout(type, call.span).fields;
	std::vector<const fieldinfo*> own;

	for (const fieldinfo& field : fields)
	{
		if (field.owner == type)
		{
			own.push_back(&field);
		}
	}

	std::set<std::string> given;
	std::vector<std::pair<const fieldinfo*, valueinfo>> values;
	std::vector<int> guards;

	for (std::size_t index = 0; index + 1 < call.items.size(); ++index)
	{
		const expressioninfo& argument = *call.items[index + 1];
		const std::string& name = call.names[index];
		const fieldinfo* field = name.empty() && index < own.size() ? own[index] : nullptr;

		for (const fieldinfo* entry : own)
		{
			if (!name.empty() && entry->name == name)
			{
				field = entry;
			}
		}

		if (!field)
		{
			add_failure(argument.span, name.empty() ? std::format("'{}' has only {} fields", type->name, own.size())
													: std::format("'{}' has no field '{}'", type->name, name));

			return;
		}

		if (!is_accessible(field->syntax->access, type))
		{
			add_failure(argument.span, std::format("field '{}' is not accessible here, add an 'init'", field->name));
		}

		if (!given.insert(field->name).second)
		{
			add_failure(argument.span, std::format("field '{}' is given twice", field->name));
		}

		valueinfo value = take_value(add_coerced(argument, field->type, enumitem_mode::Own), argument.span);
		if (value.type->kind == enumitem_type::Error)
		{
			return;
		}

		values.emplace_back(field, value);
		if (index + 2 < call.items.size())
		{
			guards.push_back(add_guard(value));
		}
	}

	rem_guards(guards);
	add_code(std::format("call void {}(ptr {})",
		add_generated("default:" + type->name,
			[this, type]()
			{
				add_default_function(type);
			}),
		address));

	for (const std::pair<const fieldinfo*, valueinfo>& entry : values)
	{
		std::string target = add_offset(address, entry.first->offset);
		if (entry.first->syntax->fallback || is_default_constructible(entry.first->type))
		{
			add_drop(entry.first->type, target);
		}

		set_value(target, entry.second);
	}

	for (const fieldinfo* field : own)
	{
		bool is_missing = !given.contains(field->name) && !field->syntax->fallback && !is_default_constructible(field->type);
		if (is_missing)
		{
			add_failure(call.span, std::format("field '{}' of '{}' needs a value", field->name, type->name));
		}
	}
}

void emitter::add_default_value(const typeinfo* type, const std::string& address, const spaninfo& span)
{
	if (type->kind == enumitem_type::Error || type->kind == enumitem_type::Void)
	{
		return;
	}

	if (type->kind == enumitem_type::Struct)
	{
		std::optional<methodinfo> method = find_method(type, "init");
		if (!method)
		{
			add_code(std::format("call void {}(ptr {})",
				add_generated("default:" + type->name,
					[this, type]()
					{
						add_default_function(type);
					}),
				address));

			return;
		}

		expressioninfo call;
		call.span = span;
		call.items.push_back(nullptr);
		add_initialization(type, address, call);

		return;
	}

	bool is_plain_array =
		type->kind == enumitem_type::Array && type->element->kind != enumitem_type::Struct && type->element->kind != enumitem_type::Array;
	if (type->kind == enumitem_type::Array && !is_plain_array)
	{
		std::string counter = add_slot(get_integer(64, true));
		std::string fill = make_label("fill");
		std::string body = make_label("body");
		std::string end = make_label("end");
		add_code("store i64 0, ptr " + counter);
		add_jump(fill);
		add_label(fill);
		std::string current = add_value("load i64, ptr " + counter);
		add_branch(add_value(std::format("icmp ult i64 {}, {}", current, type->length)), body, end);
		add_label(body);
		add_default_value(type->element,
			add_value(std::format("getelementptr inbounds [{} x i8], ptr {}, i64 {}", get_size(type->element), address, current)), span);
		add_code(std::format("store i64 {}, ptr {}", add_value(std::format("add nuw i64 {}, 1", current)), counter));
		add_jump(fill);
		add_label(end);

		return;
	}

	add_zero(address, get_size(type));
	if (type->kind != enumitem_type::Enum)
	{
		return;
	}

	const layoutinfo& layout = get_layout(type, span);
	add_code(std::format("store {} {}, ptr {}", get_llvm(layout.underlying), layout.variants[0].tag, address));
}

namespace
{
namespace priv
{
bool has_generic(
	const typesyntaxinfo& syntax, const std::vector<std::string>& generics, const std::map<std::string, const typeinfo*>& bindings)
{
	bool is_open = syntax.kind == enumitem_typesyntax::Name && syntax.qualifier.empty() && std::ranges::contains(generics, syntax.name) &&
				   !bindings.contains(syntax.name);

	return is_open || std::ranges::any_of(syntax.arguments,
						  [&](const typesyntax_ptr& argument)
						  {
							  return argument && has_generic(*argument, generics, bindings);
						  });
}
}
}

}
