#include <cctype>
#include "assembler.hpp"
#include "cpu.hpp"
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

struct Token {
    std::string kind;
    std::string text;
    int line = 1;
};

struct Expr {
    std::string op;
    std::string value;
    std::vector<Expr> kids;
};

struct Stmt {
    std::string op;
    std::string value;
    std::vector<Expr> exprs;
    std::vector<Stmt> body;
    std::vector<Stmt> else_body;
};

struct Param {
    std::string type;
    std::string name;
};

struct Function {
    std::string name;
    std::vector<Param> params;
    std::vector<Stmt> body;
};

struct Program {
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> structs;
    std::vector<Stmt> globals;
    std::vector<Function> functions;
};

std::string read_file(const std::string& path) {
    std::ifstream file(path);
    if (!file) throw std::runtime_error("cannot open " + path);
    std::ostringstream out;
    out << file.rdbuf();
    return out.str();
}

bool ident_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

void replace_identifier(std::string& line, const std::string& key, const std::string& value) {
    for (size_t pos = 0; (pos = line.find(key, pos)) != std::string::npos;) {
        const bool left = pos == 0 || !ident_char(line[pos - 1]);
        const bool right = pos + key.size() >= line.size() || !ident_char(line[pos + key.size()]);
        if (left && right) {
            line.replace(pos, key.size(), value);
            pos += value.size();
        } else {
            pos += key.size();
        }
    }
}

std::string directory_of(const std::string& path) {
    const size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? std::string{} : path.substr(0, slash + 1);
}

std::string preprocess(const std::string& path, std::map<std::string, std::string> defs = {}) {
    std::istringstream in(read_file(path));
    std::ostringstream out;
    std::string line;
    std::vector<bool> active{true};
    const std::string dir = directory_of(path);

    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string directive;
        ls >> directive;
        if (directive == "#include") {
            std::string quoted;
            ls >> quoted;
            if (active.back() && quoted.size() >= 2) {
                const std::string include_name = quoted.substr(1, quoted.size() - 2);
                const std::string local_path = dir + include_name;
                std::ifstream local(local_path);
                if (local) out << preprocess(local_path, defs);
                else {
                    const std::string std_path = "lib4cc/" + include_name;
                    out << preprocess(std_path, defs);
                }
            }
            continue;
        }
        if (directive == "#define") {
            std::string key;
            std::string value;
            ls >> key;
            std::getline(ls, value);
            if (active.back()) defs[key] = value.empty() ? "1" : value.substr(value[0] == ' ' ? 1 : 0);
            continue;
        }
        if (directive == "#ifdef") {
            std::string key;
            ls >> key;
            active.push_back(active.back() && defs.count(key));
            continue;
        }
        if (directive == "#else") {
            const bool parent = active.size() > 1 ? active[active.size() - 2] : true;
            active.back() = parent && !active.back();
            continue;
        }
        if (directive == "#endif") {
            if (active.size() > 1) active.pop_back();
            continue;
        }
        if (!active.back()) continue;
        for (const auto& [key, value] : defs) replace_identifier(line, key, value);
        out << line << '\n';
    }
    return out.str();
}

std::vector<Token> lex(const std::string& src) {
    std::vector<Token> tokens;
    int line = 1;
    for (size_t i = 0; i < src.size();) {
        const char c = src[i];
        if (c == '\n') { ++line; ++i; continue; }
        if (std::isspace(static_cast<unsigned char>(c))) { ++i; continue; }
        if (c == '/' && i + 1 < src.size() && src[i + 1] == '/') {
            while (i < src.size() && src[i] != '\n') ++i;
            continue;
        }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            const size_t start = i++;
            while (i < src.size() && ident_char(src[i])) ++i;
            tokens.push_back({"id", src.substr(start, i - start), line});
            continue;
        }
        if (std::isdigit(static_cast<unsigned char>(c))) {
            const size_t start = i++;
            if (c == '0' && i < src.size() && (src[i] == 'x' || src[i] == 'X')) {
                ++i;
                while (i < src.size() && std::isxdigit(static_cast<unsigned char>(src[i]))) ++i;
            } else {
                while (i < src.size() && std::isdigit(static_cast<unsigned char>(src[i]))) ++i;
            }
            tokens.push_back({"num", src.substr(start, i - start), line});
            continue;
        }
        const std::string two = i + 1 < src.size() ? src.substr(i, 2) : std::string{};
        if (two == "==" || two == "!=" || two == "<=" || two == ">=" || two == "&&" || two == "||") {
            tokens.push_back({"op", two, line});
            i += 2;
            continue;
        }
        tokens.push_back({std::string(1, c), std::string(1, c), line});
        ++i;
    }
    tokens.push_back({"eof", "", line});
    return tokens;
}

