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
constexpr std::int64_t fat_size = 16;
constexpr std::string_view raw_mark = "extern";

const std::unordered_map<std::string_view, std::string_view> relevant_aliases = {
	{"i64", "int"}, {"uint", "u64"}, {"byte", "u8"}, {"usize", "u64"}, {"isize", "int"}};

const std::vector<typeinfo> relevant_builtins = {{enumitem_type::Error, "error"}, {enumitem_type::Null, "null"},
	{enumitem_type::Void, "void"}, {enumitem_type::Never, "never"}, {enumitem_type::Boolean, "bool"}, {enumitem_type::String, "str"},
	{enumitem_type::Integer, "i8", 8, true}, {enumitem_type::Integer, "i16", 16, true}, {enumitem_type::Integer, "i32", 32, true},
	{enumitem_type::Integer, "int", 64, true}, {enumitem_type::Integer, "u8", 8, false}, {enumitem_type::Integer, "u16", 16, false},
	{enumitem_type::Integer, "u32", 32, false}, {enumitem_type::Integer, "u64", 64, false}, {enumitem_type::Float, "f32", 32},
	{enumitem_type::Float, "f64", 64}};

const std::set<enumitem_type> relevant_pointers = {
	enumitem_type::Pointer, enumitem_type::Class, enumitem_type::Reference, enumitem_type::Function, enumitem_type::Null};

const std::set<enumitem_type> relevant_nominals = {
	enumitem_type::Struct, enumitem_type::Class, enumitem_type::Interface, enumitem_type::Enum};

const std::unordered_map<enumitem_declaration, enumitem_type> relevant_kinds = {{enumitem_declaration::Struct, enumitem_type::Struct},
	{enumitem_declaration::Class, enumitem_type::Class}, {enumitem_declaration::Interface, enumitem_type::Interface},
	{enumitem_declaration::Enum, enumitem_type::Enum}};

std::string make_key(const typeinfo& type);
std::int64_t get_aligned(std::int64_t value, std::int64_t alignment);
}
}

void emitter::add_builtins()
{
	for (const typeinfo& type : priv::relevant_builtins)
	{
		add_type(type);
	}
}

const typeinfo* emitter::add_type(typeinfo type)
{
	std::string key = priv::make_key(type);
	const std::map<std::string, std::unique_ptr<typeinfo>>::const_iterator found = types.find(key);
	if (found != types.end())
	{
		return found->second.get();
	}

	std::unique_ptr<typeinfo> stored = std::make_unique<typeinfo>(std::move(type));
	const typeinfo* output = stored.get();
	types.emplace(key, std::move(stored));

	return output;
}

const typeinfo* emitter::get_simple(enumitem_type kind) const
{
	typeinfo type;
	type.kind = kind;

	return types.at(priv::make_key(type)).get();
}

const typeinfo* emitter::get_integer(int bits, bool is_signed) const
{
	typeinfo type;
	type.kind = enumitem_type::Integer;
	type.bits = bits;
	type.is_signed = is_signed;

	return types.at(priv::make_key(type)).get();
}

const typeinfo* emitter::get_float(int bits) const
{
	typeinfo type;
	type.kind = enumitem_type::Float;
	type.bits = bits;

	return types.at(priv::make_key(type)).get();
}

const typeinfo* emitter::get_pointer(const typeinfo* element)
{
	typeinfo type;
	type.kind = enumitem_type::Pointer;
	type.name = "*" + element->name;
	type.element = element;

	return add_type(std::move(type));
}

const typeinfo* emitter::get_slice(const typeinfo* element)
{
	typeinfo type;
	type.kind = enumitem_type::Slice;
	type.name = "[]" + element->name;
	type.element = element;

	return add_type(std::move(type));
}

const typeinfo* emitter::get_array(const typeinfo* element, std::int64_t length)
{
	typeinfo type;
	type.kind = enumitem_type::Array;
	type.name = std::format("[{}]{}", length, element->name);
	type.element = element;
	type.length = length;

	return add_type(std::move(type));
}

