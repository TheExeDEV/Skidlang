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
const std::set<std::string_view> relevant_kernel_libraries = {"ntoskrnl.exe", "hal.dll", "ci.dll"};

constexpr std::string_view entry_symbol = "skid_entry";
constexpr std::string_view target_description = "target triple = \"x86_64-pc-windows-msvc\"\n";
constexpr std::string_view memory_functions = "declare void @llvm.memcpy.p0.p0.i64(ptr, ptr, i64, i1)\n"
											  "declare void @llvm.memmove.p0.p0.i64(ptr, ptr, i64, i1)\n"
											  "declare void @llvm.memset.p0.i64(ptr, i8, i64, i1)\n";
constexpr std::string_view attributes = "attributes #0 = { nounwind uwtable }\nattributes #1 = { cold noinline nounwind uwtable }\n";
constexpr std::int64_t pointer_size = 8;
constexpr std::int64_t first_slot = 2;

const std::set<std::string_view> relevant_memory_symbols = {
	"memcpy", "memmove", "memset", "memcmp", "memchr", "strlen", "wcslen", "__chkstk"};
const std::set<std::string_view> relevant_math_symbols = {"fmod", "fmodf", "floor", "floorf", "ceil", "ceilf", "trunc", "truncf", "round",
	"roundf", "sin", "sinf", "cos", "cosf", "tan", "tanf", "exp", "expf", "log", "logf", "pow", "powf", "fma", "fmaf", "exp2", "exp2f",
	"ldexp", "ldexpf", "sqrt", "sqrtf"};
}
}

emitter::emitter(diagnostics& output, const workspace& space) : output(output), space(space)
{
	add_builtins();
}

result<unitinfo> emitter::make_unit()
{
	for (const std::unique_ptr<moduleinfo>& module : space.get_modules())
	{
		for (const declaration_ptr& declaration : module->declarations)
		{
			if (declaration->kind == enumitem_declaration::Extension)
			{
				extensions.push_back(declaration.get());
			}

			for (const typesyntax_ptr& base : declaration->bases)
			{
				const moduleinfo* scope = base->qualifier.empty() ? module.get() : find_module(base->qualifier, module.get());
				frame.environment.module = module.get();
				const declarationinfo* parent = find_declaration(base->name, scope);
				if (parent)
				{
					parents.insert(parent);
				}
			}
		}
	}

	add_declarations();
	add_entry();

	while (!pending.empty() || !generated.empty())
	{
		if (!generated.empty())
		{
			std::function<void()> action = std::move(generated.back());
			generated.pop_back();
			action();

			continue;
		}

		std::string symbol = std::move(pending.back());
		pending.pop_back();
		add_function(instances.at(symbol));
	}

	if (output.has_errors())
	{
		return result<unitinfo>::make_failure("the program has errors");
	}

	add_runtime_externals();
	unitinfo unit;
	unit.code = std::string(priv::target_description) + "@_fltused = dso_local global i32 1\n" + std::string(priv::memory_functions);

	for (const std::pair<const std::string, std::string>& entry : declared)
	{
		unit.code += entry.second + "\n";
	}

	unit.code += globals + functions + std::string(priv::attributes);
	unit.externals = std::move(externals);
	unit.exports = std::move(exports);

	return result<unitinfo>::make_success(std::move(unit));
}

void emitter::add_runtime_externals()
{
	bool is_driver = space.get_options().output == enumitem_output::Driver;

	for (std::string_view symbol : priv::relevant_memory_symbols)
	{
		externals.push_back({std::string(symbol), is_driver ? "ntoskrnl.exe" : "ntdll.dll"});
	}

	if (is_driver)
	{
		return;
	}

	for (std::string_view symbol : priv::relevant_math_symbols)
	{
		externals.push_back({std::string(symbol), "ucrtbase.dll"});
	}
}

void emitter::add_declarations()
{
	for (const std::unique_ptr<moduleinfo>& module : space.get_modules())
	{
		for (const declaration_ptr& declaration : module->declarations)
		{
			set_frame({module.get(), {}, nullptr}, get_simple(enumitem_type::Void));
			if (declaration->kind == enumitem_declaration::Global)
			{
				add_global_name(*declaration);
			}

			bool is_exported = declaration->kind == enumitem_declaration::Function && declaration->function->is_exported;
			if (module->is_root || is_exported)
			{
				add_checked_declaration(*declaration);
			}
		}
	}

	generated.push_back(
		[this]()
		{
			add_global_functions();
		});
}