int parse_int(const std::string& text) {
    return std::stoi(text, nullptr, 0);
}

struct Parser {
    explicit Parser(std::vector<Token> tokens) : toks(std::move(tokens)) {}

    Program parse_program() {
        Program p;
        while (!at("eof")) {
            if (text() == "struct") parse_struct(p);
            else if (text() == "fn" || text() == "function") p.functions.push_back(parse_function(p));
            else p.globals.push_back(parse_stmt(p));
        }
        return p;
    }

    std::vector<Token> toks;
    size_t i = 0;

    bool at(const std::string& wanted) const { return toks[i].kind == wanted || toks[i].text == wanted; }
    std::string text() const { return toks[i].text; }
    Token take() { return toks[i++]; }

    void expect(const std::string& wanted) {
        if (!at(wanted)) throw std::runtime_error("line " + std::to_string(toks[i].line) + ": expected '" + wanted + "', got '" + text() + "'");
        ++i;
    }

    static bool is_builtin_type(const std::string& name) {
        return name == "bit" || name == "nibble" || name == "byte" || name == "addr";
    }

    bool is_type(const Program& p, const std::string& name) const {
        return is_builtin_type(name) || p.structs.count(name);
    }

    void parse_struct(Program& p) {
        expect("struct");
        const std::string name = take().text;
        expect("{");
        std::vector<std::pair<std::string, std::string>> fields;
        while (!at("}")) {
            const std::string type = take().text;
            std::string field = take().text;
            if (at("[")) {
                take();
                field += "[" + take().text + "]";
                expect("]");
            }
            expect(";");
            fields.push_back({type, field});
        }
        expect("}");
        expect(";");
        p.structs[name] = fields;
    }

    Function parse_function(const Program& p) {
        if (text() == "fn") expect("fn"); else expect("function");
        Function fn{take().text, {}, {}};
        expect("(");
        if (!at(")")) {
            while (true) {
                const std::string type = take().text;
                const std::string name = take().text;
                fn.params.push_back({type, name});
                if (!at(",")) break;
                take();
            }
        }
        expect(")");
        fn.body = parse_block(p);
        return fn;
    }

    std::vector<Stmt> parse_block(const Program& p) {
        expect("{");
        std::vector<Stmt> body;
        while (!at("}")) body.push_back(parse_stmt(p));
        expect("}");
        return body;
    }

    Stmt parse_decl(const Program& p, const std::string& type) {
        std::string name = take().text;
        Stmt s{"decl", type, {}, {}, {}};
        if (at("[")) {
            take();
            name += "[" + take().text + "]";
            expect("]");
        }
        s.exprs.push_back({"name", name, {}});
        if (at("=")) {
            take();
            s.exprs.push_back(parse_expr());
        }
        expect(";");
        (void)p;
        return s;
    }