const typeinfo* emitter::get_reference(const typeinfo* element)
{
	typeinfo type;
	type.kind = enumitem_type::Reference;
	type.name = "ref " + element->name;
	type.element = element;

	return add_type(std::move(type));
}

const typeinfo* emitter::get_function_type(
	const std::vector<const typeinfo*>& parameters, const std::vector<enumitem_mode>& modes, const typeinfo* returns, bool is_raw)
{
	typeinfo type;
	type.kind = is_raw ? enumitem_type::Function : enumitem_type::Closure;
	type.arguments = parameters;
	type.modes = modes;
	type.returns = returns;
	type.name = is_raw ? "extern fn(" : "fn(";

	for (std::size_t index = 0; index < parameters.size(); ++index)
	{
		if (index > 0)
		{
			type.name += ", ";
		}

		if (modes[index] == enumitem_mode::Own)
		{
			type.name += "own ";
		}

		if (modes[index] == enumitem_mode::Mutable)
		{
			type.name += "mut ";
		}

		type.name += parameters[index]->name;
	}

	type.name += ")";
	if (returns && returns->kind != enumitem_type::Void)
	{
		type.name += " -> " + returns->name;
	}

	return add_type(std::move(type));
}

const typeinfo* emitter::get_nominal(const declarationinfo& declaration, const std::vector<const typeinfo*>& arguments)
{
	typeinfo type;
	type.kind = priv::relevant_kinds.at(declaration.kind);
	type.declaration = &declaration;
	type.arguments = arguments;
	const std::map<std::string, std::unique_ptr<typeinfo>>::const_iterator found = types.find(priv::make_key(type));
	if (found != types.end())
	{
		return found->second.get();
	}

	type.name = declaration.name;
	if (!arguments.empty())
	{
		type.name += "<";

		for (std::size_t index = 0; index < arguments.size(); ++index)
		{
			type.name += (index > 0 ? ", " : "") + arguments[index]->name;
		}

		type.name += ">";
	}

	if (!known_symbols.insert("type:" + type.name).second)
	{
		type.name = declaration.module->name + "." + type.name;
	}

	return add_type(std::move(type));
}

const typeinfo* emitter::get_core_type(const std::string& name)
{
	return get_nominal(*space.get_core()->symbols.at(name), {});
}

const typeinfo* emitter::get_option(const typeinfo* element)
{
	return get_nominal(*space.get_core()->symbols.at("Option"), {element});
}

bool emitter::is_core(const typeinfo* type, std::string_view name) const
{
	return type && type->declaration && type->declaration->module == space.get_core() && type->declaration->name == name;
}

const typeinfo* emitter::get_type(const typesyntaxinfo& syntax, const environmentinfo& environment)
{
	const typeinfo* error = get_simple(enumitem_type::Error);
	if (syntax.kind == enumitem_typesyntax::Name)
	{
		return get_named_type(syntax, environment);
	}

	if (syntax.kind == enumitem_typesyntax::Function)
	{
		std::vector<const typeinfo*> parameters;

		for (std::size_t index = 0; index + 1 < syntax.arguments.size(); ++index)
		{
			parameters.push_back(get_type(*syntax.arguments[index], environment));
			if (parameters.back() == error)
			{
				return error;
			}
		}

		const typeinfo* returns =
			syntax.arguments.back() ? get_type(*syntax.arguments.back(), environment) : get_simple(enumitem_type::Void);

		return get_function_type(parameters, syntax.modes, returns, syntax.name == priv::raw_mark);
	}

	const typeinfo* element = get_type(*syntax.arguments[0], environment);
	if (element == error)
	{
		return error;
	}

	if (syntax.kind == enumitem_typesyntax::Array)
	{
		constantinfo length = get_constant(*syntax.length, environment);
		if (!length.is_valid || length.is_float || length.integer < 0)
		{
			add_failure(syntax.span, "an array length must be a constant integer");

			return error;
		}

		return get_array(element, static_cast<std::int64_t>(length.integer));
	}

	if (syntax.kind == enumitem_typesyntax::Reference)
	{
		if (element->kind == enumitem_type::Class)
		{
			return get_reference(element);
		}

		add_failure(syntax.span, std::format("'ref' works with classes, '{}' is not a class, use '*{}'", element->name, element->name));

		return error;
	}

	if (syntax.kind == enumitem_typesyntax::Optional)
	{
		return get_option(element);
	}

	return syntax.kind == enumitem_typesyntax::Pointer ? get_pointer(element) : get_slice(element);
}