void emitter::add_checked_declaration(const declarationinfo& declaration)
{
	if (!declaration.generics.empty())
	{
		return;
	}

	environmentinfo environment{declaration.module, {}, nullptr};
	if (declaration.kind == enumitem_declaration::Function)
	{
		const functioninfo& function = *declaration.function;
		if (function.is_external || !function.generics.empty())
		{
			return;
		}

		add_instance(function, environment, nullptr, declaration.module->name + "." + function.name);

		return;
	}

	const std::set<enumitem_declaration> relevant_kinds = {
		enumitem_declaration::Struct, enumitem_declaration::Class, enumitem_declaration::Enum, enumitem_declaration::Extension};
	if (!relevant_kinds.contains(declaration.kind))
	{
		return;
	}

	const typeinfo* type =
		declaration.kind == enumitem_declaration::Extension ? get_type(*declaration.type, environment) : get_nominal(declaration, {});
	if (type->kind == enumitem_type::Error)
	{
		return;
	}

	if (declaration.kind != enumitem_declaration::Extension)
	{
		environment = get_environment(type);
	}

	environment.owner = type;
	get_size(type);
	if (type->kind == enumitem_type::Class)
	{
		const layoutinfo& layout = get_layout(type, declaration.span);

		for (const slotinfo& slot : layout.slots)
		{
			if (slot.function->is_abstract && !declaration.is_abstract)
			{
				add_failure(declaration.span, std::format("'{}' does not implement '{}'", type->name, slot.name));
			}
		}

		std::vector<const typeinfo*> interfaces = layout.interfaces;

		for (const typeinfo* interface : interfaces)
		{
			add_interface_table(type, interface);
		}
	}

	for (const function_ptr& method : declaration.methods)
	{
		if (!method->generics.empty() || method->is_abstract)
		{
			continue;
		}

		add_instance(*method, environment, type,
			std::format("{}.{}.{}/{}", declaration.module->name, type->name, method->name, method->parameters.size()));
	}
}

std::string emitter::add_instance(
	const functioninfo& function, const environmentinfo& environment, const typeinfo* self, const std::string& name)
{
	std::string symbol = function.is_exported ? "@" + function.name : std::format("@\"{}\"", strings::to_escaped(name));
	if (instances.contains(symbol))
	{
		return symbol;
	}

	instanceinfo instance;
	instance.function = &function;
	instance.environment = environment;
	instance.environment.owner = self;
	instance.signature = get_signature(function, environment, self);
	instance.symbol = symbol;
	if (function.is_exported)
	{
		exportinfo entry{function.name, instance.signature, {}};

		for (const parameterinfo& parameter : function.parameters)
		{
			entry.names.push_back(parameter.name);
		}

		exports.push_back(std::move(entry));
	}

	instances.emplace(symbol, std::move(instance));
	pending.push_back(symbol);

	return symbol;
}

std::string emitter::add_external(const functioninfo& function, const signatureinfo& signature)
{
	std::string symbol = "@" + function.name;
	if (declared.contains(symbol))
	{
		return symbol;
	}

	bool is_driver = space.get_options().output == enumitem_output::Driver;
	bool is_kernel = function.library.ends_with(".sys") || priv::relevant_kernel_libraries.contains(function.library);
	bool has_closure = std::ranges::any_of(signature.types,
		[](const typeinfo* type)
		{
			return type->kind == enumitem_type::Closure;
		});
	if (has_closure)
	{
		add_failure(function.span, std::format("'{}' is a C function, write its callback as 'extern fn(...)'", function.name));
	}

	if (!function.library.empty() && is_driver != is_kernel)
	{
		std::string_view place = is_driver ? "a driver cannot call it" : "only a driver can call it, build with type 'driver'";
		add_failure(function.span, std::format("'{}' comes from '{}', {}", function.name, function.library, place));
	}

	std::string_view storage = function.library.empty() ? "" : "dllimport ";
	declared[symbol] =
		std::format("declare {}{} {}({}) nounwind", storage, get_return(signature.returns), symbol, get_parameters(signature, false));
	if (!function.library.empty())
	{
		externals.push_back({function.name, function.library});
	}

	return symbol;
}

void emitter::set_frame(const environmentinfo& environment, const typeinfo* returns)
{
	frame = frameinfo();
	frame.environment = environment;
	frame.returns = returns;
	add_scope();
}

void emitter::add_finished_function(const std::string& header)
{
	if (!frame.is_terminated)
	{
		set_terminated("ret void");
	}

	functions += header + " {\nentry:\n" + frame.allocations + frame.body + "}\n\n";
}

