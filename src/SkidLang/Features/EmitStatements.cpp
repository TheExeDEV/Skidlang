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

const std::unordered_map<enumitem_statement, emitter::statement_handler> emitter::relevant_statements = {
	{enumitem_statement::Let, &emitter::add_variable}, {enumitem_statement::Expression, &emitter::add_expression_statement},
	{enumitem_statement::Assign, &emitter::add_assignment}, {enumitem_statement::If, &emitter::add_if},
	{enumitem_statement::While, &emitter::add_while}, {enumitem_statement::Loop, &emitter::add_loop},
	{enumitem_statement::For, &emitter::add_for}, {enumitem_statement::Return, &emitter::add_return},
	{enumitem_statement::Break, &emitter::add_break}, {enumitem_statement::Continue, &emitter::add_continue},
	{enumitem_statement::Defer, &emitter::add_defer}, {enumitem_statement::Block, &emitter::add_nested_block},
	{enumitem_statement::When, &emitter::add_nested_block}};

void emitter::add_block(const blockinfo& block)
{
	add_scope();

	for (const statement_ptr& statement : block.statements)
	{
		add_statement(*statement);
	}

	rem_scope();
}

void emitter::add_statement(const statementinfo& statement)
{
	(this->*relevant_statements.at(statement.kind))(statement);
}

void emitter::add_variable(const statementinfo& statement)
{
	add_scope();
	const typeinfo* type = statement.type ? get_type(*statement.type, frame.environment) : nullptr;
	std::string address;
	int root = -1;
	bool is_initialized = true;
	if (!statement.items.empty())
	{
		valueinfo value = type ? add_coerced(*statement.items[0], type, enumitem_mode::Own) : add_expression(*statement.items[0]);
		if (!type)
		{
			type = value.type;
		}

		if (type->kind == enumitem_type::Null)
		{
			value = add_failure(statement.span, std::format("write a type for '{}', 'null' alone has none", statement.text));
		}

		if (type->kind == enumitem_type::Void)
		{
			value = add_failure(statement.span, "this expression has no value");
		}

		type = value.type->kind == enumitem_type::Error ? value.type : type;
		value = take_value(value, statement.items[0]->span);
		check_view(value, frame.scopes.size() - 1, statement.items[0]->span);
		root = value.root;
		address = add_slot(type);
		set_value(address, value);
	}
	else
	{
		address = add_slot(type);
		is_initialized = is_default_constructible(type);
		if (is_initialized)
		{
			add_default_value(type, address, statement.span);
		}
	}

	rem_scope();
	int local = add_local(statement.text, type, address, statement.is_mutable, false);
	if (is_rooted(type))
	{
		frame.locals[static_cast<std::size_t>(local)].root = root;
	}

	if (!is_initialized)
	{
		set_state(local, enumitem_state::Uninitialized);
	}
}

void emitter::add_expression_statement(const statementinfo& statement)
{
	add_scope();
	const expressioninfo& expression = *statement.items[0];
	bool is_match = expression.kind == enumitem_expression::Match;
	get_borrowed(add_expression(expression, is_match ? get_simple(enumitem_type::Void) : nullptr));
	const std::set<enumitem_expression> relevant_effects = {enumitem_expression::Call, enumitem_expression::Match, enumitem_expression::New,
		enumitem_expression::Propagate, enumitem_expression::If};
	if (!relevant_effects.contains(expression.kind))
	{
		add_failure(expression.span, "this expression does nothing");
	}

	rem_scope();
}