const typeinfo* emitter::get_named_type(const typesyntaxinfo& syntax, const environmentinfo& environment)
{
	const typeinfo* error = get_simple(enumitem_type::Error);
	const moduleinfo* module = environment.module;
	if (syntax.qualifier.empty())
	{
		const std::map<std::string, const typeinfo*>::const_iterator bound = environment.types.find(syntax.name);
		if (bound != environment.types.end())
		{
			return bound->second;
		}

		const std::unordered_map<std::string_view, std::string_view>::const_iterator alias = priv::relevant_aliases.find(syntax.name);
		std::string_view name = alias == priv::relevant_aliases.end() ? std::string_view(syntax.name) : alias->second;
		const std::vector<typeinfo>::const_iterator builtin = std::ranges::find_if(priv::relevant_builtins,
			[&](const typeinfo& entry)
			{
				return entry.name == name;
			});
		if (builtin != priv::relevant_builtins.end())
		{
			return types.at(priv::make_key(*builtin)).get();
		}
	}
	else
	{
		module = find_module(syntax.qualifier, environment.module);
		if (!module)
		{
			add_failure(syntax.span, std::format("unknown module '{}'", syntax.qualifier));

			return error;
		}
	}

	const declarationinfo* declaration =
		syntax.qualifier.empty() ? find_declaration(syntax.name, module) : find_exported(syntax.name, module);
	if (!declaration)
	{
		add_failure(syntax.span, std::format("unknown type '{}'", syntax.name));

		return error;
	}

	if (declaration->kind == enumitem_declaration::Alias)
	{
		return get_type(*declaration->type, {declaration->module, {}, nullptr});
	}

	if (!priv::relevant_kinds.contains(declaration->kind))
	{
		add_failure(syntax.span, std::format("'{}' is not a type", syntax.name));

		return error;
	}

	if (declaration->generics.size() != syntax.arguments.size())
	{
		add_failure(syntax.span,
			std::format("'{}' takes {} type arguments, found {}", syntax.name, declaration->generics.size(), syntax.arguments.size()));

		return error;
	}

	std::vector<const typeinfo*> arguments;

	for (const typesyntax_ptr& argument : syntax.arguments)
	{
		arguments.push_back(get_type(*argument, environment));
		if (arguments.back() == error)
		{
			return error;
		}
	}

	return get_nominal(*declaration, arguments);
}

environmentinfo emitter::get_environment(const typeinfo* type) const
{
	environmentinfo environment;
	if (!type->declaration)
	{
		return environment;
	}

	environment.module = type->declaration->module;
	environment.owner = type;

	for (std::size_t index = 0; index < type->arguments.size(); ++index)
	{
		environment.types[type->declaration->generics[index]] = type->arguments[index];
	}

	return environment;
}

void emitter::add_field(layoutinfo& layout, std::vector<fieldinfo>& fields, fieldinfo field)
{
	std::int64_t alignment = get_alignment(field.type);
	field.offset = priv::get_aligned(layout.size, alignment);
	layout.size = field.offset + get_size(field.type);
	layout.alignment = std::max(layout.alignment, alignment);
	fields.push_back(std::move(field));
}