std::string emitter::add_generated(const std::string& symbol, std::function<void()> action)
{
	if (known_symbols.insert(symbol).second)
	{
		generated.push_back(std::move(action));
	}

	return std::format("@\"{}\"", strings::to_escaped(symbol));
}

void emitter::add_function(const instanceinfo& source)
{
	const instanceinfo instance = source;
	const functioninfo& function = *instance.function;
	set_frame(instance.environment, instance.signature.returns);
	frame.function = &function;
	frame.self = instance.signature.self;
	frame.is_constructor = function.name == "init" && instance.signature.self;
	if (is_memory(frame.returns))
	{
		frame.return_slot = is_indirect_return(frame.returns) ? "%result" : add_slot(frame.returns);
	}

	add_captured_locals(instance.captures);
	add_parameters(instance);
	if (frame.is_constructor)
	{
		add_constructor_prologue(instance);
	}

	add_block(*function.body);
	if (frame.flow.is_reachable)
	{
		bool is_empty = frame.returns->kind == enumitem_type::Void || frame.returns->kind == enumitem_type::Error;
		if (!is_empty)
		{
			add_failure(function.body->end, std::format("this function must return '{}' in every path", frame.returns->name));
		}

		add_return_value(make_void());
	}
	else if (!frame.is_terminated)
	{
		set_terminated("unreachable");
	}

	bool is_cold = function.name.starts_with("panic") && instance.environment.module == space.get_core();
	std::string_view linkage = function.is_exported ? "dllexport" : "internal";
	add_finished_function(std::format("define {} {} {}({}) #{}", linkage, get_return(instance.signature.returns), instance.symbol,
		get_parameters(instance.signature, true), is_cold ? 1 : 0));
}

void emitter::add_parameters(const instanceinfo& instance)
{
	const signatureinfo& signature = instance.signature;
	if (signature.self)
	{
		const typeinfo* self = signature.self;
		bool is_object = self->kind == enumitem_type::Class;
		bool is_address = !is_object && (is_memory(self) || signature.is_self_mutable);
		std::string address = "%self";
		if (!is_address)
		{
			address = add_slot(self);
			set_value(address, make_value(self, "%self"));
		}

		add_local("self", self, address, signature.is_self_mutable && !is_object, true);
	}

	for (std::size_t index = 0; index < signature.types.size(); ++index)
	{
		const parameterinfo& parameter = instance.function->parameters[index];
		const typeinfo* type = signature.types[index];
		enumitem_mode mode = signature.modes[index];
		std::string address = std::format("%p{}", index);
		bool is_owned = mode == enumitem_mode::Own;
		std::string passed = get_parameter(type, mode, false);
		bool is_direct = mode == enumitem_mode::Mutable || (is_memory(type) && passed == "ptr");
		if (!is_direct)
		{
			std::string slot = add_slot(type);
			if (is_memory(type))
			{
				add_code(std::format("store {} {}, ptr {}, align {}", passed, address, slot, get_alignment(type)));
			}
			else
			{
				set_value(slot, make_value(type, address));
			}

			address = slot;
		}

		add_local(parameter.name, type, address, mode != enumitem_mode::Borrow, !is_owned);
	}
}

void emitter::add_constructor_prologue(const instanceinfo& instance)
{
	const typeinfo* self = instance.signature.self;
	const functioninfo& function = *instance.function;
	bool is_object = self->kind == enumitem_type::Class;
	std::string address = is_object ? add_value("load ptr, ptr " + frame.locals[0].address) : "%self";
	const layoutinfo& layout = get_layout(self, function.span);
	if (layout.base)
	{
		expressioninfo empty;
		empty.span = function.span;
		empty.items.push_back(nullptr);
		add_scope();
		add_initialization(layout.base, address, function.base_call ? *function.base_call : empty);
		rem_scope();
	}
	else if (function.base_call)
	{
		add_failure(function.base_call->span, std::format("'{}' has no base class", self->name));
	}

	std::vector<fieldinfo> fields = layout.fields;

	for (const fieldinfo& field : fields)
	{
		if (field.owner != self)
		{
			continue;
		}

		std::string target = add_offset(address, field.offset);
		enumitem_state state = enumitem_state::Initialized;
		if (field.syntax->fallback)
		{
			add_scope();
			std::size_t hidden = std::exchange(frame.hidden_scopes, frame.scopes.size());
			set_value(target, take_value(add_coerced(*field.syntax->fallback, field.type, enumitem_mode::Own), field.syntax->span));
			frame.hidden_scopes = hidden;
			rem_scope();
		}
		else if (is_default_constructible(field.type))
		{
			add_default_value(field.type, target, field.syntax->span);
		}
		else
		{
			state = enumitem_state::Uninitialized;
		}

		int local = add_local("self." + field.name, field.type, target, true, true);
		localinfo& entry = frame.locals[static_cast<std::size_t>(local)];
		entry.is_field = true;
		if (is_droppable(field.type))
		{
			entry.flag = make_name();
			frame.allocations += std::format("\t{} = alloca i1\n", entry.flag);
		}

		set_state(local, state);
	}
}