    Stmt parse_stmt(const Program& p) {
        if (text() == "const") {
            take();
            const std::string type = take().text;
            const std::string name = take().text;
            expect("=");
            Stmt s{"const", type, {parse_expr()}, {}, {}};
            s.exprs.insert(s.exprs.begin(), {"name", name, {}});
            expect(";");
            return s;
        }
        if (is_type(p, text())) return parse_decl(p, take().text);
        if (text() == "if") {
            take();
            expect("(");
            Stmt s{"if", "", {parse_expr()}, {}, {}};
            expect(")");
            s.body = parse_block(p);
            if (text() == "else") {
                take();
                s.else_body = parse_block(p);
            }
            return s;
        }
        if (text() == "while") {
            take();
            expect("(");
            Stmt s{"while", "", {parse_expr()}, {}, {}};
            expect(")");
            s.body = parse_block(p);
            return s;
        }
        if (text() == "goto") {
            take();
            Stmt s{"goto", take().text, {}, {}, {}};
            expect(";");
            return s;
        }
        if (text() == "call") {
            take();
            Stmt s{"call", take().text, {}, {}, {}};
            if (at("(")) {
                take();
                if (!at(")")) {
                    while (true) {
                        s.exprs.push_back(parse_expr());
                        if (!at(",")) break;
                        take();
                    }
                }
                expect(")");
            }
            expect(";");
            return s;
        }
        if (text() == "return") {
            take();
            Stmt s{"return", "", {}, {}, {}};
            if (!at(";")) s.exprs.push_back(parse_expr());
            expect(";");
            return s;
        }
        if (text() == "out") {
            take();
            expect("(");
            Stmt s{"out", "", {parse_expr()}, {}, {}};
            if (at(",")) {
                take();
                s.exprs.push_back(parse_expr());
            }
            expect(")");
            expect(";");
            return s;
        }
        if (text() == "asm") {
            take();
            expect("{");
            std::ostringstream raw;
            int last_line = toks[i].line;
            while (!at("}")) {
                if (toks[i].line != last_line) { raw << '\n'; last_line = toks[i].line; }
                if (toks[i].text != ",") raw << toks[i].text << ' ';
                take();
            }
            expect("}");
            return {"asm", raw.str(), {}, {}, {}};
        }
        const std::string name = parse_lvalue();
        if (at(":")) {
            take();
            return {"label", name, {}, {}, {}};
        }
        expect("=");
        Stmt s{"assign", name, {parse_expr()}, {}, {}};
        expect(";");
        return s;
    }

    std::string parse_lvalue() {
        std::string name = take().text;
        while (at(".") || at("[")) {
            if (at(".")) {
                take();
                name += "." + take().text;
            } else {
                take();
                name += "[" + take().text + "]";
                expect("]");
            }
        }
        return name;
    }

    Expr parse_expr() { return parse_or(); }

    Expr parse_or() {
        Expr lhs = parse_and();
        while (at("||")) {
            const std::string op = take().text;
            lhs = {op, "", {lhs, parse_and()}};
        }
        return lhs;
    }

    Expr parse_and() {
        Expr lhs = parse_compare();
        while (at("&&")) {
            const std::string op = take().text;
            lhs = {op, "", {lhs, parse_compare()}};
        }
        return lhs;
    }

    Expr parse_compare() {
        Expr lhs = parse_add();
        while (at("==") || at("!=") || at("<") || at(">") || at("<=") || at(">=")) {
            const std::string op = take().text;
            lhs = {op, "", {lhs, parse_add()}};
        }
        return lhs;
    }

    Expr parse_add() {
        Expr lhs = parse_unary();
        while (at("+") || at("-")) {
            const std::string op = take().text;
            lhs = {op, "", {lhs, parse_unary()}};
        }
        return lhs;
    }

    Expr parse_unary() {
        if (at("-")) {
            take();
            return {"neg", "", {parse_unary()}};
        }
        if (at("!")) {
            take();
            return {"!", "", {parse_unary()}};
        }
        if (at("(")) {
            take();
            Expr e = parse_expr();
            expect(")");
            return e;
        }
        if (at("num")) return {"num", take().text, {}};
        if (at("id")) {
            std::string name = take().text;
            while (at(".") || at("[")) {
                if (at(".")) {
                    take();
                    name += "." + take().text;
                } else {
                    take();
                    name += "[" + take().text + "]";
                    expect("]");
                }
            }
            if (at("(")) {
                take();
                std::vector<Expr> args;
                if (!at(")")) {
                    while (true) {
                        args.push_back(parse_expr());
                        if (!at(",")) break;
                        take();
                    }
                }
                expect(")");
                return {"call", name, args};
            }
            return {"var", name, {}};
        }
        throw std::runtime_error("line " + std::to_string(toks[i].line) + ": bad expression");
    }
};

struct Symbol {
    std::string type;
    int address = 0;
    int width = 1;
    bool is_const = false;
    int const_value = 0;
    int element_width = 1;
    int array_len = 0;
};

struct CodeGen {
    explicit CodeGen(const Program& program) : p(program) {}

    const Program& p;
    std::map<std::string, Symbol> symbols;
    int next_ram = 0;
    int label_id = 0;
    static constexpr int ram_selectable_nibbles = 0x100;
    static constexpr int user_ram_limit = 0xef;
    int return_slot = user_ram_limit;
    int temp_base = return_slot + 1;
    int temp_depth = 0;
    std::ostringstream asm_out;
    std::vector<std::string> memory_map;