void emitter::add_assignment(const statementinfo& statement)
{
	add_scope();
	const expressioninfo& target = *statement.items[0];
	bool is_simple = statement.text.empty();
	int local = -1;
	if (target.kind == enumitem_expression::Name && target.types.empty())
	{
		local = find_local(target.text);
	}

	bool is_self_field =
		target.kind == enumitem_expression::Member && target.items[0]->kind == enumitem_expression::Name && target.items[0]->text == "self";
	if (is_self_field && frame.is_constructor)
	{
		local = find_local("self." + target.text);
	}

	enumitem_state state = local >= 0 ? get_state(local) : enumitem_state::Initialized;
	bool is_first = is_simple && local >= 0 && state != enumitem_state::Initialized;
	valueinfo place;
	if (is_first)
	{
		const localinfo& found = frame.locals[static_cast<std::size_t>(local)];
		place = make_place(found.type, found.address, found.is_mutable || state == enumitem_state::Uninitialized);
	}
	else
	{
		place = add_expression(target);
	}

	if (place.type->kind == enumitem_type::Error)
	{
		rem_scope();

		return;
	}

	if (!place.is_place || place.is_owned)
	{
		add_failure(target.span, "this is not something that can be assigned");
	}
	else if (!place.is_mutable)
	{
		add_failure(target.span, target.kind == enumitem_expression::Name
									 ? local >= 0 && frame.locals[static_cast<std::size_t>(local)].is_captured
										   ? std::format("'{}' is a copy that this lambda keeps, it cannot change here", target.text)
										   : std::format("'{}' cannot change, declare it with 'var'", target.text)
									 : "this value cannot change, it belongs to a 'let' variable or a borrowed parameter");
	}

	valueinfo value;
	if (is_simple)
	{
		value = take_value(add_coerced(*statement.items[1], place.type, enumitem_mode::Own), statement.items[1]->span);
	}
	else
	{
		std::optional<methodinfo> method = place.type->declaration ? find_method(place.type, "op " + statement.text + "=") : std::nullopt;
		valueinfo right = add_expression(*statement.items[1], place.type);
		if (method)
		{
			add_simple_method_call(place, *method, {right}, statement.span);
			rem_scope();

			return;
		}

		value = add_operation(statement.text, place, right, statement.span);
		constantinfo constant = get_constant(*statement.items[1], frame.environment);
		bool is_narrow = is_numeric(place.type) && is_numeric(value.type) && place.type != value.type && constant.is_valid;
		if (is_narrow)
		{
			value = add_operation(statement.text, place, add_constant(constant, place.type, statement.span), statement.span);
		}

		value = take_value(coerce(value, place.type, statement.span, enumitem_mode::Own), statement.span);
	}

	if (value.type->kind != enumitem_type::Error)
	{
		if (is_droppable(place.type) && local >= 0)
		{
			apply_cleanup({local, nullptr});
		}
		else
		{
			add_drop(place.type, place.text);
		}

		set_value(place.text, value);
		if (local >= 0)
		{
			set_state(local, enumitem_state::Initialized);
		}

		check_view(value, local >= 0 ? frame.locals[static_cast<std::size_t>(local)].depth : frame.scopes.size() - 1, statement.span);
		if (local >= 0 && is_rooted(place.type))
		{
			frame.locals[static_cast<std::size_t>(local)].root = value.root;
		}
	}

	rem_scope();
}

bool emitter::is_always_true(const expressioninfo& expression) const
{
	return expression.kind == enumitem_expression::Boolean && expression.is_marked;
}

void emitter::add_condition(const expressioninfo& expression, const std::string& first, const std::string& second)
{
	if (expression.kind != enumitem_expression::LetCondition)
	{
		add_scope();
		valueinfo value = load(add_coerced(expression, get_simple(enumitem_type::Boolean), enumitem_mode::Borrow, true));
		rem_scope();
		add_branch(value.type->kind == enumitem_type::Error ? "false" : value.text, first, second);

		return;
	}

	valueinfo subject = add_expression(*expression.items[0]);
	if (subject.type->kind == enumitem_type::Pointer)
	{
		subject = load(subject);
		add_branch(add_value(std::format("icmp ne ptr {}, null", subject.text)), first, second);
		add_label(first);
		std::string slot = add_slot(subject.type);
		set_value(slot, subject);
		add_local(expression.text, subject.type, slot, false, true);

		return;
	}

	if (!is_core(subject.type, "Option"))
	{
		if (subject.type->kind != enumitem_type::Error)
		{
			add_failure(
				expression.span, std::format("'let' in a condition needs an optional or a pointer, found '{}'", subject.type->name));
		}

		add_branch("false", first, second);
		add_label(first);
		add_local(expression.text, get_simple(enumitem_type::Error), "null", false, true);

		return;
	}

	subject = get_borrowed(subject);
	std::string tag = add_value(std::format("load i32, ptr {}", subject.text));
	add_branch(add_value(std::format("icmp ne i32 {}, 0", tag)), first, second);
	add_label(first);
	std::string address = add_offset(subject.text, get_layout(subject.type, expression.span).payload_offset);
	add_local(expression.text, subject.type->arguments[0], address, subject.is_mutable, true);
}