void emitter::add_default_function(const typeinfo* type)
{
	set_frame(get_environment(type), get_simple(enumitem_type::Void));
	const layoutinfo& layout = get_layout(type, type->declaration->span);
	if (layout.base)
	{
		expressioninfo empty;
		empty.span = type->declaration->span;
		empty.items.push_back(nullptr);
		add_initialization(layout.base, "%self", empty);
	}

	std::vector<fieldinfo> fields = layout.fields;

	for (const fieldinfo& field : fields)
	{
		if (field.owner != type)
		{
			continue;
		}

		std::string target = add_offset("%self", field.offset);
		add_scope();
		if (field.syntax->fallback)
		{
			set_value(target, take_value(add_coerced(*field.syntax->fallback, field.type, enumitem_mode::Own), field.syntax->span));
		}
		else if (is_default_constructible(field.type))
		{
			add_default_value(field.type, target, field.syntax->span);
		}

		rem_scope();
	}

	add_finished_function(std::format("define internal void @\"default:{}\"(ptr %self) #0", strings::to_escaped(type->name)));
}

void emitter::add_drop_function(const typeinfo* type)
{
	set_frame(get_environment(type), get_simple(enumitem_type::Void));
	const typeinfo* void_type = get_simple(enumitem_type::Void);
	if (type->kind == enumitem_type::Class || type->kind == enumitem_type::Interface)
	{
		std::string object = add_value("load ptr, ptr %place");
		std::string present = make_label("present");
		std::string end = make_label("end");
		add_branch(add_value(std::format("icmp eq ptr {}, null", object)), end, present);
		add_label(present);
		bool is_exact = type->kind == enumitem_type::Class && !parents.contains(type->declaration) && !type->declaration->is_abstract;
		std::string callee;
		if (is_exact)
		{
			callee = add_generated("destroy:" + type->name,
				[this, type]()
				{
					add_destroy_function(type);
				});
		}
		else
		{
			std::string table = add_value("load ptr, ptr " + object);
			callee = add_value("load ptr, ptr " + add_offset(table, priv::pointer_size));
		}

		add_code(std::format("call void {}(ptr {})", callee, object));
		add_core_call("heap_release", {make_value(get_pointer(void_type), object)}, {});
		add_jump(end);
		add_label(end);
	}
	else if (type->kind == enumitem_type::Struct)
	{
		std::optional<methodinfo> method = find_method(type, "drop");
		if (method && method->owner == type && method->function->parameters.empty())
		{
			add_simple_method_call(make_place(type, "%place", true), *method, {}, {});
		}

		std::vector<fieldinfo> fields = get_layout(type, {}).fields;

		for (std::size_t index = fields.size(); index > 0; --index)
		{
			if (is_droppable(fields[index - 1].type))
			{
				add_drop(fields[index - 1].type, add_offset("%place", fields[index - 1].offset));
			}
		}
	}
	else if (type->kind == enumitem_type::Closure)
	{
		add_closure_drop();
	}
	else if (type->kind == enumitem_type::Array)
	{
		std::string start = make_label("loop");
		std::string body = make_label("body");
		std::string end = make_label("end");
		std::string counter = add_slot(get_integer(64, true));
		add_code("store i64 0, ptr " + counter);
		add_jump(start);
		add_label(start);
		std::string current = add_value("load i64, ptr " + counter);
		add_branch(add_value(std::format("icmp ult i64 {}, {}", current, type->length)), body, end);
		add_label(body);
		add_drop(type->element,
			add_value(std::format("getelementptr inbounds [{} x i8], ptr %place, i64 {}", get_size(type->element), current)));
		add_code(std::format("store i64 {}, ptr {}", add_value(std::format("add nuw i64 {}, 1", current)), counter));
		add_jump(start);
		add_label(end);
	}
	else
	{
		add_enum_drop(type);
	}

	add_finished_function(std::format("define internal void @\"drop:{}\"(ptr %place) #0", strings::to_escaped(type->name)));
}