    int type_width(const std::string& type) const {
        if (type == "bit") return 1;
        if (type == "nibble") return 1;
        if (type == "byte") return 2;
        if (type == "addr") return 3;
        const auto it = p.structs.find(type);
        if (it == p.structs.end()) throw std::runtime_error("unknown type: " + type);
        int width = 0;
        for (const auto& [field_type, unused] : it->second) {
            (void)unused;
            width += type_width(field_type);
        }
        return width;
    }

    int literal_or_const(const std::string& value_text) const {
        Expr expr{"var", value_text, {}};
        try { return const_eval(expr); } catch (const std::exception&) { return parse_int(value_text); }
    }

    std::pair<std::string, int> split_array_decl(const std::string& name) const {
        const size_t open = name.find('[');
        if (open == std::string::npos) return {name, 0};
        const size_t close = name.find(']', open);
        if (close == std::string::npos) throw std::runtime_error("bad array declaration: " + name);
        return {name.substr(0, open), literal_or_const(name.substr(open + 1, close - open - 1))};
    }

    std::pair<std::string, int> split_indexed_name(const std::string& name) {
        const size_t open = name.find('[');
        if (open == std::string::npos) return {name, -1};
        const size_t close = name.find(']', open);
        if (close == std::string::npos) throw std::runtime_error("bad indexed name: " + name);
        return {name.substr(0, open), literal_or_const(name.substr(open + 1, close - open - 1))};
    }

    void require_ram_range(int address, int width, const std::string& name) const {
        if (address < 0 || width < 0 || address + width > ram_selectable_nibbles) {
            throw std::runtime_error("symbol uses RAM outside the 4004-selectable 8-bit RAM window: " + name);
        }
    }

    void reserve_user_ram(int width, const std::string& name) const {
        if (next_ram + width > user_ram_limit) {
            throw std::runtime_error("4CC RAM exhausted by " + name + ": user storage is limited to 239 nibbles before return/temp slots");
        }
    }

    void declare_storage_symbol(const std::string& type, const std::string& name, int address, int width, int element_width = 1, int array_len = 0) {
        require_ram_range(address, width, name);
        symbols[name] = {type, address, width, false, 0, element_width, array_len};
    }

    void record_memory_symbol(const std::string& name, int address, int width, const std::string& type) {
        std::ostringstream row;
        row << std::hex << std::setw(2) << std::setfill('0') << address << " "
            << std::dec << width << " " << type << " " << name;
        memory_map.push_back(row.str());
    }

    void declare_flat(const std::string& type, const std::string& name) {
        const auto [base_name, array_len] = split_array_decl(name);
        const int elem_width = type_width(type);
        const int count = array_len > 0 ? array_len : 1;
        reserve_user_ram(elem_width * count, base_name);
        const int allocated_base = next_ram;
        if (Parser::is_builtin_type(type)) {
            declare_storage_symbol(type, base_name, next_ram, elem_width * count, elem_width, array_len);
            for (int i = 0; i < count; ++i) {
                declare_storage_symbol(type, base_name + "[" + std::to_string(i) + "]", next_ram + i * elem_width, elem_width);
            }
            next_ram += elem_width * count;
            record_memory_symbol(base_name, allocated_base, elem_width * count, type);
            return;
        }
        const int base = next_ram;
        declare_storage_symbol(type, base_name, base, elem_width * count, elem_width, array_len);
        for (int i = 0; i < count; ++i) declare_struct_instance(type, base_name + (array_len > 0 ? "[" + std::to_string(i) + "]" : ""), base + i * elem_width);
        next_ram = base + elem_width * count;
        record_memory_symbol(base_name, base, elem_width * count, type);
    }

    void declare_struct_instance(const std::string& type, const std::string& name, int base) {
        int offset = 0;
        for (const auto& [field_type, raw_field_name] : p.structs.at(type)) {
            const auto [field_name, field_array_len] = split_array_decl(raw_field_name);
            const int elem_width = type_width(field_type);
            const int count = field_array_len > 0 ? field_array_len : 1;
            declare_field(name + "." + field_name, field_type, base + offset, count, field_array_len);
            offset += elem_width * count;
        }
    }

    void declare_field(const std::string& name, const std::string& type, int address, int count = 1, int array_len = 0) {
        const int elem_width = type_width(type);
        declare_storage_symbol(type, name, address, elem_width * count, elem_width, array_len);
        for (int i = 0; i < count; ++i) {
            const std::string indexed = name + "[" + std::to_string(i) + "]";
            if (Parser::is_builtin_type(type)) {
                declare_storage_symbol(type, indexed, address + i * elem_width, elem_width);
            } else {
                declare_struct_instance(type, indexed, address + i * elem_width);
            }
        }
        if (!Parser::is_builtin_type(type) && array_len == 0) declare_struct_instance(type, name, address);
    }