void emitter::add_if(const statementinfo& statement)
{
	std::string first = make_label("then");
	std::string second = make_label("else");
	std::string end = make_label("end");
	const expressioninfo& condition = *statement.items[0];
	bool is_binding = condition.kind == enumitem_expression::LetCondition;
	add_scope();
	add_scope();
	add_condition(condition, first, second);
	if (!is_binding)
	{
		add_label(first);
	}

	flowinfo before = frame.flow;
	add_block(*statement.blocks[0]);
	std::map<std::string, int> names = std::exchange(frame.scopes.back().names, {});
	bool has_temporaries = !frame.scopes.back().cleanups.empty();
	flowinfo after = frame.flow;
	add_jump(end);
	frame.flow = before;
	add_label(second);
	if (statement.blocks.size() > 1)
	{
		add_block(*statement.blocks[1]);
	}

	add_jump(end);
	set_merged(after);
	add_label(end);
	if (has_temporaries && !frame.flow.is_reachable)
	{
		frame.scopes.back().cleanups.clear();
	}

	rem_scope();
	rem_scope();
	if (!frame.flow.is_reachable)
	{
		set_terminated("unreachable");
	}
}

std::vector<flowinfo> emitter::add_loop_body(const blockinfo& block, const std::string& break_label, const std::string& continue_label,
	const flowinfo& start, std::size_t break_depth)
{
	loopinfo loop;
	loop.break_label = break_label;
	loop.continue_label = continue_label;
	loop.depth = frame.scopes.size();
	loop.break_depth = break_depth;
	loop.start = start;
	frame.loops.push_back(std::move(loop));
	add_block(block);
	check_repeat(frame.loops.back().start, block.end);
	add_jump(continue_label);
	std::vector<flowinfo> breaks = std::move(frame.loops.back().breaks);
	frame.loops.pop_back();

	return breaks;
}

void emitter::add_while(const statementinfo& statement)
{
	std::string start = make_label("while");
	std::string body = make_label("body");
	std::string end = make_label("end");
	std::string leave = make_label("leave");
	const expressioninfo& condition = *statement.items[0];
	bool is_binding = condition.kind == enumitem_expression::LetCondition;
	bool is_endless = is_always_true(condition);
	add_jump(start);
	add_label(start);
	flowinfo before = frame.flow;
	add_scope();
	add_condition(condition, body, leave);
	if (!is_binding)
	{
		add_label(body);
	}

	flowinfo tested = frame.flow;
	std::string repeat = make_label("repeat");
	std::vector<flowinfo> breaks = add_loop_body(*statement.blocks[0], end, repeat, before, frame.scopes.size() - 1);
	std::vector<cleanupinfo> cleanups = frame.scopes.back().cleanups;
	add_label(repeat);
	frame.flow = tested;

	for (std::size_t index = cleanups.size(); index > 0; --index)
	{
		apply_cleanup(cleanups[index - 1]);
	}

	add_jump(start);
	add_label(leave);
	frame.flow = tested;
	rem_scope();
	add_jump(end);
	add_label(end);
	frame.flow = tested;
	frame.flow.is_reachable = before.is_reachable && !is_endless;
	frame.flow.states.resize(frame.locals.size(), enumitem_state::Moved);

	for (const flowinfo& flow : breaks)
	{
		set_merged(flow);
	}

	if (!frame.flow.is_reachable)
	{
		set_terminated("unreachable");
	}
}

void emitter::add_loop(const statementinfo& statement)
{
	std::string start = make_label("loop");
	std::string end = make_label("end");
	add_jump(start);
	add_label(start);
	flowinfo before = frame.flow;
	std::vector<flowinfo> breaks = add_loop_body(*statement.blocks[0], end, start, before, frame.scopes.size());
	add_label(end);
	frame.flow.is_reachable = false;

	for (const flowinfo& flow : breaks)
	{
		set_merged(flow);
	}

	if (!frame.flow.is_reachable)
	{
		set_terminated("unreachable");
	}
}