const layoutinfo& emitter::get_layout(const typeinfo* type, const spaninfo& span)
{
	const std::unordered_map<const typeinfo*, std::unique_ptr<layoutinfo>>::const_iterator found = layouts.find(type);
	if (found != layouts.end())
	{
		return *found->second;
	}

	std::unique_ptr<layoutinfo> layout = std::make_unique<layoutinfo>();
	if (!active_layouts.insert(type).second)
	{
		add_failure(span, std::format("'{}' contains itself, use a pointer, a class or '{}?' of a class", type->name, type->name));
		layout->size = 1;

		return *(layouts[type] = std::move(layout));
	}

	if (type->kind == enumitem_type::Enum)
	{
		set_enum_layout(type, *layout);
	}
	else
	{
		set_struct_layout(type, *layout);
	}

	active_layouts.erase(type);
	if (layouts.contains(type))
	{
		return *layouts.at(type);
	}

	const layoutinfo& output = *(layouts[type] = std::move(layout));
	if (type->kind == enumitem_type::Class)
	{
		set_slots(type, *layouts[type]);
	}

	return output;
}

void emitter::set_struct_layout(const typeinfo* type, layoutinfo& layout)
{
	const declarationinfo& declaration = *type->declaration;
	environmentinfo environment = get_environment(type);
	bool is_class = type->kind == enumitem_type::Class;
	layout.alignment = declaration.alignment;
	if (is_class)
	{
		layout.size = priv::pointer_size;
		layout.alignment = priv::pointer_size;
	}

	for (const typesyntax_ptr& syntax : declaration.bases)
	{
		const typeinfo* base = get_type(*syntax, environment);
		if (base->kind == enumitem_type::Error)
		{
			continue;
		}

		if (base->kind == enumitem_type::Interface)
		{
			layout.interfaces.push_back(base);
		}
		else if (base->kind == enumitem_type::Class && !layout.base)
		{
			layout.base = base;
			const layoutinfo& inherited = get_layout(base, syntax->span);
			layout.size = inherited.size;
			layout.alignment = inherited.alignment;
			layout.fields = inherited.fields;
			layout.interfaces.insert(layout.interfaces.begin(), inherited.interfaces.begin(), inherited.interfaces.end());
		}
		else
		{
			add_failure(
				syntax->span, layout.base ? "a class can have only one base class" : std::format("'{}' cannot be a base", base->name));
		}
	}

	for (const fieldsyntaxinfo& syntax : declaration.fields)
	{
		bool is_repeated = std::ranges::any_of(layout.fields,
			[&](const fieldinfo& field)
			{
				return field.name == syntax.name;
			});
		if (is_repeated)
		{
			add_failure(syntax.span, std::format("field '{}' is already declared", syntax.name));
		}

		const typeinfo* field_type = get_type(*syntax.type, environment);
		if (field_type->kind == enumitem_type::Void)
		{
			add_failure(syntax.span, "a field cannot have type 'void'");
		}

		add_field(layout, layout.fields, {syntax.name, field_type, 0, &syntax, type});
	}

	layout.size = std::max<std::int64_t>(priv::get_aligned(layout.size, layout.alignment), 1);
}

void emitter::set_enum_layout(const typeinfo* type, layoutinfo& layout)
{
	const declarationinfo& declaration = *type->declaration;
	environmentinfo environment = get_environment(type);
	layout.underlying = declaration.type ? get_type(*declaration.type, environment) : get_integer(32, true);
	if (layout.underlying->kind != enumitem_type::Integer)
	{
		add_failure(declaration.span, "an enum must be based on an integer type");
		layout.underlying = get_integer(32, true);
	}

	std::int64_t next = 0;
	std::int64_t payload_size = 0;
	std::int64_t payload_alignment = 1;

	for (const variantsyntaxinfo& syntax : declaration.variants)
	{
		variantinfo variant;
		variant.name = syntax.name;
		if (syntax.value)
		{
			constantinfo value = get_constant(*syntax.value, environment);
			if (!value.is_valid || value.is_float)
			{
				add_failure(syntax.span, "an enum value must be a constant integer");
			}

			next = static_cast<std::int64_t>(value.integer);
		}

		variant.tag = next++;
		layoutinfo payload;

		for (const parameterinfo& parameter : syntax.payload)
		{
			const typeinfo* payload_type = get_type(*parameter.type, environment);
			if (payload_type->kind != enumitem_type::Void)
			{
				add_field(payload, variant.payload, {parameter.name, payload_type, 0, nullptr, nullptr});
			}
		}

		variant.is_void = variant.payload.empty() && syntax.payload.size() == 1;
		payload_size = std::max(payload_size, payload.size);
		payload_alignment = std::max(payload_alignment, payload.alignment);
		layout.has_payload = layout.has_payload || !variant.payload.empty();
		layout.variants.push_back(std::move(variant));
	}

	std::int64_t tag_size = layout.underlying->bits / 8;
	layout.alignment = std::max(tag_size, payload_alignment);
	layout.payload_offset = priv::get_aligned(tag_size, payload_alignment);
	layout.size = priv::get_aligned(layout.payload_offset + payload_size, layout.alignment);
}