    int const_eval(const Expr& e) const {
        if (e.op == "num") return parse_int(e.value);
        if (e.op == "var") {
            const auto it = symbols.find(e.value);
            if (it != symbols.end() && it->second.is_const) return it->second.const_value;
            throw std::runtime_error("not a constant: " + e.value);
        }
        if (e.op == "neg") return (-const_eval(e.kids[0])) & 0x0f;
        if (e.op == "!") return !const_eval(e.kids[0]);
        const int a = const_eval(e.kids[0]);
        const int b = const_eval(e.kids[1]);
        if (e.op == "+") return (a + b) & 0x0f;
        if (e.op == "-") return (a - b) & 0x0f;
        if (e.op == "==") return a == b;
        if (e.op == "!=") return a != b;
        if (e.op == "<") return a < b;
        if (e.op == ">") return a > b;
        if (e.op == "<=") return a <= b;
        if (e.op == ">=") return a >= b;
        if (e.op == "&&") return (a != 0) && (b != 0);
        if (e.op == "||") return (a != 0) || (b != 0);
        throw std::runtime_error("bad constant expression");
    }

    std::string new_label(const std::string& prefix) { return "__" + prefix + std::to_string(label_id++); }

    void select_mem(int address) {
        asm_out << "FIM R0, $" << std::hex << (address & 0xff) << std::dec << "\nSRC R0\n";
    }

    void emit_jcn(int condition, const std::string& target) {
        asm_out << "JCN $" << std::hex << (condition & 0x0f) << std::dec << ", " << target << "\n";
    }

    void emit_jz(const std::string& target) { emit_jcn(0x4, target); }
    void emit_jnz(const std::string& target) { emit_jcn(0xc, target); }
    void emit_jc(const std::string& target) { emit_jcn(0x2, target); }
    void emit_jnc(const std::string& target) { emit_jcn(0xa, target); }
    void emit_jun(const std::string& target) { asm_out << "JUN " << target << "\n"; }

    void store_acc(int address) {
        select_mem(address);
        asm_out << "WRM\n";
    }

    void load_mem(int address) {
        select_mem(address);
        asm_out << "RDM\n";
    }

    Symbol& require_symbol(const std::string& name) {
        const auto it = symbols.find(name);
        if (it != symbols.end()) return symbols[name];
        const auto [base, index] = split_indexed_name(name);
        if (index >= 0 && symbols.count(base)) {
            const Symbol base_symbol = symbols[base];
            if (index < 0 || (base_symbol.array_len > 0 && index >= base_symbol.array_len)) throw std::runtime_error("array index out of range: " + name);
            symbols[name] = {base_symbol.type, base_symbol.address + index * base_symbol.element_width, base_symbol.element_width, false, 0, base_symbol.element_width, 0};
            return symbols[name];
        }
        throw std::runtime_error("undefined symbol: " + name);
    }

    const Function* find_function(const std::string& name) const {
        for (const Function& fn : p.functions) if (fn.name == name) return &fn;
        return nullptr;
    }

    void emit_call(const std::string& name, const std::vector<Expr>& args) {
        if (name == "in") {
            if (args.size() != 1) throw std::runtime_error("in(port) expects one argument");
            const int port = const_eval(args[0]) & 0x0f;
            asm_out << "FIM R0, $" << std::hex << ((port & 0x0f) << 4) << std::dec << "\nSRC R0\nRDR\n";
            return;
        }
        const Function* fn = find_function(name);
        if (fn && args.size() != fn->params.size()) throw std::runtime_error("wrong argument count for function " + name);
        if (fn) {
            for (size_t i = 0; i < args.size(); ++i) {
                emit_expr(args[i]);
                store_acc(require_symbol(fn->params[i].name).address);
            }
        }
        asm_out << "JMS " << name << "\n";
    }