void emitter::add_for(const statementinfo& statement)
{
	const expressioninfo& source = *statement.items[0];
	if (source.kind == enumitem_expression::Range)
	{
		add_range_loop(statement);

		return;
	}

	add_scope();
	valueinfo container = get_borrowed(add_expression(source));
	std::optional<methodinfo> iterator = container.type->declaration ? find_method(container.type, "next") : std::nullopt;
	if (container.type->kind == enumitem_type::Error)
	{
		add_local(statement.text, container.type, "null", false, true);
		if (!statement.second.empty())
		{
			add_local(statement.second, container.type, "null", false, true);
		}

		add_block(*statement.blocks[0]);
	}
	else if (iterator)
	{
		add_iterator_loop(statement, container, *iterator);
	}
	else
	{
		bool is_mutable = container.is_mutable || container.type->kind == enumitem_type::Slice;
		std::optional<methodinfo> view =
			container.type->kind == enumitem_type::Struct ? find_method(container.type, "op view") : std::nullopt;
		valueinfo slice = container;
		if (container.type->kind == enumitem_type::Array)
		{
			slice = coerce(container, get_slice(container.type->element), source.span, enumitem_mode::Borrow, true);
		}

		if (view)
		{
			slice = add_simple_method_call(container, *view, {}, source.span);
		}

		if (slice.type->kind == enumitem_type::Slice || slice.type->kind == enumitem_type::String)
		{
			bool is_guarded = container.local >= 0 && !is_view(container.type);
			if (is_guarded)
			{
				++frame.locals[static_cast<std::size_t>(container.local)].loop_count;
			}

			add_slice_loop(statement, load(slice), is_mutable);
			if (is_guarded)
			{
				--frame.locals[static_cast<std::size_t>(container.local)].loop_count;
			}
		}
		else
		{
			add_failure(source.span, std::format("cannot loop over '{}', it needs a 'next' method or a slice view", container.type->name));
		}
	}

	rem_scope();
}

void emitter::add_range_loop(const statementinfo& statement)
{
	const expressioninfo& range = *statement.items[0];
	add_scope();
	if (!range.items[0] || !range.items[1])
	{
		add_failure(range.span, "a loop range needs both ends");
		rem_scope();

		return;
	}

	constantinfo step;
	step.integer = 1;
	if (statement.items.size() > 1)
	{
		step = get_constant(*statement.items[1], frame.environment);
	}

	if (statement.items.size() > 1 && (!step.is_valid || step.is_float || step.integer == 0))
	{
		add_failure(statement.items[1]->span, "'step' must be a constant integer other than zero");
		step.integer = 1;
	}

	constantinfo constant = get_constant(*range.items[0], frame.environment);
	bool is_adaptable = constant.is_valid && !constant.type && !get_constant(*range.items[1], frame.environment).is_valid;
	valueinfo last = is_adaptable ? load(add_expression(*range.items[1])) : valueinfo();
	valueinfo first = load(add_expression(*range.items[0], is_adaptable ? last.type : nullptr));
	if (!is_adaptable)
	{
		last = load(add_expression(*range.items[1], first.type));
	}

	const typeinfo* type = get_size(first.type) >= get_size(last.type) ? first.type : last.type;
	first = load(coerce(first, type, range.span, enumitem_mode::Own));
	last = load(coerce(last, type, range.span, enumitem_mode::Own));
	if (type->kind != enumitem_type::Integer || first.type->kind == enumitem_type::Error || last.type->kind == enumitem_type::Error)
	{
		if (type->kind != enumitem_type::Error && type->kind != enumitem_type::Integer)
		{
			add_failure(range.span, "a loop range needs integers");
		}

		type = get_simple(enumitem_type::Error);
		add_local(statement.text, type, "null", false, true);
		add_block(*statement.blocks[0]);
		rem_scope();

		return;
	}

	bool is_rising = step.integer > 0;
	std::string llvm = get_llvm(type);
	std::string counter = add_slot(type);
	std::string visible = add_slot(type);
	add_code(std::format("store {} {}, ptr {}", llvm, first.text, counter));
	std::string start = make_label("for");
	std::string body = make_label("body");
	std::string next = make_label("next");
	std::string end = make_label("end");
	std::string comparison = std::string(type->is_signed ? "s" : "u") + (is_rising ? "l" : "g") + (range.is_marked ? "e" : "t");
	add_jump(start);
	add_label(start);
	std::string current = add_value(std::format("load {}, ptr {}", llvm, counter));
	add_branch(add_value(std::format("icmp {} {} {}, {}", comparison, llvm, current, last.text)), body, end);
	add_label(body);
	add_code(std::format("store {} {}, ptr {}", llvm, current, visible));
	flowinfo before = frame.flow;
	add_scope();
	add_local(statement.text, type, visible, false, true);
	std::vector<flowinfo> breaks = add_loop_body(*statement.blocks[0], end, next, before, frame.scopes.size() - 1);
	frame.scopes.pop_back();
	add_label(next);
	std::string distance = std::to_string(static_cast<std::int64_t>(step.integer));
	std::string latest = add_value(std::format("load {}, ptr {}", llvm, counter));
	if (range.is_marked)
	{
		std::string finish = make_label("advance");
		std::string remaining = add_value(
			is_rising ? std::format("sub {} {}, {}", llvm, last.text, latest) : std::format("sub {} {}, {}", llvm, latest, last.text));
		std::string size = std::to_string(static_cast<std::int64_t>(is_rising ? step.integer : -step.integer));
		add_branch(add_value(std::format("icmp ult {} {}, {}", llvm, remaining, size)), end, finish);
		add_label(finish);
	}

	bool is_safe = is_rising && step.integer == 1;
	std::string flags = is_safe ? (type->is_signed ? " nsw" : " nuw") : "";
	add_code(std::format("store {} {}, ptr {}", llvm, add_value(std::format("add{} {} {}, {}", flags, llvm, latest, distance)), counter));
	add_jump(start);
	add_label(end);
	frame.flow = before;
	frame.flow.states.resize(frame.locals.size(), enumitem_state::Moved);

	for (const flowinfo& flow : breaks)
	{
		set_merged(flow);
	}

	rem_scope();
}