void emitter::add_enum_drop(const typeinfo* type)
{
	const layoutinfo& layout = get_layout(type, {});
	std::string llvm = get_llvm(layout.underlying);
	std::string tag = add_value(std::format("load {}, ptr %place", llvm));
	std::string end = make_label("end");
	std::vector<variantinfo> variants = layout.variants;
	std::int64_t payload_offset = layout.payload_offset;

	for (const variantinfo& variant : variants)
	{
		bool is_owner = std::ranges::any_of(variant.payload,
			[&](const fieldinfo& field)
			{
				return is_droppable(field.type);
			});
		if (!is_owner)
		{
			continue;
		}

		std::string found = make_label("variant");
		std::string next = make_label("next");
		add_branch(add_value(std::format("icmp eq {} {}, {}", llvm, tag, variant.tag)), found, next);
		add_label(found);

		for (const fieldinfo& field : variant.payload)
		{
			if (is_droppable(field.type))
			{
				add_drop(field.type, add_offset("%place", payload_offset + field.offset));
			}
		}

		add_jump(end);
		add_label(next);
	}

	add_jump(end);
	add_label(end);
}

void emitter::add_destroy_function(const typeinfo* type)
{
	set_frame(get_environment(type), get_simple(enumitem_type::Void));
	const layoutinfo& layout = get_layout(type, type->declaration->span);
	const typeinfo* base = layout.base;
	std::vector<fieldinfo> fields = layout.fields;
	std::optional<methodinfo> method = find_method(type, "drop");
	if (method && method->owner == type && method->function->parameters.empty())
	{
		add_simple_method_call(make_value(type, "%object"), *method, {}, {});
	}

	for (std::size_t index = fields.size(); index > 0; --index)
	{
		const fieldinfo& field = fields[index - 1];
		if (field.owner == type && is_droppable(field.type))
		{
			add_drop(field.type, add_offset("%object", field.offset));
		}
	}

	if (base)
	{
		add_code(std::format("call void {}(ptr %object)", add_generated("destroy:" + base->name,
															  [this, base]()
															  {
																  add_destroy_function(base);
															  })));
	}

	add_finished_function(std::format("define internal void @\"destroy:{}\"(ptr %object) #0", strings::to_escaped(type->name)));
}

std::string emitter::add_table(const typeinfo* type)
{
	std::string symbol = "table:" + type->name;
	std::string name = std::format("@\"{}\"", strings::to_escaped(symbol));
	if (!known_symbols.insert(symbol).second)
	{
		return name;
	}

	const layoutinfo& layout = get_layout(type, type->declaration->span);
	const typeinfo* base = layout.base;
	std::vector<slotinfo> slots = layout.slots;
	std::string content = "ptr " + (base ? add_table(base) : "null");
	content += ", ptr " + add_generated("destroy:" + type->name,
							  [this, type]()
							  {
								  add_destroy_function(type);
							  });

	for (const slotinfo& slot : slots)
	{
		std::string entry = "null";
		if (!slot.function->is_abstract)
		{
			environmentinfo environment = get_environment(slot.owner);
			entry = add_instance(*slot.function, environment, slot.owner,
				std::format("{}.{}.{}/{}", environment.module->name, slot.owner->name, slot.name, slot.function->parameters.size()));
		}

		content += ", ptr " + entry;
	}

	globals += std::format("{} = internal constant [{} x ptr] [{}]\n", name, slots.size() + 2, content);

	return name;
}

std::string emitter::add_interface_table(const typeinfo* type, const typeinfo* interface)
{
	std::string symbol = std::format("table:{}:{}", type->name, interface->name);
	std::string name = std::format("@\"{}\"", strings::to_escaped(symbol));
	if (!known_symbols.insert(symbol).second)
	{
		return name;
	}

	std::string content;
	environmentinfo environment = get_environment(interface);
	const std::vector<function_ptr>& methods = interface->declaration->methods;

	for (const function_ptr& method : methods)
	{
		signatureinfo wanted = get_signature(*method, environment, nullptr);
		std::optional<methodinfo> found = find_method(type, method->name);
		signatureinfo actual = found ? get_signature(*found->function, found->environment, nullptr) : signatureinfo();
		bool is_matched = found && actual.types == wanted.types && actual.modes == wanted.modes && actual.returns == wanted.returns;
		if (!is_matched)
		{
			std::string_view reason = found ? "with the wrong signature" : "nowhere";
			add_failure(type->declaration->span,
				std::format("'{}' promises '{}' but defines '{}' {}", type->name, interface->name, method->name, reason));

			return name;
		}

		if (!content.empty())
		{
			content += ", ";
		}

		std::string full =
			std::format("{}.{}.{}/{}", found->environment.module->name, found->owner->name, method->name, method->parameters.size());
		signatureinfo signature = get_signature(*found->function, found->environment, found->owner);
		int slot = found->slot;
		std::string thunk = std::format("thunk:{}:{}", type->name, method->name);
		if (slot >= 0)
		{
			content += "ptr " + add_generated(thunk,
									[this, thunk, signature, slot]()
									{
										add_thunk(thunk, signature, slot);
									});
		}
		else
		{
			content += "ptr " + add_instance(*found->function, found->environment, found->owner, full);
		}
	}

	globals += std::format("{} = internal constant [{} x ptr] [{}]\n", name, methods.size(), content);

	return name;
}