    void emit_expr(const Expr& e) {
        if (e.op == "num") {
            asm_out << "LDM " << (parse_int(e.value) & 0x0f) << "\n";
            return;
        }
        if (e.op == "var") {
            Symbol& s = require_symbol(e.value);
            if (s.is_const) asm_out << "LDM " << (s.const_value & 0x0f) << "\n";
            else load_mem(s.address);
            return;
        }
        if (e.op == "call") {
            emit_call(e.value, e.kids);
            if (e.value != "in") load_mem(return_slot);
            return;
        }
        if (e.op == "neg") {
            emit_expr(e.kids[0]);
            asm_out << "XCH R14\nLDM 0\nCLC\nSUB R14\n";
            return;
        }
        if (e.op == "!") {
            const std::string yes = new_label("not_yes");
            const std::string done = new_label("not_done");
            emit_expr(e.kids[0]);
            emit_jz(yes);
            asm_out << "LDM 0\n";
            emit_jun(done);
            asm_out << yes << ":\nLDM 1\n" << done << ":\n";
            return;
        }
        const int temp = temp_base + temp_depth++;
        if (temp >= ram_selectable_nibbles) throw std::runtime_error("expression is too deep for the 4004 temp RAM window");
        emit_expr(e.kids[0]);
        store_acc(temp);
        emit_expr(e.kids[1]);
        asm_out << "XCH R14\n";
        load_mem(temp);
        --temp_depth;

        if (e.op == "+") asm_out << "CLC\nADD R14\n";
        else if (e.op == "-") asm_out << "CLC\nSUB R14\n";
        else if (e.op == "&&") emit_logical_and();
        else if (e.op == "||") emit_logical_or();
        else emit_compare(e.op);
    }

    void emit_logical_and() {
        const std::string false_label = new_label("and_false");
        const std::string done = new_label("and_done");
        emit_jz(false_label);
        asm_out << "LD R14\n";
        emit_jz(false_label);
        asm_out << "LDM 1\n";
        emit_jun(done);
        asm_out << false_label << ":\nLDM 0\n" << done << ":\n";
    }

    void emit_logical_or() {
        const std::string true_label = new_label("or_true");
        const std::string done = new_label("or_done");
        emit_jnz(true_label);
        asm_out << "LD R14\n";
        emit_jnz(true_label);
        asm_out << "LDM 0\n";
        emit_jun(done);
        asm_out << true_label << ":\nLDM 1\n" << done << ":\n";
    }

    void emit_compare(const std::string& op) {
        const std::string yes = new_label("cmp_yes");
        const std::string done = new_label("cmp_done");
        asm_out << "CLC\nSUB R14\n";
        if (op == "==") emit_jz(yes);
        else if (op == "!=") emit_jnz(yes);
        else if (op == "<") emit_jc(yes);
        else if (op == ">=") emit_jnc(yes);
        else if (op == ">") {
            emit_jc(done);
            emit_jz(done);
            emit_jun(yes);
            asm_out << done << ":\nLDM 0\n";
            emit_jun(done + "_end");
            asm_out << yes << ":\nLDM 1\n" << done << "_end:\n";
            return;
        } else if (op == "<=") {
            emit_jc(yes);
            emit_jz(yes);
        }
        asm_out << "LDM 0\n";
        emit_jun(done);
        asm_out << yes << ":\nLDM 1\n" << done << ":\n";
    }


    void store_expr_to_symbol(const std::string& name, const Expr& expr) {
        Symbol& symbol = require_symbol(name);
        if (symbol.width == 1) {
            emit_expr(expr);
            if (symbol.type == "bit") {
                const std::string one = new_label("bit_one");
                const std::string done = new_label("bit_done");
                emit_jz(done);
                asm_out << "LDM 1\n";
                emit_jun(one);
                asm_out << done << ":\nLDM 0\n" << one << ":\n";
            }
            store_acc(symbol.address);
            return;
        }
        try {
            const int value = const_eval(expr);
            for (int i = 0; i < symbol.width; ++i) {
                asm_out << "LDM " << ((value >> (i * 4)) & 0x0f) << "\n";
                store_acc(symbol.address + i);
            }
        } catch (const std::exception&) {
            emit_expr(expr);
            store_acc(symbol.address);
            for (int i = 1; i < symbol.width; ++i) {
                asm_out << "LDM 0\n";
                store_acc(symbol.address + i);
            }
        }
    }

    void emit_decl(const Stmt& s) {
        const std::string name = s.exprs[0].value;
        declare_flat(s.value, name);
        if (s.exprs.size() > 1) store_expr_to_symbol(name, s.exprs[1]);
    }