void emitter::add_slice_loop(const statementinfo& statement, const valueinfo& view, bool is_mutable)
{
	const typeinfo* element = view.type->kind == enumitem_type::String ? get_integer(8, false) : view.type->element;
	const typeinfo* index_type = get_integer(64, true);
	std::string data = add_value(std::format("extractvalue {{ ptr, i64 }} {}, 0", view.text));
	std::string length = add_value(std::format("extractvalue {{ ptr, i64 }} {}, 1", view.text));
	std::string counter = add_slot(index_type);
	std::string visible = add_slot(index_type);
	add_code(std::format("store i64 0, ptr {}", counter));
	std::string start = make_label("for");
	std::string body = make_label("body");
	std::string next = make_label("next");
	std::string end = make_label("end");
	add_jump(start);
	add_label(start);
	std::string current = add_value("load i64, ptr " + counter);
	add_branch(add_value(std::format("icmp slt i64 {}, {}", current, length)), body, end);
	add_label(body);
	add_code(std::format("store i64 {}, ptr {}", current, visible));
	std::string address = add_value(std::format("getelementptr inbounds [{} x i8], ptr {}, i64 {}", get_size(element), data, current));
	flowinfo before = frame.flow;
	add_scope();
	if (!statement.second.empty())
	{
		add_local(statement.text, index_type, visible, false, true);
	}

	if (statement.is_mutable && !is_mutable)
	{
		add_failure(statement.span, "these elements cannot change, the collection is not mutable");
	}

	add_local(statement.second.empty() ? statement.text : statement.second, element, address, statement.is_mutable, true);
	std::vector<flowinfo> breaks = add_loop_body(*statement.blocks[0], end, next, before, frame.scopes.size() - 1);
	frame.scopes.pop_back();
	add_label(next);
	std::string latest = add_value("load i64, ptr " + counter);
	add_code(std::format("store i64 {}, ptr {}", add_value(std::format("add nsw i64 {}, 1", latest)), counter));
	add_jump(start);
	add_label(end);
	frame.flow = before;
	frame.flow.states.resize(frame.locals.size(), enumitem_state::Moved);

	for (const flowinfo& flow : breaks)
	{
		set_merged(flow);
	}
}

void emitter::add_iterator_loop(const statementinfo& statement, const valueinfo& iterator, const methodinfo& method)
{
	valueinfo source = iterator;
	source.is_mutable = true;
	std::string start = make_label("for");
	std::string body = make_label("body");
	std::string next = make_label("next");
	std::string leave = make_label("leave");
	std::string end = make_label("end");
	add_jump(start);
	add_label(start);
	flowinfo before = frame.flow;
	add_scope();
	valueinfo item = get_borrowed(add_simple_method_call(source, method, {}, statement.span));
	if (!is_core(item.type, "Option"))
	{
		if (item.type->kind != enumitem_type::Error)
		{
			add_failure(statement.span, "'next' must return an optional value");
		}

		frame.scopes.pop_back();

		return;
	}

	std::string tag = add_value(std::format("load i32, ptr {}", item.text));
	add_branch(add_value(std::format("icmp ne i32 {}, 0", tag)), body, leave);
	add_label(body);
	std::string address = add_offset(item.text, get_layout(item.type, statement.span).payload_offset);
	add_local(statement.text, item.type->arguments[0], address, statement.is_mutable, true);
	if (!statement.second.empty())
	{
		add_failure(statement.span, "this iterator gives one value at a time");
	}

	std::vector<flowinfo> breaks = add_loop_body(*statement.blocks[0], end, next, before, frame.scopes.size() - 1);
	add_label(next);
	std::vector<cleanupinfo> cleanups = frame.scopes.back().cleanups;
	frame.flow.is_reachable = true;

	for (std::size_t index = cleanups.size(); index > 0; --index)
	{
		apply_cleanup({cleanups[index - 1].local, cleanups[index - 1].deferred});
	}

	add_jump(start);
	add_label(leave);
	frame.scopes.pop_back();
	add_jump(end);
	add_label(end);
	frame.flow = before;
	frame.flow.states.resize(frame.locals.size(), enumitem_state::Moved);

	for (const flowinfo& flow : breaks)
	{
		set_merged(flow);
	}
}