void emitter::add_thunk(const std::string& symbol, const signatureinfo& signature, int slot)
{
	set_frame({}, signature.returns);
	std::string parameters = get_parameters(signature, true);
	std::string returns = get_return(signature.returns);
	std::string table = add_value("load ptr, ptr %self");
	std::string callee = add_value("load ptr, ptr " + add_offset(table, (slot + priv::first_slot) * priv::pointer_size));
	std::string code = std::format("musttail call {} {}({})", returns, callee, parameters);
	if (returns == "void")
	{
		add_code(code);
		set_terminated("ret void");
	}
	else
	{
		set_terminated(std::format("ret {} {}", returns, add_value(code)));
	}

	add_finished_function(std::format("define internal {} @\"{}\"({}) #0", returns, strings::to_escaped(symbol), parameters));
}

std::string emitter::add_name_function(const typeinfo* type)
{
	std::string symbol = "name:" + type->name;

	return add_generated(symbol,
		[this, type, symbol]()
		{
			set_frame({}, get_simple(enumitem_type::String));
			const layoutinfo& layout = get_layout(type, {});
			std::string llvm = get_llvm(type);
			std::string cases;
			std::string blocks;
			std::set<std::int64_t> tags;

			for (const variantinfo& variant : layout.variants)
			{
				if (!tags.insert(variant.tag).second)
				{
					continue;
				}

				std::string label = make_label("name");
				cases += std::format(" {} {}, label %{}", llvm, variant.tag, label);
				blocks +=
					std::format("{}:\n\tret {{ ptr, i64 }} {{ ptr {}, i64 {} }}\n", label, add_text(variant.name), variant.name.size());
			}

			functions += std::format(
				"define internal {{ ptr, i64 }} @\"{}\"({} %value) #0 {{\nentry:\n\tswitch {} %value, label %other [{} ]\n{}other:\n"
				"\tret {{ ptr, i64 }} {{ ptr {}, i64 1 }}\n}}\n\n",
				strings::to_escaped(symbol), llvm, llvm, cases, blocks, add_text("?"));
		});
}

std::string emitter::add_text(const std::string& text)
{
	const std::map<std::string, std::string>::const_iterator found = texts.find(text);
	if (found != texts.end())
	{
		return found->second;
	}

	std::string name = std::format("@text.{}", texts.size());
	texts[text] = name;
	globals += std::format("{} = private unnamed_addr constant [{} x i8] c\"{}\\00\"\n", name, text.size() + 1, strings::to_escaped(text));

	return name;
}

std::string emitter::add_wide_text(const std::string& text)
{
	std::string key = "wide:" + text;
	const std::map<std::string, std::string>::const_iterator found = declared.find(key);
	std::string name = std::format("@wide.{}", strings::to_hexadecimal(strings::get_hash(text, text.size())));
	if (found != declared.end())
	{
		return name;
	}

	std::string content;
	std::vector<std::uint16_t> units = strings::to_wide(text);
	units.push_back(0);

	for (std::uint16_t unit : units)
	{
		content += std::format("{}i16 {}", content.empty() ? "" : ", ", unit);
	}

	declared[key] = std::format("{} = private unnamed_addr constant [{} x i16] [{}]", name, units.size(), content);

	return name;
}

bool emitter::is_static_initializer(const expressioninfo& expression, const typeinfo* type) const
{
	const std::unordered_map<enumitem_expression, enumitem_type> relevant_pairs = {{enumitem_expression::Boolean, enumitem_type::Boolean},
		{enumitem_expression::String, enumitem_type::String}, {enumitem_expression::Array, enumitem_type::Array},
		{enumitem_expression::ArrayRepeat, enumitem_type::Array}};
	if (expression.kind == enumitem_expression::Null)
	{
		return true;
	}

	const std::unordered_map<enumitem_expression, enumitem_type>::const_iterator found = relevant_pairs.find(expression.kind);

	return found != relevant_pairs.end() && found->second == type->kind;
}