    void emit_stmt(const Stmt& s) {
        if (s.op == "const") {
            const std::string name = s.exprs[0].value;
            symbols[name] = {s.value, -1, type_width(s.value), true, const_eval(s.exprs[1])};
            return;
        }
        if (s.op == "decl") { emit_decl(s); return; }
        if (s.op == "assign") {
            store_expr_to_symbol(s.value, s.exprs[0]);
            return;
        }
        if (s.op == "out") {
            int port = 0;
            const Expr* value_expr = &s.exprs[0];
            if (s.exprs.size() == 2) {
                port = const_eval(s.exprs[0]) & 0x0f;
                value_expr = &s.exprs[1];
            }
            emit_expr(*value_expr);
            asm_out << "FIM R0, $" << std::hex << ((port & 0x0f) << 4) << std::dec << "\nSRC R0\nWRR\n";
            return;
        }
        if (s.op == "label") { asm_out << s.value << ":\n"; return; }
        if (s.op == "goto") { emit_jun(s.value); return; }
        if (s.op == "call") { emit_call(s.value, s.exprs); return; }
        if (s.op == "asm") { asm_out << s.value << "\n"; return; }
        if (s.op == "return") {
            if (!s.exprs.empty()) {
                emit_expr(s.exprs[0]);
                store_acc(return_slot);
            }
            asm_out << "BBL 0\n";
            return;
        }
        if (s.op == "if") {
            const std::string else_label = new_label("else");
            const std::string end = new_label("endif");
            emit_expr(s.exprs[0]);
            emit_jz(s.else_body.empty() ? end : else_label);
            emit_block(s.body);
            if (!s.else_body.empty()) {
                emit_jun(end);
                asm_out << else_label << ":\n";
                emit_block(s.else_body);
            }
            asm_out << end << ":\n";
            return;
        }
        if (s.op == "while") {
            const std::string start = new_label("while");
            const std::string end = new_label("wend");
            asm_out << start << ":\n";
            emit_expr(s.exprs[0]);
            emit_jz(end);
            emit_block(s.body);
            emit_jun(start);
            asm_out << end << ":\n";
            return;
        }
        throw std::runtime_error("unknown statement: " + s.op);
    }

    void emit_block(const std::vector<Stmt>& body) {
        for (const Stmt& stmt : body) emit_stmt(stmt);
    }

    std::string memory_report(size_t rom_bytes) const {
        std::ostringstream out;
        out << "ROM_BYTES " << rom_bytes << "\n";
        out << "ROM_FREE " << (i4004::ROM_SIZE - rom_bytes) << "\n";
        out << "RAM_USER_NIBBLES " << next_ram << "\n";
        out << "RAM_USER_FREE " << (user_ram_limit - next_ram) << "\n";
        out << "RETURN_SLOT ef\n";
        out << "TEMP_SLOTS f0-ff\n";
        out << "SYMBOLS\n";
        for (const std::string& row : memory_map) out << row << "\n";
        return out.str();
    }

    std::string generate() {
        asm_out << "; 4CC generated Intel 4004 assembly\nJUN __main\n";
        for (const Function& fn : p.functions) {
            for (const Param& param : fn.params) if (!symbols.count(param.name)) declare_flat(param.type, param.name);
            asm_out << fn.name << ":\n";
            emit_block(fn.body);
            asm_out << "BBL 0\n";
        }
        asm_out << "__main:\n";
        emit_block(p.globals);
        asm_out << "__stop:\nJUN __stop\n";
        return asm_out.str();
    }
};

void write_outputs(const std::string& prefix, const std::string& asm_code, const std::vector<uint8_t>& bytes, const std::string& map_text) {
    std::ofstream asm_file(prefix + ".asm");
    asm_file << asm_code;
    std::ofstream hex(prefix + ".hex");
    hex << i4004::bytes_to_hex(bytes);
    std::ofstream map(prefix + ".map");
    map << map_text;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::cerr << "usage: 4cc <input.c4> <out-prefix>\n";
        return 2;
    }
    try {
        Parser parser(lex(preprocess(argv[1])));
        Program program = parser.parse_program();
        CodeGen gen(program);
        const std::string asm_code = gen.generate();
        const std::vector<uint8_t> bytes = i4004::assemble_bytes(asm_code);
        write_outputs(argv[2], asm_code, bytes, gen.memory_report(bytes.size()));
    } catch (const std::exception& e) {
        std::cerr << "4cc: " << e.what() << "\n";
        return 1;
    }
}