void emitter::add_return_value(const valueinfo& value)
{
	std::string result;
	if (frame.returns->kind != enumitem_type::Void && value.type->kind != enumitem_type::Error)
	{
		if (is_memory(frame.returns))
		{
			set_value(frame.return_slot, value);
		}
		else
		{
			result = load(value).text;
		}
	}

	add_cleanup(0);
	if (frame.is_constructor)
	{
		for (std::size_t index = 0; index < frame.locals.size(); ++index)
		{
			const localinfo& local = frame.locals[index];
			if (!local.is_field || frame.flow.states[index] == enumitem_state::Initialized || !frame.flow.is_reachable)
			{
				continue;
			}

			add_failure(frame.function->span, std::format("field '{}' is not set in every path of 'init'", local.name));
		}
	}

	std::string code = "ret void";
	if (frame.returns->kind == enumitem_type::Error || value.type->kind == enumitem_type::Error)
	{
		code = "unreachable";
	}
	else if (is_memory(frame.returns) && !is_indirect_return(frame.returns))
	{
		std::string integer = get_abi_integer(frame.returns);
		code = std::format("ret {} {}", integer,
			add_value(std::format("load {}, ptr {}, align {}", integer, frame.return_slot, get_alignment(frame.returns))));
	}
	else if (!is_memory(frame.returns) && frame.returns->kind != enumitem_type::Void)
	{
		code = std::format("ret {} {}", get_llvm(frame.returns), result);
	}

	set_terminated(code);
	frame.flow.is_reachable = false;
}

void emitter::add_return(const statementinfo& statement)
{
	add_scope();
	valueinfo value = make_void();
	bool is_void = frame.returns->kind == enumitem_type::Void;
	if (!statement.items.empty() && is_void)
	{
		value = add_expression(*statement.items[0], frame.returns);
		if (!statement.is_mutable && value.type->kind != enumitem_type::Void && value.type->kind != enumitem_type::Error)
		{
			add_failure(statement.span, "this function returns nothing, add '-> type' to its header");
		}

		get_borrowed(value);
	}
	else if (!statement.items.empty())
	{
		value = take_value(add_coerced(*statement.items[0], frame.returns, enumitem_mode::Own), statement.items[0]->span);
		check_view(value, 0, statement.items[0]->span);
	}
	else if (!is_void)
	{
		value = add_failure(statement.span, std::format("this function must return '{}'", frame.returns->name));
	}

	if (value.type->kind != enumitem_type::Never && frame.flow.is_reachable)
	{
		add_return_value(value);
	}

	frame.scopes.pop_back();
}

void emitter::add_break(const statementinfo& statement)
{
	if (frame.loops.empty())
	{
		add_failure(statement.span, "'break' works only inside a loop");

		return;
	}

	loopinfo& loop = frame.loops.back();
	add_cleanup(loop.break_depth);
	loop.breaks.push_back(frame.flow);
	std::string label = loop.break_label;
	set_terminated("br label %" + label);
	frame.flow.is_reachable = false;
}

void emitter::add_continue(const statementinfo& statement)
{
	if (frame.loops.empty())
	{
		add_failure(statement.span, "'continue' works only inside a loop");

		return;
	}

	check_repeat(frame.loops.back().start, statement.span);
	add_cleanup(frame.loops.back().depth);
	set_terminated("br label %" + frame.loops.back().continue_label);
	frame.flow.is_reachable = false;
}

void emitter::add_defer(const statementinfo& statement)
{
	frame.scopes.back().cleanups.push_back({-1, statement.blocks[0].get()});
}

void emitter::add_nested_block(const statementinfo& statement)
{
	add_block(*statement.blocks[0]);
}

}