const typeinfo* emitter::get_global_type(const declarationinfo& declaration)
{
	if (declaration.type)
	{
		return get_type(*declaration.type, {declaration.module, {}, nullptr});
	}

	frameinfo outer = frame;
	set_frame({declaration.module, {}, nullptr}, get_simple(enumitem_type::Void));
	const typeinfo* type = get_expression_type(*declaration.value);
	frame = std::move(outer);

	return type;
}

std::string emitter::add_global_name(const declarationinfo& declaration)
{
	std::string symbol = std::format("{}.{}", declaration.module->name, declaration.name);
	std::string name = std::format("@\"global:{}\"", symbol);
	if (!known_symbols.insert("global:" + symbol).second)
	{
		return name;
	}

	const typeinfo* type = get_global_type(declaration);
	if (type->kind == enumitem_type::Error)
	{
		return name;
	}

	environmentinfo environment{declaration.module, {}, nullptr};
	bool is_constant = declaration.kind == enumitem_declaration::Constant;
	bool is_static =
		declaration.value && (is_static_initializer(*declaration.value, type) || get_constant(*declaration.value, environment).is_valid);
	std::string value = get_storage(type) + " zeroinitializer";
	if (is_static || is_constant)
	{
		value = get_initializer(*declaration.value, type, environment);
	}
	else if (declaration.value || is_memory(type))
	{
		dynamic_globals.push_back(&declaration);
	}

	if (!declaration.value && !is_default_constructible(type))
	{
		add_failure(declaration.span, std::format("'{}' needs a starting value", declaration.name));
	}

	globals += std::format("{} = internal {} {}, align {}\n", name, is_constant ? "constant" : "global", value, get_alignment(type));

	return name;
}

void emitter::add_global_functions()
{
	set_frame({space.get_core(), {}, nullptr}, get_simple(enumitem_type::Void));

	for (const declarationinfo* declaration : dynamic_globals)
	{
		frame.environment.module = declaration->module;
		const typeinfo* type = get_global_type(*declaration);
		std::string address = add_global_name(*declaration);
		add_scope();
		if (declaration->value)
		{
			set_value(address, take_value(add_coerced(*declaration->value, type, enumitem_mode::Own), declaration->span));
		}
		else
		{
			add_default_value(type, address, declaration->span);
		}

		rem_scope();
	}

	add_finished_function("define internal void @\"globals:start\"() #0");
	set_frame({space.get_core(), {}, nullptr}, get_simple(enumitem_type::Void));

	for (std::size_t index = dynamic_globals.size(); index > 0; --index)
	{
		add_drop(get_global_type(*dynamic_globals[index - 1]), add_global_name(*dynamic_globals[index - 1]));
	}

	add_finished_function("define internal void @\"globals:stop\"() #0");
}

void emitter::add_entry()
{
	using entry_writer = void (emitter::*)();
	const std::unordered_map<enumitem_output, entry_writer> relevant_entries = {{enumitem_output::Executable, &emitter::add_program_entry},
		{enumitem_output::Library, &emitter::add_library_entry}, {enumitem_output::Driver, &emitter::add_driver_entry}};
	set_frame({space.get_core(), {}, nullptr}, get_simple(enumitem_type::Void));
	if (space.get_options().is_test)
	{
		add_test_entry();
	}
	else if (space.get_options().output != enumitem_output::Package)
	{
		(this->*relevant_entries.at(space.get_options().output))();
	}
}

void emitter::add_program_entry()
{
	const moduleinfo* module = space.get_entry();
	const std::unordered_map<std::string, const declarationinfo*>::const_iterator found = module->symbols.find("main");
	if (found == module->symbols.end() || !found->second->function || !found->second->function->parameters.empty())
	{
		add_failure({}, std::format("'{}' needs 'fn main()'", module->path));

		return;
	}

	const functioninfo& function = *found->second->function;
	environmentinfo environment{module, {}, nullptr};
	signatureinfo signature = get_signature(function, environment, nullptr);
	bool is_plain = signature.returns->kind == enumitem_type::Void || signature.returns->kind == enumitem_type::Never;
	if (!is_plain && signature.returns->kind != enumitem_type::Integer)
	{
		add_failure(function.span, "'main' returns nothing or an integer");

		return;
	}

	add_core_call("runtime_start", {}, {});
	add_code("call void @\"globals:start\"()");
	valueinfo value = add_raw_call(add_instance(function, environment, nullptr, module->name + ".main"), signature, {});
	const typeinfo* integer = get_integer(64, true);
	valueinfo code = is_plain ? make_value(integer, "0") : value;
	if (!is_plain && value.type->bits < 64)
	{
		code = make_value(integer, add_value(std::format("sext {} {} to i64", get_llvm(value.type), value.text)));
	}

	if (!is_plain && value.type->bits == 64)
	{
		code.type = integer;
	}

	add_code("call void @\"globals:stop\"()");
	add_core_call("runtime_stop", {code}, {});
	add_finished_function(std::format("define dso_local void @{}() #0", priv::entry_symbol));
}