void emitter::set_slots(const typeinfo* type, layoutinfo& layout)
{
	if (layout.base)
	{
		layout.slots = get_layout(layout.base, type->declaration->span).slots;
	}

	for (const function_ptr& method : type->declaration->methods)
	{
		std::vector<slotinfo>::iterator slot = std::ranges::find_if(layout.slots,
			[&](const slotinfo& entry)
			{
				return entry.name == method->name && entry.function->parameters.size() == method->parameters.size();
			});
		if (slot == layout.slots.end())
		{
			if (method->is_override)
			{
				add_failure(method->span, std::format("no virtual method '{}' to override", method->name));
			}

			if (method->is_virtual && !method->generics.empty())
			{
				add_failure(method->span, "a virtual method cannot have type parameters");
			}

			if (method->is_abstract && !type->declaration->is_abstract)
			{
				add_failure(method->span, "an abstract method needs an 'abstract class'");
			}

			if (method->is_virtual)
			{
				layout.slots.push_back({method->name, method.get(), type});
			}

			continue;
		}

		if (!method->is_override)
		{
			add_failure(method->span, std::format("'{}' hides a virtual method, add 'override'", method->name));

			continue;
		}

		signatureinfo first = get_signature(*slot->function, get_environment(slot->owner), nullptr);
		signatureinfo second = get_signature(*method, get_environment(type), nullptr);
		if (first.types != second.types || first.modes != second.modes || first.returns != second.returns)
		{
			add_failure(method->span, std::format("'{}' does not match the signature it overrides", method->name));
		}

		slot->function = method.get();
		slot->owner = type;
	}
}

std::int64_t emitter::get_size(const typeinfo* type)
{
	if (type->kind == enumitem_type::Integer || type->kind == enumitem_type::Float)
	{
		return type->bits / 8;
	}

	if (priv::relevant_pointers.contains(type->kind))
	{
		return priv::pointer_size;
	}

	if (type->kind == enumitem_type::Array)
	{
		return std::max<std::int64_t>(get_size(type->element) * type->length, 1);
	}

	if (type->kind == enumitem_type::Struct || type->kind == enumitem_type::Enum)
	{
		return get_layout(type, type->declaration->span).size;
	}

	bool is_fat = type->kind == enumitem_type::Slice || type->kind == enumitem_type::String || type->kind == enumitem_type::Interface ||
				  type->kind == enumitem_type::Closure;

	return is_fat ? priv::fat_size : 1;
}

std::int64_t emitter::get_alignment(const typeinfo* type)
{
	if (type->kind == enumitem_type::Array)
	{
		return get_alignment(type->element);
	}

	if (type->kind == enumitem_type::Struct || type->kind == enumitem_type::Enum)
	{
		return get_layout(type, type->declaration->span).alignment;
	}

	return std::min(get_size(type), priv::pointer_size);
}

bool emitter::is_memory(const typeinfo* type)
{
	if (type->kind == enumitem_type::Struct || type->kind == enumitem_type::Array)
	{
		return true;
	}

	return type->kind == enumitem_type::Enum && get_layout(type, type->declaration->span).has_payload;
}

