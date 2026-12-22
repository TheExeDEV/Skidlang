#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace skidlang
{

template <typename T> struct result
{
	bool state = false;
	T value{};
	std::string message;

	static result make_success(T value)
	{
		return {true, std::move(value), {}};
	}

	static result make_failure(std::string message)
	{
		return {false, {}, std::move(message)};
	}
};

struct emptyinfo
{
};

enum class enumitem_token
{
	End,
	Identifier,
	Keyword,
	Symbol,
	Integer,
	Float,
	String,
	WideString,
	Interpolated
};
enum class enumitem_mode
{
	Borrow,
	Own,
	Mutable
};
enum class enumitem_access
{
	Public,
	Protected,
	Private
};
enum class enumitem_typesyntax
{
	Name,
	Pointer,
	Slice,
	Array,
	Optional,
	Function,
	Reference
};
enum class enumitem_expression
{
	Integer,
	Float,
	Boolean,
	Null,
	String,
	WideString,
	Interpolated,
	Name,
	Member,
	Variant,
	Index,
	Range,
	Call,
	New,
	Unary,
	Binary,
	Logical,
	Cast,
	Is,
	CheckedCast,
	Address,
	Dereference,
	MutableArgument,
	Array,
	ArrayRepeat,
	If,
	Match,
	Lambda,
	Propagate,
	LetCondition
};
enum class enumitem_statement
{
	Let,
	Expression,
	Assign,
	If,
	While,
	Loop,
	For,
	Return,
	Break,
	Continue,
	Defer,
	Block,
	When
};
enum class enumitem_pattern
{
	Else,
	Variant,
	Value,
	Range
};
enum class enumitem_declaration
{
	Function,
	Struct,
	Class,
	Interface,
	Enum,
	Constant,
	Global,
	Alias,
	Extension,
	Test
};
enum class enumitem_type
{
	Error,
	Void,
	Never,
	Null,
	Boolean,
	Integer,
	Float,
	Pointer,
	Slice,
	Array,
	String,
	Function,
	Closure,
	Struct,
	Class,
	Interface,
	Enum,
	Reference
};
enum class enumitem_state
{
	Uninitialized,
	Initialized,
	Moved,
	Maybe
};
enum class enumitem_output
{
	Executable,
	Library,
	Driver,
	Package
};

struct spaninfo
{
	int file = -1;
	int line = 0;
	int column = 0;
};

struct sourceinfo
{
	std::string path;
	std::string text;
};

struct tokeninfo;

struct interpolationinfo
{
	std::string text;
	std::vector<tokeninfo> tokens;
	std::string format;
};

struct tokeninfo
{
	enumitem_token kind = enumitem_token::End;
	std::string text;
	std::uint64_t integer = 0;
	double number = 0;
	spaninfo span;
	bool has_newline_before = false;
	bool has_space_before = false;
	std::vector<interpolationinfo> parts;
};

struct typesyntaxinfo;
struct expressioninfo;
struct statementinfo;
struct blockinfo;
struct functioninfo;
struct declarationinfo;
struct moduleinfo;

using typesyntax_ptr = std::unique_ptr<typesyntaxinfo>;
using expression_ptr = std::unique_ptr<expressioninfo>;
using statement_ptr = std::unique_ptr<statementinfo>;
using block_ptr = std::unique_ptr<blockinfo>;
using function_ptr = std::unique_ptr<functioninfo>;
using declaration_ptr = std::unique_ptr<declarationinfo>;

struct typesyntaxinfo
{
	enumitem_typesyntax kind = enumitem_typesyntax::Name;
	spaninfo span;
	std::string qualifier;
	std::string name;
	std::vector<typesyntax_ptr> arguments;
	std::vector<enumitem_mode> modes;
	expression_ptr length;
};

struct patterninfo
{
	enumitem_pattern kind = enumitem_pattern::Else;
	spaninfo span;
	std::string name;
	std::vector<std::string> bindings;
	expression_ptr first;
	expression_ptr last;
	bool is_inclusive = false;
};

struct matcharminfo
{
	std::vector<patterninfo> patterns;
	block_ptr body;
};

struct expressioninfo
{
	enumitem_expression kind = enumitem_expression::Null;
	spaninfo span;
	std::string text;
	std::uint64_t integer = 0;
	double number = 0;
	bool is_marked = false;
	std::vector<expression_ptr> items;
	std::vector<std::string> names;
	std::vector<typesyntax_ptr> types;
	std::vector<block_ptr> blocks;
	std::vector<matcharminfo> arms;
	function_ptr function;
};

struct statementinfo
{
	enumitem_statement kind = enumitem_statement::Expression;
	spaninfo span;
	std::string text;
	std::string second;
	bool is_mutable = false;
	typesyntax_ptr type;
	std::vector<expression_ptr> items;
	std::vector<block_ptr> blocks;
};

struct blockinfo
{
	std::vector<statement_ptr> statements;
	spaninfo start;
	spaninfo end;
};

struct parameterinfo
{
	std::string name;
	spaninfo span;
	enumitem_mode mode = enumitem_mode::Borrow;
	typesyntax_ptr type;
	expression_ptr fallback;
};

struct functioninfo
{
	std::string name;
	spaninfo span;
	std::vector<std::string> generics;
	std::vector<parameterinfo> parameters;
	typesyntax_ptr returns;
	block_ptr body;
	expression_ptr base_call;
	std::string library;
	enumitem_access access = enumitem_access::Public;
	bool is_static = false;
	bool is_virtual = false;
	bool is_override = false;
	bool is_abstract = false;
	bool is_mutating = false;
	bool is_exported = false;
	bool is_external = false;
	bool is_variadic = false;
};

struct fieldsyntaxinfo
{
	std::string name;
	spaninfo span;
	enumitem_access access = enumitem_access::Public;
	typesyntax_ptr type;
	expression_ptr fallback;
};

struct variantsyntaxinfo
{
	std::string name;
	spaninfo span;
	std::vector<parameterinfo> payload;
	expression_ptr value;
};

struct declarationinfo
{
	enumitem_declaration kind = enumitem_declaration::Function;
	std::string name;
	spaninfo span;
	const moduleinfo* module = nullptr;
	bool is_private = false;
	bool is_mutable = false;
	bool is_abstract = false;
	std::int64_t alignment = 1;
	std::vector<std::string> generics;
	std::vector<typesyntax_ptr> bases;
	std::vector<fieldsyntaxinfo> fields;
	std::vector<function_ptr> methods;
	std::vector<variantsyntaxinfo> variants;
	typesyntax_ptr type;
	expression_ptr value;
	function_ptr function;
};

struct importinfo
{
	std::string path;
	std::string alias;
	spaninfo span;
	const moduleinfo* module = nullptr;
};

struct moduleinfo
{
	std::string name;
	std::string path;
	bool is_root = false;
	std::vector<importinfo> imports;
	std::vector<declaration_ptr> declarations;
	std::unordered_map<std::string, const declarationinfo*> symbols;
};

struct typeinfo
{
	enumitem_type kind = enumitem_type::Error;
	std::string name;
	int bits = 0;
	bool is_signed = false;
	const typeinfo* element = nullptr;
	std::int64_t length = 0;
	std::vector<const typeinfo*> arguments = {};
	std::vector<enumitem_mode> modes = {};
	const typeinfo* returns = nullptr;
	const declarationinfo* declaration = nullptr;
};

struct environmentinfo
{
	const moduleinfo* module = nullptr;
	std::map<std::string, const typeinfo*> types;
	const typeinfo* owner = nullptr;
};

struct fieldinfo
{
	std::string name;
	const typeinfo* type = nullptr;
	std::int64_t offset = 0;
	const fieldsyntaxinfo* syntax = nullptr;
	const typeinfo* owner = nullptr;
};

struct variantinfo
{
	std::string name;
	std::int64_t tag = 0;
	std::vector<fieldinfo> payload;
	bool is_void = false;
};

struct slotinfo
{
	std::string name;
	const functioninfo* function = nullptr;
	const typeinfo* owner = nullptr;
};

struct layoutinfo
{
	std::int64_t size = 0;
	std::int64_t alignment = 1;
	const typeinfo* base = nullptr;
	std::vector<const typeinfo*> interfaces;
	std::vector<fieldinfo> fields;
	std::vector<variantinfo> variants;
	std::vector<slotinfo> slots;
	std::int64_t payload_offset = 0;
	bool has_payload = false;
	const typeinfo* underlying = nullptr;
};

struct methodinfo
{
	const functioninfo* function = nullptr;
	const typeinfo* owner = nullptr;
	environmentinfo environment;
	int slot = -1;
};

struct signatureinfo
{
	std::vector<const typeinfo*> types;
	std::vector<enumitem_mode> modes;
	const typeinfo* returns = nullptr;
	const typeinfo* self = nullptr;
	bool is_self_mutable = false;
	bool is_variadic = false;
	bool is_external = false;
	bool has_environment = false;
};

struct captureinfo
{
	std::string name;
	const typeinfo* type = nullptr;
	std::int64_t offset = 0;
	int loop_count = 0;
	bool is_mutable = false;
	bool is_kept = false;
};

struct instanceinfo
{
	const functioninfo* function = nullptr;
	const declarationinfo* declaration = nullptr;
	environmentinfo environment;
	signatureinfo signature;
	std::string symbol;
	std::vector<captureinfo> captures;
};

struct valueinfo
{
	const typeinfo* type = nullptr;
	std::string text;
	bool is_place = false;
	bool is_owned = false;
	bool is_mutable = false;
	bool is_field = false;
	int local = -1;
	int root = -1;
};

struct localinfo
{
	std::string name;
	const typeinfo* type = nullptr;
	std::string address;
	std::string flag;
	bool is_mutable = false;
	bool is_borrowed = false;
	bool is_field = false;
	bool is_memory = false;
	int root = -1;
	int loop_count = 0;
	std::size_t depth = 0;
	bool is_captured = false;
};

struct flowinfo
{
	bool is_reachable = true;
	std::vector<enumitem_state> states;
};

struct cleanupinfo
{
	int local = -1;
	const blockinfo* deferred = nullptr;
};

struct scopeinfo
{
	std::vector<cleanupinfo> cleanups;
	std::map<std::string, int> names;
};

struct loopinfo
{
	std::string break_label;
	std::string continue_label;
	std::size_t depth = 0;
	std::size_t break_depth = 0;
	flowinfo start;
	std::vector<flowinfo> breaks;
};

struct constantinfo
{
	bool is_valid = false;
	bool is_float = false;
	__extension__ __int128 integer = 0;
	double number = 0;
	const typeinfo* type = nullptr;
};

struct frameinfo
{
	environmentinfo environment;
	const functioninfo* function = nullptr;
	const typeinfo* returns = nullptr;
	const typeinfo* self = nullptr;
	std::string allocations;
	std::string body;
	std::vector<localinfo> locals;
	std::vector<scopeinfo> scopes;
	std::vector<loopinfo> loops;
	flowinfo flow;
	int counter = 0;
	std::size_t hidden_scopes = 0;
	bool is_terminated = false;
	bool is_constructor = false;
	std::string return_slot;
};

struct externalinfo
{
	std::string symbol;
	std::string library;
};

struct exportinfo
{
	std::string symbol;
	signatureinfo signature;
	std::vector<std::string> names;
};

struct unitinfo
{
	std::string code;
	std::vector<externalinfo> externals;
	std::vector<exportinfo> exports;
};

struct optionsinfo
{
	enumitem_output output = enumitem_output::Executable;
	bool is_release = false;
	bool is_test = false;
	bool is_windowed = false;
	bool is_bounds_checked = true;
	bool is_verbose = false;
	std::string cpu;
};

struct dependencyinfo
{
	std::string name;
	std::string package;
	std::filesystem::path path;
};

struct manifestinfo
{
	std::filesystem::path root;
	std::filesystem::path packages;
	std::string name;
	std::string entry;
	optionsinfo options;
	std::vector<dependencyinfo> dependencies;
	std::vector<std::string> libraries;
};

struct packageinfo
{
	std::string name;
	manifestinfo manifest;
};

struct targetinfo
{
	const packageinfo* package = nullptr;
	std::string name;
	std::string path;
};

struct argumentsinfo
{
	std::string command;
	std::vector<std::string> values;
	std::set<std::string> flags;
	std::vector<std::string> trailing;
};

struct processinfo
{
	int code = 0;
	std::string output;
};

struct toolchaininfo
{
	std::string compiler;
	std::string linker;
};

struct artifactinfo
{
	std::filesystem::path path;
	bool is_cached = false;
	double seconds = 0;
};

struct embeddedinfo
{
	std::string_view name;
	std::string_view text;
};

class diagnostics
{
public:
	int add_source(std::string path, std::string text);
	void add_error(const spaninfo& span, const std::string& message);
	void add_note(const std::string& message);
	bool has_errors() const;
	int get_error_count() const;
	const sourceinfo& get_source(int file) const;
	const std::vector<sourceinfo>& get_sources() const;
	std::string to_text(bool is_colored) const;

private:
	struct entryinfo
	{
		spaninfo span;
		std::string message;
	};

	std::vector<sourceinfo> sources;
	std::vector<entryinfo> entries;
	std::vector<std::string> notes;
	std::set<std::string> known;
};

class lexer
{
public:
	lexer(diagnostics& output, int file, std::string_view text, int line = 1, int column = 1);
	std::vector<tokeninfo> read_tokens();

private:
	diagnostics& output;
	int file;
	std::string_view text;
	std::size_t position = 0;
	int line;
	int column;

	char get_character(std::size_t offset = 0) const;
	void move_next(std::size_t count = 1);
	bool read_space();
	spaninfo get_span() const;
	tokeninfo read_number();
	tokeninfo read_word();
	tokeninfo read_symbol();
	tokeninfo read_text(bool is_wide);
	tokeninfo read_raw_text();
	tokeninfo read_character();
	std::string read_escape();
	bool read_interpolation(tokeninfo& token);
};

class parser
{
public:
	parser(diagnostics& output, std::vector<tokeninfo> tokens);
	std::unique_ptr<moduleinfo> read_module(std::string name, std::string path, const std::set<std::string>& conditions);
	void read_symbol(moduleinfo& module, const std::string& library);
	expression_ptr read_expression();

private:
	using declaration_reader = void (parser::*)(moduleinfo&, bool);
	using statement_reader = statement_ptr (parser::*)();
	using primary_reader = expression_ptr (parser::*)();

	static const std::unordered_map<std::string_view, declaration_reader> relevant_declarations;
	static const std::unordered_map<std::string_view, statement_reader> relevant_statements;
	static const std::unordered_map<std::string_view, primary_reader> relevant_primaries;

	diagnostics& output;
	std::vector<tokeninfo> tokens;
	std::size_t position = 0;
	int depth = 0;
	bool is_speculative = false;
	bool has_failed = false;
	std::set<std::string> conditions;

	const tokeninfo& get_token(std::size_t offset = 0) const;
	bool is_at(std::string_view text, std::size_t offset = 0) const;
	bool is_finished() const;
	bool read_optional(std::string_view text);
	void read_expected(std::string_view text);
	std::string read_name(std::string_view purpose);
	void add_failure(const spaninfo& span, const std::string& message);
	tokeninfo move_next();
	bool is_statement_end() const;
	void read_statement_end();

	void read_declaration(moduleinfo& module);
	void read_import(moduleinfo& module, bool is_private);
	void read_function_declaration(moduleinfo& module, bool is_private);
	void read_export(moduleinfo& module, bool is_private);
	void read_external(moduleinfo& module, bool is_private);
	void read_external_function(moduleinfo& module, bool is_private, const std::string& library);
	void read_struct(moduleinfo& module, bool is_private);
	std::int64_t read_alignment();
	void read_class(moduleinfo& module, bool is_private);
	void read_abstract(moduleinfo& module, bool is_private);
	void read_interface(moduleinfo& module, bool is_private);
	void read_enum(moduleinfo& module, bool is_private);
	void read_constant(moduleinfo& module, bool is_private);
	void read_global(moduleinfo& module, bool is_private);
	void read_alias(moduleinfo& module, bool is_private);
	void read_extension(moduleinfo& module, bool is_private);
	void read_test(moduleinfo& module, bool is_private);
	void read_when_declaration(moduleinfo& module, bool is_private);
	void read_members(declarationinfo& declaration);
	void add_declaration(moduleinfo& module, declaration_ptr declaration);
	declaration_ptr make_declaration(enumitem_declaration kind, bool is_private);
	bool read_condition();
	bool read_condition_term();

	std::vector<std::string> read_generics();
	function_ptr read_function(bool is_body_required);
	std::vector<parameterinfo> read_parameters(bool& is_variadic, bool is_type_required);
	block_ptr read_function_body();
	block_ptr make_return_block(expression_ptr value);

	typesyntax_ptr read_type();
	typesyntax_ptr read_type_base();
	std::vector<typesyntax_ptr> read_type_arguments();
	typesyntax_ptr make_type(enumitem_typesyntax kind, const spaninfo& span);

	block_ptr read_block();
	statement_ptr read_statement();
	statement_ptr make_statement(enumitem_statement kind);
	statement_ptr read_variable();
	statement_ptr read_if_statement();
	statement_ptr read_while();
	statement_ptr read_loop();
	statement_ptr read_for();
	statement_ptr read_return();
	statement_ptr read_break();
	statement_ptr read_continue();
	statement_ptr read_defer();
	statement_ptr read_when();
	statement_ptr read_nested_block();
	expression_ptr read_branch_condition();

	expression_ptr make_expression(enumitem_expression kind, const spaninfo& span) const;
	expression_ptr read_binary(int precedence);
	std::string get_binary_operator(int& length) const;
	expression_ptr read_unary();
	expression_ptr read_postfix();
	expression_ptr read_primary();
	expression_ptr read_group();
	expression_ptr read_array();
	expression_ptr read_new();
	expression_ptr read_lambda();
	expression_ptr read_if();
	expression_ptr read_match();
	expression_ptr read_boolean();
	expression_ptr read_null();
	expression_ptr read_name_expression();
	expression_ptr read_variant_shorthand();
	expression_ptr read_interpolated(const tokeninfo& token);
	void read_arguments(expressioninfo& call, std::string_view closing);
	patterninfo read_pattern();
	bool read_generic_call_types(std::vector<typesyntax_ptr>& types);
};

struct outlineinfo
{
	std::string_view text;
	std::string_view library;
	int line = 0;
	int column = 1;
};

class outline
{
public:
	outline(diagnostics& output, int file, std::string text, moduleinfo& module);
	const declarationinfo* find_symbol(const std::string& name);

private:
	diagnostics& output;
	int file = 0;
	std::string text;
	moduleinfo& module;
	std::unordered_map<std::string_view, outlineinfo> entries;

	void add_entries();
};

class workspace
{
public:
	workspace(diagnostics& output, const manifestinfo& manifest);
	result<emptyinfo> read_modules();
	const std::vector<std::unique_ptr<moduleinfo>>& get_modules() const;
	const moduleinfo* get_core() const;
	const moduleinfo* get_entry() const;
	const optionsinfo& get_options() const;
	const declarationinfo* find_symbol(const moduleinfo& module, const std::string& name) const;

private:
	diagnostics& output;
	const manifestinfo& manifest;
	std::vector<std::unique_ptr<moduleinfo>> modules;
	std::unordered_map<std::string, moduleinfo*> known;
	std::unordered_map<const moduleinfo*, std::unique_ptr<outline>> outlines;
	std::map<std::filesystem::path, packageinfo> packages;
	std::map<std::string, std::filesystem::path> installed;
	std::set<std::string> names;
	std::set<std::string> conditions;
	const moduleinfo* core = nullptr;
	const moduleinfo* entry = nullptr;

	result<const packageinfo*> find_package(const packageinfo& owner, const dependencyinfo& dependency);
	result<targetinfo> find_target(const packageinfo& owner, const std::string& name);
	result<std::string> read_source(const targetinfo& target) const;
	moduleinfo* read_module(const packageinfo& owner, const std::string& name, const spaninfo& span);
};

class emitter
{
public:
	emitter(diagnostics& output, const workspace& space);
	result<unitinfo> make_unit();

private:
	using expression_handler = valueinfo (emitter::*)(const expressioninfo&, const typeinfo*);
	using statement_handler = void (emitter::*)(const statementinfo&);
	using intrinsic_handler = valueinfo (emitter::*)(const expressioninfo&, const std::vector<const typeinfo*>&, const typeinfo*);

	static const std::unordered_map<enumitem_expression, expression_handler> relevant_expressions;
	static const std::unordered_map<enumitem_statement, statement_handler> relevant_statements;
	static const std::unordered_map<std::string_view, intrinsic_handler> relevant_intrinsics;

	diagnostics& output;
	const workspace& space;
	std::string globals;
	std::string functions;
	std::map<std::string, std::unique_ptr<typeinfo>> types;
	std::unordered_map<const typeinfo*, std::unique_ptr<layoutinfo>> layouts;
	std::set<const typeinfo*> active_layouts;
	std::unordered_map<std::string, instanceinfo> instances;
	std::vector<std::string> pending;
	std::vector<std::function<void()>> generated;
	std::set<std::string> known_symbols;
	std::map<std::string, std::string> texts;
	std::map<std::string, std::string> declared;
	std::set<const declarationinfo*> parents;
	std::set<const declarationinfo*> active_constants;
	std::vector<const declarationinfo*> extensions;
	std::vector<externalinfo> externals;
	std::vector<exportinfo> exports;
	std::vector<const declarationinfo*> dynamic_globals;
	frameinfo frame;
	int lambda_counter = 0;
	bool is_lambda_borrowed = false;

	valueinfo add_failure(const spaninfo& span, const std::string& message);

	void add_builtins();
	const typeinfo* add_type(typeinfo type);
	const typeinfo* get_simple(enumitem_type kind) const;
	const typeinfo* get_integer(int bits, bool is_signed) const;
	const typeinfo* get_float(int bits) const;
	const typeinfo* get_pointer(const typeinfo* element);
	const typeinfo* get_slice(const typeinfo* element);
	const typeinfo* get_array(const typeinfo* element, std::int64_t length);
	const typeinfo* get_reference(const typeinfo* element);
	const typeinfo* get_function_type(
		const std::vector<const typeinfo*>& types, const std::vector<enumitem_mode>& modes, const typeinfo* returns, bool is_raw);
	const typeinfo* get_nominal(const declarationinfo& declaration, const std::vector<const typeinfo*>& arguments);
	const typeinfo* get_option(const typeinfo* element);
	const typeinfo* get_core_type(const std::string& name);
	const typeinfo* get_type(const typesyntaxinfo& syntax, const environmentinfo& environment);
	const typeinfo* get_named_type(const typesyntaxinfo& syntax, const environmentinfo& environment);
	const layoutinfo& get_layout(const typeinfo* type, const spaninfo& span);
	void set_struct_layout(const typeinfo* type, layoutinfo& layout);
	void set_enum_layout(const typeinfo* type, layoutinfo& layout);
	void set_slots(const typeinfo* type, layoutinfo& layout);
	void add_field(layoutinfo& layout, std::vector<fieldinfo>& fields, fieldinfo field);
	std::int64_t get_size(const typeinfo* type);
	std::int64_t get_alignment(const typeinfo* type);
	environmentinfo get_environment(const typeinfo* type) const;
	bool is_memory(const typeinfo* type);
	bool is_droppable(const typeinfo* type);
	bool is_default_constructible(const typeinfo* type);
	bool is_subclass(const typeinfo* type, const typeinfo* base);
	bool has_interface(const typeinfo* type, const typeinfo* interface);
	bool is_core(const typeinfo* type, std::string_view name) const;
	bool is_numeric(const typeinfo* type) const;
	bool set_bindings(const typesyntaxinfo& pattern, const typeinfo* type, const std::vector<std::string>& generics,
		const environmentinfo& environment, std::map<std::string, const typeinfo*>& bindings);
	std::string get_llvm(const typeinfo* type);
	std::string get_storage(const typeinfo* type);

	const declarationinfo* find_declaration(const std::string& name, const moduleinfo* module);
	const declarationinfo* find_exported(const std::string& name, const moduleinfo* module) const;
	const declarationinfo* find_qualified(const expressioninfo& source);
	const moduleinfo* find_module(const std::string& alias, const moduleinfo* module) const;
	std::optional<methodinfo> find_method(const typeinfo* type, const std::string& name, const expressioninfo* call = nullptr);
	std::optional<methodinfo> find_extension(const typeinfo* type, const std::string& name);
	bool is_call_compatible(const functioninfo& function, const expressioninfo& call) const;
	const functioninfo* find_core_function(const std::string& name) const;
	bool is_accessible(enumitem_access access, const typeinfo* owner);

	signatureinfo get_signature(const functioninfo& function, const environmentinfo& environment, const typeinfo* self);
	std::string add_instance(
		const functioninfo& function, const environmentinfo& environment, const typeinfo* self, const std::string& name);
	std::string add_external(const functioninfo& function, const signatureinfo& signature);
	std::string get_parameters(const signatureinfo& signature, bool is_named);
	std::string get_parameter(const typeinfo* type, enumitem_mode mode, bool is_self);
	std::string get_return(const typeinfo* type);
	bool is_indirect_return(const typeinfo* type);
	std::string get_abi_integer(const typeinfo* type);
	void add_function(const instanceinfo& instance);
	void add_parameters(const instanceinfo& instance);
	void add_constructor_prologue(const instanceinfo& instance);
	void add_enum_drop(const typeinfo* type);
	void add_default_function(const typeinfo* type);
	void add_drop_function(const typeinfo* type);
	void add_destroy_function(const typeinfo* type);
	std::string add_table(const typeinfo* type);
	std::string add_interface_table(const typeinfo* type, const typeinfo* interface);
	void add_thunk(const std::string& symbol, const signatureinfo& signature, int slot);
	std::string add_name_function(const typeinfo* type);
	void add_declarations();
	void add_checked_declaration(const declarationinfo& declaration);
	void add_global_functions();
	void add_runtime_externals();
	void add_program_entry();
	void add_test_entry();
	void add_library_entry();
	void add_driver_entry();
	bool is_static_initializer(const expressioninfo& expression, const typeinfo* type) const;
	const typeinfo* get_global_type(const declarationinfo& declaration);
	void add_entry();
	std::string add_text(const std::string& text);
	std::string add_wide_text(const std::string& text);
	std::string add_global_name(const declarationinfo& declaration);
	std::string add_generated(const std::string& symbol, std::function<void()> action);
	void set_frame(const environmentinfo& environment, const typeinfo* returns);
	void add_finished_function(const std::string& header);

	std::string make_name();
	std::string make_label(std::string_view hint);
	void add_code(const std::string& code);
	std::string add_value(const std::string& code);
	void add_label(const std::string& label);
	void add_jump(const std::string& label);
	void add_branch(const std::string& condition, const std::string& first, const std::string& second);
	void set_terminated(const std::string& code);
	std::string add_slot(const typeinfo* type);
	std::string add_offset(const std::string& address, std::int64_t offset);
	void add_zero(const std::string& address, std::int64_t size);
	void add_copy(const std::string& target, const std::string& source, std::int64_t size, std::int64_t alignment);
	std::string get_location(const spaninfo& span);

	std::size_t add_scope();
	void rem_scope();
	void add_cleanup(std::size_t depth);
	void apply_cleanup(const cleanupinfo& cleanup);
	int add_local(const std::string& name, const typeinfo* type, const std::string& address, bool is_mutable, bool is_borrowed);
	int add_guard(const valueinfo& value);
	int add_memory_guard(const std::string& memory);
	void rem_guards(const std::vector<int>& guards);
	void add_local_drop(const localinfo& local);
	int find_local(const std::string& name) const;
	void set_state(int local, enumitem_state state);
	enumitem_state get_state(int local) const;
	void set_flow(flowinfo flow);
	void set_merged(const flowinfo& other);
	void check_repeat(const flowinfo& start, const spaninfo& span);
	void add_drop(const typeinfo* type, const std::string& address);
	std::string get_drop_function(const typeinfo* type);

	valueinfo make_value(const typeinfo* type, std::string text) const;
	valueinfo make_place(const typeinfo* type, std::string address, bool is_mutable) const;
	valueinfo make_owned(const typeinfo* type, std::string text);
	valueinfo make_void() const;
	valueinfo load(const valueinfo& value);
	valueinfo get_borrowed(const valueinfo& value);
	valueinfo take_value(const valueinfo& value, const spaninfo& span);
	void set_value(const std::string& address, const valueinfo& value);
	valueinfo get_place(const valueinfo& value);
	valueinfo coerce(const valueinfo& value, const typeinfo* type, const spaninfo& span, enumitem_mode mode, bool is_argument = false);
	std::optional<valueinfo> coerce_class(const valueinfo& value, const typeinfo* type, const spaninfo& span, enumitem_mode mode);
	std::optional<valueinfo> coerce_view(const valueinfo& value, const typeinfo* type, const spaninfo& span, bool is_argument);
	std::optional<valueinfo> coerce_scalar(const valueinfo& value, const typeinfo* type);
	valueinfo make_option(const typeinfo* type, const valueinfo* value, const spaninfo& span);

	bool is_view(const typeinfo* type) const;
	valueinfo set_root(valueinfo value, const valueinfo& source);
	bool check_view(const valueinfo& value, std::size_t depth, const spaninfo& span);
	bool check_root(const localinfo& local, const spaninfo& span);

	void add_block(const blockinfo& block);
	valueinfo add_value_block(const blockinfo& block, const typeinfo* expected, const typeinfo*& target, std::string& slot);
	void add_statement(const statementinfo& statement);
	void add_variable(const statementinfo& statement);
	void add_expression_statement(const statementinfo& statement);
	void add_assignment(const statementinfo& statement);
	void add_if(const statementinfo& statement);
	void add_while(const statementinfo& statement);
	void add_loop(const statementinfo& statement);
	void add_for(const statementinfo& statement);
	void add_range_loop(const statementinfo& statement);
	void add_slice_loop(const statementinfo& statement, const valueinfo& view, bool is_mutable);
	void add_iterator_loop(const statementinfo& statement, const valueinfo& iterator, const methodinfo& method);
	std::vector<flowinfo> add_loop_body(const blockinfo& block, const std::string& break_label, const std::string& continue_label,
		const flowinfo& start, std::size_t break_depth);
	void add_return(const statementinfo& statement);
	void add_break(const statementinfo& statement);
	void add_continue(const statementinfo& statement);
	void add_defer(const statementinfo& statement);
	void add_nested_block(const statementinfo& statement);
	void add_return_value(const valueinfo& value);
	void add_condition(const expressioninfo& expression, const std::string& first, const std::string& second);
	bool is_always_true(const expressioninfo& expression) const;

	valueinfo add_expression(const expressioninfo& expression, const typeinfo* expected = nullptr);
	valueinfo add_coerced(const expressioninfo& expression, const typeinfo* type, enumitem_mode mode, bool is_argument = false);
	valueinfo add_integer(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_boolean(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_null(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_string(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_wide_string(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_interpolated(const expressioninfo& expression, const typeinfo* expected);
	void add_formatted(const std::string& target, const valueinfo& value, const std::string& format, const spaninfo& span);
	valueinfo add_name(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_member(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_field_access(const valueinfo& base, const std::string& name, const spaninfo& span);
	valueinfo add_variant_shorthand(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_variant(const typeinfo* type, const std::string& name, const expressioninfo* call, const spaninfo& span);
	valueinfo add_index(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_range_index(const expressioninfo& expression, const valueinfo& base);
	valueinfo add_range(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_unary(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_binary(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_operation(const std::string& operation, valueinfo left, valueinfo right, const spaninfo& span);
	std::optional<valueinfo> add_overloaded(
		const std::string& operation, const valueinfo& left, const valueinfo& right, const spaninfo& span);
	std::optional<valueinfo> add_pointer_operation(
		const std::string& operation, const valueinfo& left, const valueinfo& right, const spaninfo& span);
	valueinfo add_division(const std::string& operation, const valueinfo& left, const valueinfo& right, const spaninfo& span);
	valueinfo add_comparison(const std::string& operation, const valueinfo& left, const valueinfo& right, const spaninfo& span);
	valueinfo add_logical(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_cast(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_type_test(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_checked_cast(const expressioninfo& expression, const typeinfo* expected);
	std::string add_class_check(const valueinfo& object, const typeinfo* target);
	valueinfo add_address(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_dereference(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_misplaced_mutable(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_misplaced_condition(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_array(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_array_repeat(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_if_expression(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_match(const expressioninfo& expression, const typeinfo* expected);
	void add_patterns(const matcharminfo& arm, const valueinfo& subject, const std::string& tag, const std::string& body,
		const std::string& next, std::set<std::string>& covered);
	void add_bindings(const matcharminfo& arm, const valueinfo& subject);
	valueinfo add_lambda(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_capture(const std::string& name, const spaninfo& span);
	std::string add_borrowed_environment(const std::vector<valueinfo>& values);
	std::string add_kept_environment(const std::vector<valueinfo>& values, std::vector<captureinfo>& captures);
	void add_environment_drop(const std::string& symbol, const std::vector<captureinfo>& captures);
	void add_captured_locals(const std::vector<captureinfo>& captures);
	valueinfo make_closure(const typeinfo* type, const std::string& symbol);
	void add_closure_thunk(const std::string& symbol, const std::string& callee, signatureinfo signature);
	void add_closure_drop();
	bool is_rooted(const typeinfo* type) const;
	valueinfo add_propagate(const expressioninfo& expression, const typeinfo* expected);

	valueinfo add_call(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_named_call(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_member_call(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_function_call(const functioninfo& function, environmentinfo environment, const typeinfo* self, const std::string& name,
		const expressioninfo& call, const std::vector<typesyntax_ptr>& types, const std::optional<valueinfo>& receiver, int slot,
		const typeinfo* expected);
	valueinfo add_method_call(const valueinfo& receiver, const methodinfo& method, const expressioninfo& call,
		const std::vector<typesyntax_ptr>& types, const typeinfo* expected);
	valueinfo add_simple_method_call(
		const valueinfo& receiver, const methodinfo& method, const std::vector<valueinfo>& values, const spaninfo& span);
	valueinfo add_core_call(const std::string& name, const std::vector<valueinfo>& values, const spaninfo& span);
	valueinfo add_pointer_call(const valueinfo& callee, const expressioninfo& call);
	valueinfo add_raw_call(const std::string& callee, const signatureinfo& signature, std::vector<std::string> arguments);
	std::string get_argument(const valueinfo& value, const typeinfo* type, enumitem_mode mode, bool is_external);
	std::string get_receiver(const valueinfo& receiver, const typeinfo* self, bool is_mutating, const spaninfo& span);
	valueinfo add_argument(const expressioninfo& expression, const typeinfo* type, enumitem_mode mode);
	valueinfo add_argument_value(const valueinfo& value, const typeinfo* type, enumitem_mode mode, const spaninfo& span);
	std::vector<const expressioninfo*> get_bound_arguments(const functioninfo& function, const expressioninfo& call);
	valueinfo add_construction(const expressioninfo& expression, const typeinfo* expected);
	valueinfo add_struct_value(
		const declarationinfo& declaration, const std::vector<typesyntax_ptr>& types, const expressioninfo& call, const typeinfo* expected);
	void add_initialization(const typeinfo* type, const std::string& address, const expressioninfo& call);
	void add_memberwise(const typeinfo* type, const std::string& address, const expressioninfo& call);
	const typeinfo* get_inferred(const declarationinfo& declaration, const std::vector<typesyntax_ptr>& types, const expressioninfo& call,
		const typeinfo* expected, const functioninfo* constructor = nullptr);
	void add_default_value(const typeinfo* type, const std::string& address, const spaninfo& span);
	const typeinfo* get_expression_type(const expressioninfo& expression);

	constantinfo get_constant(const expressioninfo& expression, const environmentinfo& environment);
	valueinfo add_constant(const constantinfo& constant, const typeinfo* expected, const spaninfo& span);
	std::string get_initializer(const expressioninfo& expression, const typeinfo* type, const environmentinfo& environment);

	bool check_arguments(const expressioninfo& expression, std::size_t count);
	valueinfo add_size_of(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_align_of(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_type_name(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_needs_drop(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_zeroed(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_forget(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_clone(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_read(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_write(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_drop_at(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_memory_operation(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_volatile_read(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_volatile_write(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_atomic(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_float_function(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_bit_function(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_panic(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_assert(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_embed(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_assembly(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_cycle_counter(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	valueinfo add_breakpoint(const expressioninfo& expression, const std::vector<const typeinfo*>& types, const typeinfo* expected);
	void add_panic_call(const std::string& message, const spaninfo& span);
};

namespace enum_output
{
std::optional<enumitem_output> from_string(std::string_view text);
std::string_view to_string(enumitem_output output);
std::string_view get_extension(enumitem_output output);
}

namespace files
{
result<std::string> read_text(const std::filesystem::path& path);
result<emptyinfo> set_text(const std::filesystem::path& path, std::string_view text);
}

namespace processes
{
result<processinfo> invoke_captured(const std::vector<std::string>& arguments);
result<int> invoke_attached(const std::string& path, const std::vector<std::string>& arguments);
result<processinfo> invoke_process(const std::vector<std::string>& arguments, bool is_captured);
std::vector<std::string> get_directories();
std::filesystem::path get_program_directory();
std::string get_program_name(const std::string& name);
std::vector<std::string> get_launch_line(const std::string& path);
std::vector<std::string> read_console(int count, char** values);
bool has_colors();
std::optional<std::string> find_program(const std::vector<std::string>& names);
}

namespace strings
{
std::string to_escaped(std::string_view text);
std::vector<std::uint16_t> to_wide(std::string_view text);
std::string to_utf8(std::uint32_t code);
std::string to_hexadecimal(std::uint64_t value);
std::uint64_t get_hash(std::string_view text, std::uint64_t seed);
bool is_identifier(std::string_view text);
}

namespace captures
{
std::vector<std::string> find_names(const functioninfo& function);
}

namespace embedded
{
const std::vector<embeddedinfo>& get_library();
const std::vector<embeddedinfo>& get_templates();
}

namespace manifests
{
result<manifestinfo> read_manifest(const std::filesystem::path& directory);
result<manifestinfo> make_script(const std::filesystem::path& file);
result<std::map<std::string, std::filesystem::path>> read_packages(const manifestinfo& manifest);
std::string make_package_name(std::string_view name);
result<std::filesystem::path> find_manifest(const std::filesystem::path& directory);
result<std::filesystem::path> find_root(const std::filesystem::path& start);
}

namespace toolchains
{
result<toolchaininfo> find_toolchain();
}

namespace importlibraries
{
std::string make_library(const std::string& library, const std::vector<std::string>& symbols);
}

namespace headers
{
std::string make_header(const std::string& name, const std::vector<exportinfo>& exports);
}

namespace builds
{
result<artifactinfo> make_artifact(const manifestinfo& manifest, bool is_check_only);
}

namespace commands
{
using handler = int (*)(const argumentsinfo&);

argumentsinfo read_arguments(const std::vector<std::string>& values);
result<manifestinfo> read_target(const argumentsinfo& arguments);
int show_failure(const std::string& message);
int show_artifact(const result<artifactinfo>& artifact);
int invoke_new(const argumentsinfo& arguments);
int invoke_build(const argumentsinfo& arguments);
int invoke_run(const argumentsinfo& arguments);
int invoke_test(const argumentsinfo& arguments);
int invoke_check(const argumentsinfo& arguments);
int invoke_clean(const argumentsinfo& arguments);
int invoke_doctor(const argumentsinfo& arguments);
int invoke_version(const argumentsinfo& arguments);
int invoke_help(const argumentsinfo& arguments);
}

}