void emitter::add_test_entry()
{
	add_core_call("runtime_start", {}, {});
	add_code("call void @\"globals:start\"()");
	const typeinfo* void_type = get_simple(enumitem_type::Void);

	for (const std::unique_ptr<moduleinfo>& module : space.get_modules())
	{
		if (!module->is_root)
		{
			continue;
		}

		for (const declaration_ptr& declaration : module->declarations)
		{
			if (declaration->kind != enumitem_declaration::Test)
			{
				continue;
			}

			std::string symbol = add_instance(*declaration->function, {module.get(), {}, nullptr}, nullptr,
				std::format("{}.{}", module->name, declaration->function->name));
			valueinfo name = make_value(get_simple(enumitem_type::String),
				std::format("{{ ptr {}, i64 {} }}", add_text(declaration->name), declaration->name.size()));
			add_core_call("run_test", {name, make_value(get_function_type({}, {}, void_type, true), symbol)}, declaration->span);
		}
	}

	add_code("call void @\"globals:stop\"()");
	add_core_call("finish_tests", {}, {});
	add_finished_function(std::format("define dso_local void @{}() #0", priv::entry_symbol));
}

void emitter::add_library_entry()
{
	const typeinfo* reason = get_integer(32, false);
	const typeinfo* instance = get_pointer(get_simple(enumitem_type::Void));
	std::string load_label = make_label("load");
	std::string call_label = make_label("call");
	std::string stop_label = make_label("stop");
	std::string end = make_label("end");
	add_branch(add_value("icmp eq i32 %p1, 1"), load_label, call_label);
	add_label(load_label);
	add_core_call("runtime_start", {}, {});
	add_code("call void @\"globals:start\"()");
	add_jump(call_label);
	add_label(call_label);
	const moduleinfo* module = space.get_entry();
	const std::unordered_map<std::string, const declarationinfo*>::const_iterator found = module->symbols.find("library_main");
	if (found != module->symbols.end() && found->second->function)
	{
		const functioninfo& function = *found->second->function;
		signatureinfo signature = get_signature(function, {module, {}, nullptr}, nullptr);
		if (signature.types != std::vector<const typeinfo*>{instance, reason} || signature.returns->kind != enumitem_type::Void)
		{
			add_failure(function.span, "write it as 'fn library_main(instance: *void, reason: u32)'");

			return;
		}

		add_raw_call(
			add_instance(function, {module, {}, nullptr}, nullptr, module->name + ".library_main"), signature, {"ptr %p0", "i32 %p1"});
	}

	add_branch(add_value("icmp eq i32 %p1, 0"), stop_label, end);
	add_label(stop_label);
	add_code("call void @\"globals:stop\"()");
	add_jump(end);
	add_label(end);
	set_terminated("ret i32 1");
	add_finished_function(std::format("define dso_local i32 @{}(ptr %p0, i32 %p1, ptr %p2) #0", priv::entry_symbol));
}

void emitter::add_driver_entry()
{
	const moduleinfo* module = space.get_entry();
	const std::unordered_map<std::string, const declarationinfo*>::const_iterator found = module->symbols.find("driver_main");
	const functioninfo* function = found == module->symbols.end() ? nullptr : found->second->function.get();
	signatureinfo signature = function ? get_signature(*function, {module, {}, nullptr}, nullptr) : signatureinfo();
	bool is_matched = function && signature.types.size() == 2 && signature.returns == get_integer(32, true) &&
					  std::ranges::all_of(signature.types,
						  [](const typeinfo* type)
						  {
							  return type->kind == enumitem_type::Pointer;
						  });
	if (!is_matched)
	{
		add_failure(
			function ? function->span : spaninfo(), "a driver needs 'fn driver_main(driver: *DriverObject, path: *UnicodeString) -> i32'");

		return;
	}

	add_code("call void @\"globals:start\"()");
	valueinfo value = add_raw_call(
		add_instance(*function, {module, {}, nullptr}, nullptr, module->name + ".driver_main"), signature, {"ptr %p0", "ptr %p1"});
	set_terminated("ret i32 " + value.text);
	add_finished_function(std::format("define dso_local i32 @{}(ptr %p0, ptr %p1) #0", priv::entry_symbol));
}

}