bool emitter::is_droppable(const typeinfo* type)
{
	if (type->kind == enumitem_type::Class || type->kind == enumitem_type::Interface || type->kind == enumitem_type::Closure)
	{
		return true;
	}

	if (type->kind == enumitem_type::Array)
	{
		return is_droppable(type->element);
	}

	if (type->kind == enumitem_type::Struct)
	{
		const std::vector<function_ptr>& methods = type->declaration->methods;
		if (std::ranges::any_of(methods,
				[](const function_ptr& method)
				{
					return method->name == "drop" && method->parameters.empty();
				}))
		{
			return true;
		}

		return std::ranges::any_of(get_layout(type, type->declaration->span).fields,
			[&](const fieldinfo& field)
			{
				return is_droppable(field.type);
			});
	}

	if (type->kind != enumitem_type::Enum)
	{
		return false;
	}

	for (const variantinfo& variant : get_layout(type, type->declaration->span).variants)
	{
		if (std::ranges::any_of(variant.payload,
				[&](const fieldinfo& field)
				{
					return is_droppable(field.type);
				}))
		{
			return true;
		}
	}

	return false;
}

bool emitter::is_default_constructible(const typeinfo* type)
{
	if (type->kind == enumitem_type::Class)
	{
		return false;
	}

	if (type->kind == enumitem_type::Interface || type->kind == enumitem_type::Reference || type->kind == enumitem_type::Function ||
		type->kind == enumitem_type::Closure)
	{
		return false;
	}

	if (type->kind == enumitem_type::Array)
	{
		return is_default_constructible(type->element);
	}

	if (type->kind == enumitem_type::Enum)
	{
		const layoutinfo& layout = get_layout(type, type->declaration->span);

		return !layout.variants.empty() && layout.variants[0].payload.empty();
	}

	if (type->kind != enumitem_type::Struct)
	{
		return true;
	}

	bool has_constructor = false;

	for (const function_ptr& method : type->declaration->methods)
	{
		if (method->name != "init")
		{
			continue;
		}

		has_constructor = true;
		if (std::ranges::all_of(method->parameters,
				[](const parameterinfo& parameter)
				{
					return parameter.fallback != nullptr;
				}))
		{
			return true;
		}
	}

	if (has_constructor)
	{
		return false;
	}

	return std::ranges::all_of(get_layout(type, type->declaration->span).fields,
		[&](const fieldinfo& field)
		{
			return field.syntax->fallback || is_default_constructible(field.type);
		});
}

bool emitter::is_subclass(const typeinfo* type, const typeinfo* base)
{
	while (type)
	{
		if (type == base)
		{
			return true;
		}

		if (type->kind != enumitem_type::Class)
		{
			return false;
		}

		type = get_layout(type, type->declaration->span).base;
	}

	return false;
}

bool emitter::has_interface(const typeinfo* type, const typeinfo* interface)
{
	return type->kind == enumitem_type::Class && std::ranges::contains(get_layout(type, type->declaration->span).interfaces, interface);
}

bool emitter::is_numeric(const typeinfo* type) const
{
	return type && (type->kind == enumitem_type::Integer || type->kind == enumitem_type::Float);
}

std::string emitter::get_llvm(const typeinfo* type)
{
	if (type->kind == enumitem_type::Boolean)
	{
		return "i1";
	}

	if (type->kind == enumitem_type::Integer)
	{
		return std::format("i{}", type->bits);
	}

	if (type->kind == enumitem_type::Float)
	{
		return type->bits == 32 ? "float" : "double";
	}

	if (type->kind == enumitem_type::Slice || type->kind == enumitem_type::String)
	{
		return "{ ptr, i64 }";
	}

	if (type->kind == enumitem_type::Interface || type->kind == enumitem_type::Closure)
	{
		return "{ ptr, ptr }";
	}

	if (priv::relevant_pointers.contains(type->kind))
	{
		return "ptr";
	}

	if (is_memory(type))
	{
		return std::format("[{} x i8]", get_size(type));
	}

	if (type->kind == enumitem_type::Enum)
	{
		return get_llvm(get_layout(type, type->declaration->span).underlying);
	}

	return "void";
}

std::string emitter::get_storage(const typeinfo* type)
{
	return type->kind == enumitem_type::Boolean ? "i8" : get_llvm(type);
}

bool emitter::set_bindings(const typesyntaxinfo& pattern, const typeinfo* type, const std::vector<std::string>& generics,
	const environmentinfo& environment, std::map<std::string, const typeinfo*>& bindings)
{
	if (pattern.kind == enumitem_typesyntax::Name)
	{
		if (pattern.qualifier.empty() && std::ranges::contains(generics, pattern.name))
		{
			return bindings.emplace(pattern.name, type).first->second == type;
		}

		if (pattern.arguments.empty())
		{
			return get_type(pattern, environment) == type;
		}

		const moduleinfo* module = pattern.qualifier.empty() ? environment.module : find_module(pattern.qualifier, environment.module);
		const declarationinfo* declaration = module ? find_declaration(pattern.name, module) : nullptr;
		if (type->kind == enumitem_type::Class && type->declaration != declaration)
		{
			const typeinfo* base = get_layout(type, pattern.span).base;

			return base && set_bindings(pattern, base, generics, environment, bindings);
		}

		if (!declaration || type->declaration != declaration || type->arguments.size() != pattern.arguments.size())
		{
			return false;
		}

		bool is_matched = true;

		for (std::size_t index = 0; index < pattern.arguments.size(); ++index)
		{
			is_matched = set_bindings(*pattern.arguments[index], type->arguments[index], generics, environment, bindings) && is_matched;
		}

		return is_matched;
	}

	if (pattern.kind == enumitem_typesyntax::Optional)
	{
		const typeinfo* element = is_core(type, "Option") ? type->arguments[0] : type;

		return set_bindings(*pattern.arguments[0], element, generics, environment, bindings);
	}

	if (pattern.kind == enumitem_typesyntax::Slice)
	{
		if (type->kind == enumitem_type::Struct)
		{
			std::optional<methodinfo> view = find_method(type, "op view");
			if (view)
			{
				type = get_type(*view->function->returns, view->environment);
			}
		}

		bool is_sequence = type->kind == enumitem_type::Slice || type->kind == enumitem_type::Array;

		return is_sequence && set_bindings(*pattern.arguments[0], type->element, generics, environment, bindings);
	}

	if (pattern.kind == enumitem_typesyntax::Function)
	{
		enumitem_type kind = pattern.name == priv::raw_mark ? enumitem_type::Function : enumitem_type::Closure;
		if (type->kind != kind || type->arguments.size() + 1 != pattern.arguments.size())
		{
			return false;
		}

		for (std::size_t index = 0; index < type->arguments.size(); ++index)
		{
			if (!set_bindings(*pattern.arguments[index], type->arguments[index], generics, environment, bindings))
			{
				return false;
			}
		}

		if (!pattern.arguments.back())
		{
			return type->returns->kind == enumitem_type::Void;
		}

		return set_bindings(*pattern.arguments.back(), type->returns, generics, environment, bindings);
	}

	const std::unordered_map<enumitem_typesyntax, enumitem_type> relevant_wrappers = {
		{enumitem_typesyntax::Pointer, enumitem_type::Pointer}, {enumitem_typesyntax::Array, enumitem_type::Array},
		{enumitem_typesyntax::Reference, enumitem_type::Reference}};

	return relevant_wrappers.at(pattern.kind) == type->kind &&
		   set_bindings(*pattern.arguments[0], type->element, generics, environment, bindings);
}

namespace
{
namespace priv
{
std::string make_key(const typeinfo& type)
{
	std::string key = std::format("{}:{}:{}:{}:{}:{}:{}", static_cast<int>(type.kind), type.bits, type.is_signed, type.length,
		static_cast<const void*>(type.element), static_cast<const void*>(type.returns), static_cast<const void*>(type.declaration));

	for (const typeinfo* argument : type.arguments)
	{
		key += std::format(",{}", static_cast<const void*>(argument));
	}

	for (enumitem_mode mode : type.modes)
	{
		key += std::format(";{}", static_cast<int>(mode));
	}

	return key;
}

std::int64_t get_aligned(std::int64_t value, std::int64_t alignment)
{
	return (value + alignment - 1) / alignment * alignment;
}
}
}

}
