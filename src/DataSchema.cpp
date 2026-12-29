#include "DataSchema.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <vector>

namespace DataFormat {
namespace {
    struct Token {
        std::string text;
        size_t begin = 0;
        size_t end = 0;
        int line = 1;
    };

    struct Type;
    struct Expression {
        enum class Kind { Literal, Path, Call, Not, And, Or, Compare, Modulo };
        Kind kind = Kind::Literal;
        Value literal;
        std::string text;
        std::shared_ptr<Expression> left;
        std::shared_ptr<Expression> right;
        std::vector<std::shared_ptr<Expression>> arguments;
    };
    struct Field {
        std::string name;
        std::shared_ptr<Type> type;
        std::optional<Value> defaultValue;
        std::shared_ptr<Expression> condition;
        std::string conditionText;
    };
    struct Type {
        enum class Kind { Primitive, Named, Object, Array, Map, Range, Union };
        Kind kind = Kind::Primitive;
        std::string name;
        std::vector<std::shared_ptr<Type>> alternatives;
        std::vector<Field> fields;
        int64_t minimumSize = 0;
        int64_t maximumSize = -1;
        std::optional<Value> minimum;
        std::optional<Value> maximum;
    };
    struct Enumeration {
        std::string type;
        std::map<std::string, Value> entries;
    };
    struct Schema {
        std::string tag;
        bool strict = false;
        std::optional<int64_t> version;
        struct Migration {
            int64_t from = 0;
            int64_t to = 0;
            std::string guidance;
        };
        std::vector<Migration> migrations;
        std::map<std::string, Enumeration> enums;
        std::map<std::string, std::shared_ptr<Type>> aliases;
        std::vector<Field> rules;
    };

    class SchemaParser {
    public:
        explicit SchemaParser(const std::string& input) : source(input) { tokenize(); }

        bool Parse(Schema& schema) {
            bool hasRules = false;
            bool hasStrict = false;
            skipSeparators();
            while (!atEnd() && error.empty()) {
                const std::string name = identifier();
                if (!expect(":")) break;
                if (name == "schema_tag") {
                    if (!schema.tag.empty()) return fail("duplicate schema_tag");
                    schema.tag = identifier();
                } else if (name == "rules") {
                    if (hasRules) return fail("duplicate rules");
                    hasRules = true;
                    if (!objectFields(schema.rules)) return false;
                } else if (name == "strict") {
                    if (hasStrict) return fail("duplicate strict");
                    hasStrict = true;
                    Value value;
                    if (!literal(value) || !value.IsBool()) return fail("strict must be boolean");
                    schema.strict = value.AsBool();
                } else if (name == "schema_version") {
                    int64_t version;
                    if (!integer(version) || version < 1) return fail("schema_version must be positive");
                    if (schema.version) return fail("duplicate schema_version");
                    schema.version = version;
                } else if (name == "migration") {
                    Value value;
                    if (!literal(value) || !value.IsObject()) return fail("migration must be an object");
                    const Object& object = value.AsObject();
                    std::set<std::string> migrationFields;
                    for (const auto& entry : object.entries) {
                        if ((entry.first != "from" && entry.first != "to" && entry.first != "guidance") ||
                            !migrationFields.insert(entry.first).second)
                            return fail("unknown or duplicate migration field '" + entry.first + "'");
                    }
                    const Value* from = object.Get("from");
                    const Value* to = object.Get("to");
                    const Value* guidance = object.Get("guidance");
                    if (!from || !from->IsInt() || !to || !to->IsInt() ||
                        from->AsInt() < 1 || to->AsInt() <= from->AsInt() ||
                        !guidance || !guidance->IsString() || guidance->AsString().empty())
                        return fail("migration requires positive from/to versions and guidance");
                    schema.migrations.push_back({from->AsInt(), to->AsInt(), guidance->AsString()});
                } else {
                    if (accept("type")) {
                        if (!expect("<")) return false;
                        auto type = parseType();
                        if (!type || !expect(">")) return false;
                        if (!schema.aliases.emplace(name, std::move(type)).second)
                            return fail("duplicate type '" + name + "'");
                        skipSeparators();
                        continue;
                    }
                    if (!expect("enum") || !expect("<")) return false;
                    Enumeration enumeration;
                    enumeration.type = identifier();
                    if (!expect(">") || !expect("{")) return false;
                    skipSeparators();
                    while (!atEnd() && !is("}") && error.empty()) {
                        const std::string entry = identifier();
                        if (!expect("=")) return false;
                        Value value;
                        if (!literal(value)) return false;
                        if (!enumeration.entries.emplace(entry, std::move(value)).second)
                            return fail("duplicate enum entry '" + entry + "'");
                        skipSeparators();
                    }
                    if (!expect("}")) return false;
                    if (!schema.enums.emplace(name, std::move(enumeration)).second)
                        return fail("duplicate enum '" + name + "'");
                }
                skipSeparators();
            }
            if (!error.empty()) return false;
            if (schema.tag.empty()) return fail("missing schema_tag");
            if (!hasRules) return fail("missing rules");
            return true;
        }

        std::string error;

    private:
        const std::string& source;
        std::vector<Token> tokens;
        size_t index = 0;

        bool fail(const std::string& message) {
            if (error.empty()) error = "line " + std::to_string(tokens[index].line) + ": " + message;
            return false;
        }
        bool atEnd() const { return tokens[index].text.empty(); }
        bool is(const char* text) const { return tokens[index].text == text; }
        bool accept(const char* text) {
            if (!is(text)) return false;
            ++index;
            return true;
        }
        bool expect(const char* text) {
            if (accept(text)) return true;
            return fail("expected '" + std::string(text) + "', got '" + tokens[index].text + "'");
        }
        void skipSeparators() {
            while (accept("\n") || accept(",")) {}
        }
        std::string identifier() {
            const std::string text = tokens[index].text;
            if (text.empty() || !(std::isalpha(static_cast<unsigned char>(text[0])) || text[0] == '_')) {
                fail("expected identifier");
                return {};
            }
            ++index;
            return text;
        }
        void tokenize() {
            size_t pos = 0;
            int line = 1;
            while (pos < source.size()) {
                const size_t start = pos;
                const char c = source[pos];
                if (c == ' ' || c == '\t' || c == '\r') { ++pos; continue; }
                if (c == '#') {
                    while (pos < source.size() && source[pos] != '\n') ++pos;
                    continue;
                }
                if (c == '\n') {
                    tokens.push_back({"\n", pos, pos + 1, line++});
                    ++pos;
                    continue;
                }
                if (c == '"') {
                    ++pos;
                    while (pos < source.size() && source[pos] != '"' && source[pos] != '\n') {
                        if (source[pos] == '\\' && pos + 1 < source.size()) ++pos;
                        ++pos;
                    }
                    if (pos >= source.size() || source[pos] != '"') {
                        tokens.push_back({"<unterminated string>", start, pos, line});
                        continue;
                    }
                    ++pos;
                } else if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
                    while (pos < source.size() &&
                           (std::isalnum(static_cast<unsigned char>(source[pos])) || source[pos] == '_')) ++pos;
                } else if (std::isdigit(static_cast<unsigned char>(c)) ||
                           (c == '-' && pos + 1 < source.size() &&
                            std::isdigit(static_cast<unsigned char>(source[pos + 1])))) {
                    if (c == '-') ++pos;
                    while (pos < source.size() && std::isdigit(static_cast<unsigned char>(source[pos]))) ++pos;
                    if (pos + 1 < source.size() && source[pos] == '.' &&
                        std::isdigit(static_cast<unsigned char>(source[pos + 1]))) {
                        ++pos;
                        while (pos < source.size() && std::isdigit(static_cast<unsigned char>(source[pos]))) ++pos;
                    }
                    if (pos < source.size() && (source[pos] == 'e' || source[pos] == 'E')) {
                        ++pos;
                        if (pos < source.size() && (source[pos] == '+' || source[pos] == '-')) ++pos;
                        while (pos < source.size() && std::isdigit(static_cast<unsigned char>(source[pos]))) ++pos;
                    }
                    if (pos < source.size() && (source[pos] == 'f' || source[pos] == 'F')) ++pos;
                } else if (pos + 1 < source.size() &&
                           ((c == '<' && source[pos + 1] == '=') ||
                            (c == '>' && source[pos + 1] == '=') ||
                            (c == '=' && source[pos + 1] == '=') ||
                            (c == '!' && source[pos + 1] == '=') ||
                            (c == '&' && source[pos + 1] == '&') ||
                            (c == '|' && source[pos + 1] == '|'))) {
                    pos += 2;
                } else if (c == '.' && pos + 1 < source.size() && source[pos + 1] == '.') {
                    pos += 2;
                } else {
                    ++pos;
                }
                tokens.push_back({source.substr(start, pos - start), start, pos, line});
            }
            tokens.push_back({"", source.size(), source.size(), line});
        }

        bool literal(Value& value) {
            if (atEnd() || is("\n")) return fail("expected value");
            const size_t start = tokens[index].begin;
            if (is("{") || is("[") || is("<")) {
                const std::string open = tokens[index++].text;
                const std::string close = open == "{" ? "}" : open == "[" ? "]" : ">";
                int depth = 1;
                while (!atEnd() && depth > 0) {
                    if (tokens[index].text == open) ++depth;
                    if (tokens[index].text == close) --depth;
                    ++index;
                }
                if (depth != 0) return fail("unterminated value");
            } else {
                ++index;
                if (is("[")) {
                    ++index;
                    int depth = 1;
                    while (!atEnd() && depth > 0) {
                        if (is("[")) ++depth;
                        if (is("]")) --depth;
                        ++index;
                    }
                    if (depth != 0) return fail("unterminated array value");
                } else if (accept("..")) {
                    if (atEnd() || is("\n")) return fail("expected range endpoint");
                    ++index;
                }
            }
            const size_t end = tokens[index - 1].end;
            std::string parseError;
            auto document = ParseString("value: " + source.substr(start, end - start), &parseError);
            if (!document || document->entries.size() != 1)
                return fail("invalid value: " + parseError);
            value = std::move(document->entries[0].second);
            return true;
        }

        bool integer(int64_t& result) {
            Value value;
            if (!literal(value)) return false;
            if (!value.IsInt()) return fail("expected integer");
            result = value.AsInt();
            return true;
        }
        bool bound(std::optional<Value>& result, const std::string& type) {
            Value value;
            if (!literal(value)) return false;
            if (value.IsNull()) return true;
            if (type == "int" && !value.IsInt()) return fail("integer range bounds must be integers");
            if (!value.IsInt() && !value.IsFloat()) return fail("range bound must be numeric or none");
            if (value.IsFloat() && !std::isfinite(value.AsFloat()))
                return fail("range bound must be finite");
            result = std::move(value);
            return true;
        }
        bool objectFields(std::vector<Field>& fields) {
            if (!expect("{")) return false;
            std::set<std::string> names;
            skipSeparators();
            while (!atEnd() && !is("}") && error.empty()) {
                Field field;
                field.name = identifier();
                if (!names.insert(field.name).second) return fail("duplicate field '" + field.name + "'");
                if (!expect(":")) return false;
                field.type = parseType();
                if (!field.type) return false;
                if (accept("where")) {
                    const size_t start = tokens[index].begin;
                    field.condition = expression();
                    if (!field.condition) return false;
                    field.conditionText = source.substr(start, tokens[index - 1].end - start);
                }
                if (accept("=")) {
                    Value value;
                    if (!literal(value)) return false;
                    field.defaultValue = std::move(value);
                }
                fields.push_back(std::move(field));
                skipSeparators();
            }
            return expect("}");
        }
        std::shared_ptr<Type> parseType() {
            auto first = typeAtom();
            if (!first) return {};
            if (!accept("|")) return first;
            auto result = std::make_shared<Type>();
            result->kind = Type::Kind::Union;
            result->alternatives.push_back(std::move(first));
            do {
                auto alternative = typeAtom();
                if (!alternative) return {};
                result->alternatives.push_back(std::move(alternative));
            } while (accept("|"));
            return result;
        }

        std::shared_ptr<Expression> expression() { return logicalOr(); }
        std::shared_ptr<Expression> binary(Expression::Kind kind, std::shared_ptr<Expression> left,
                                           const std::string& op, std::shared_ptr<Expression> right) {
            if (!left || !right) return {};
            auto result = std::make_shared<Expression>();
            result->kind = kind;
            result->text = op;
            result->left = std::move(left);
            result->right = std::move(right);
            return result;
        }
        std::shared_ptr<Expression> logicalOr() {
            auto left = logicalAnd();
            while (accept("||")) left = binary(Expression::Kind::Or, std::move(left), "||", logicalAnd());
            return left;
        }
        std::shared_ptr<Expression> logicalAnd() {
            auto left = comparison();
            while (accept("&&")) left = binary(Expression::Kind::And, std::move(left), "&&", comparison());
            return left;
        }
        std::shared_ptr<Expression> comparison() {
            auto left = modulo();
            if (is("<") || is("<=") || is(">") || is(">=") || is("==") || is("!=")) {
                const std::string op = tokens[index++].text;
                left = binary(Expression::Kind::Compare, std::move(left), op, modulo());
            }
            return left;
        }
        std::shared_ptr<Expression> modulo() {
            auto left = unary();
            while (accept("%")) left = binary(Expression::Kind::Modulo, std::move(left), "%", unary());
            return left;
        }
        std::shared_ptr<Expression> unary() {
            if (accept("!")) {
                auto result = std::make_shared<Expression>();
                result->kind = Expression::Kind::Not;
                result->left = unary();
                return result->left ? result : nullptr;
            }
            if (accept("(")) {
                auto result = expression();
                if (!result || !expect(")")) return {};
                return result;
            }
            auto result = std::make_shared<Expression>();
            if (is("true") || is("false") || is("none") ||
                (!atEnd() && (tokens[index].text[0] == '"' || tokens[index].text[0] == '-' ||
                              std::isdigit(static_cast<unsigned char>(tokens[index].text[0]))))) {
                result->kind = Expression::Kind::Literal;
                if (!literal(result->literal)) return {};
                return result;
            }
            const std::string first = identifier();
            if (!error.empty()) return {};
            if (accept("(")) {
                if (first != "exists" && first != "coalesce" && first != "first" &&
                    first != "range_min" && first != "range_max") {
                    fail("unknown expression function '" + first + "'");
                    return {};
                }
                result->kind = Expression::Kind::Call;
                result->text = first;
                do {
                    auto argument = expression();
                    if (!argument) return {};
                    result->arguments.push_back(std::move(argument));
                } while (accept(","));
                if (!expect(")") || (first != "coalesce" && result->arguments.size() != 1)) {
                    if (error.empty()) fail("invalid function arguments");
                    return {};
                }
                return result;
            }
            result->kind = Expression::Kind::Path;
            result->text = first;
            while (accept(".")) {
                result->text += "." + identifier();
                if (!error.empty()) return {};
            }
            return result;
        }
        std::shared_ptr<Type> typeAtom() {
            auto type = std::make_shared<Type>();
            if (is("{")) {
                type->kind = Type::Kind::Object;
                if (!objectFields(type->fields)) return {};
                return type;
            }
            if (accept("[")) {
                type->kind = Type::Kind::Array;
                auto item = parseType();
                if (!item) return {};
                type->alternatives.push_back(std::move(item));
                if (accept(":")) {
                    if (!expect("(") || !integer(type->minimumSize) || !expect(",") ||
                        !integer(type->maximumSize) || !expect(")")) return {};
                    if (type->minimumSize < 0 || type->maximumSize < -1 ||
                        (type->maximumSize != -1 && type->maximumSize < type->minimumSize)) {
                        fail("invalid array bounds");
                        return {};
                    }
                }
                if (!expect("]")) return {};
                return type;
            }
            const std::string name = identifier();
            if (!error.empty()) return {};
            if (name == "range") {
                type->kind = Type::Kind::Range;
                if (!expect("<")) return {};
                type->name = identifier();
                if (type->name != "int" && type->name != "float") {
                    fail("range type must be int or float");
                    return {};
                }
                if (accept(":")) {
                    if (!expect("(") || !bound(type->minimum, type->name) || !expect(",") ||
                        !bound(type->maximum, type->name) || !expect(")")) return {};
                    if (type->minimum && type->maximum &&
                        (type->name == "int"
                            ? type->minimum->AsInt() > type->maximum->AsInt()
                            : (type->minimum->IsInt() ? static_cast<double>(type->minimum->AsInt()) : type->minimum->AsFloat()) >
                              (type->maximum->IsInt() ? static_cast<double>(type->maximum->AsInt()) : type->maximum->AsFloat()))) {
                        fail("range minimum exceeds maximum");
                        return {};
                    }
                }
                if (!expect(">")) return {};
            } else if (name == "map") {
                type->kind = Type::Kind::Map;
                if (!expect("<")) return {};
                type->name = identifier();
                if (type->name != "tag" && type->name != "str" && type->name != "string") {
                    fail("map key type must be tag or string");
                    return {};
                }
                if (!expect(",")) return {};
                auto item = parseType();
                if (!item || !expect(">")) return {};
                type->alternatives.push_back(std::move(item));
            } else {
                type->name = name;
                type->kind = name == "int" || name == "float" || name == "str" ||
                             name == "string" || name == "bool" || name == "tag" || name == "key"
                    ? Type::Kind::Primitive : Type::Kind::Named;
            }
            return type;
        }
    };

    Value copyValue(const Value& value) {
        if (value.IsObject()) {
            Object object;
            for (const auto& entry : value.AsObject().entries)
                object.entries.emplace_back(entry.first, entry.second
                    ? std::make_shared<Value>(copyValue(*entry.second)) : nullptr);
            Value result(std::move(object));
            result.sourceFile = value.sourceFile;
            result.sourceLine = value.sourceLine;
            return result;
        }
        if (value.IsArray()) {
            TypedArray array;
            array.elemType = value.AsArray().elemType;
            for (const auto& item : value.AsArray().elements)
                array.elements.push_back(item ? std::make_shared<Value>(copyValue(*item)) : nullptr);
            Value result(std::move(array));
            result.sourceFile = value.sourceFile;
            result.sourceLine = value.sourceLine;
            return result;
        }
        return value;
    }

    void setSource(Value& value, const Value& owner) {
        value.sourceFile = owner.sourceFile;
        value.sourceLine = owner.sourceLine;
        if (value.IsObject()) {
            for (auto& entry : value.AsObject().entries)
                if (entry.second) setSource(*entry.second, owner);
        } else if (value.IsArray()) {
            for (auto& item : value.AsArray().elements)
                if (item) setSource(*item, owner);
        }
    }

    bool primitiveMatches(const std::string& type, const Value& value) {
        if (type == "int") return value.IsInt();
        if (type == "float") return value.IsFloat();
        if (type == "str" || type == "string") return value.IsString();
        if (type == "bool") return value.IsBool();
        if (type == "tag") return value.IsTag();
        if (type == "key") return value.IsKeybind();
        return false;
    }

    bool scalarEquals(const Value& left, const Value& right) {
        if (left.IsInt() && right.IsInt()) return left.AsInt() == right.AsInt();
        if (left.IsFloat() && right.IsFloat()) return left.AsFloat() == right.AsFloat();
        if (left.IsString() && right.IsString()) return left.AsString() == right.AsString();
        if (left.IsBool() && right.IsBool()) return left.AsBool() == right.AsBool();
        if (left.IsTag() && right.IsTag()) return left.AsTag().name == right.AsTag().name;
        return false;
    }

    bool evaluate(const Expression& expression, const Value& value, const Object& object,
                  std::optional<Value>& result, std::string& error) {
        using Kind = Expression::Kind;
        if (expression.kind == Kind::Literal) {
            result = expression.literal;
            return true;
        }
        if (expression.kind == Kind::Path) {
            size_t pos = 0;
            size_t dot = expression.text.find('.');
            const std::string first = expression.text.substr(0, dot);
            const Value* current = first == "value" ? &value : object.Get(first);
            while (current && dot != std::string::npos) {
                pos = dot + 1;
                dot = expression.text.find('.', pos);
                if (!current->IsObject()) { current = nullptr; break; }
                current = current->AsObject().Get(expression.text.substr(pos, dot - pos));
            }
            if (current) result = *current;
            else result.reset();
            return true;
        }
        if (expression.kind == Kind::Call) {
            std::optional<Value> argument;
            if (expression.text == "coalesce") {
                for (const auto& item : expression.arguments) {
                    if (!evaluate(*item, value, object, argument, error)) return false;
                    if (argument && !argument->IsNull()) { result = std::move(argument); return true; }
                }
                result.reset();
                return true;
            }
            if (!evaluate(*expression.arguments[0], value, object, argument, error)) return false;
            if (expression.text == "exists") {
                result = Value(argument && !argument->IsNull());
                return true;
            }
            if (!argument || argument->IsNull()) { result.reset(); return true; }
            if (expression.text == "first") {
                if (argument->IsArray()) {
                    const auto& elements = argument->AsArray().elements;
                    if (elements.empty() || !elements.front()) result.reset();
                    else result = *elements.front();
                } else result = *argument;
                return true;
            }
            if (argument->IsIntRange()) {
                result = Value(expression.text == "range_min" ? argument->AsIntRange().lo
                                                               : argument->AsIntRange().hi);
                return true;
            }
            if (argument->IsFloatRange()) {
                result = Value(expression.text == "range_min" ? argument->AsFloatRange().lo
                                                               : argument->AsFloatRange().hi);
                return true;
            }
            if (argument->IsInt() || argument->IsFloat()) { result = *argument; return true; }
            error = expression.text + " requires a number or range";
            return false;
        }
        std::optional<Value> left;
        if (!evaluate(*expression.left, value, object, left, error)) return false;
        if (expression.kind == Kind::Not) {
            if (!left) { result.reset(); return true; }
            if (!left->IsBool()) { error = "operator ! requires a boolean"; return false; }
            result = Value(!left->AsBool());
            return true;
        }
        if (expression.kind == Kind::And || expression.kind == Kind::Or) {
            if (left && !left->IsBool()) { error = "logical operators require booleans"; return false; }
            if (left && ((expression.kind == Kind::And && !left->AsBool()) ||
                         (expression.kind == Kind::Or && left->AsBool()))) {
                result = *left;
                return true;
            }
        }
        std::optional<Value> right;
        if (!evaluate(*expression.right, value, object, right, error)) return false;
        if (expression.kind == Kind::And || expression.kind == Kind::Or) {
            if (right && !right->IsBool()) { error = "logical operators require booleans"; return false; }
            if (right && ((expression.kind == Kind::And && !right->AsBool()) ||
                          (expression.kind == Kind::Or && right->AsBool()))) result = *right;
            else if (!left || !right) result.reset();
            else result = Value(expression.kind == Kind::And);
            return true;
        }
        if (!left || !right) { result.reset(); return true; }
        if (expression.kind == Kind::Modulo) {
            if (!left->IsInt() || !right->IsInt() || right->AsInt() == 0 ||
                (left->AsInt() == (std::numeric_limits<int64_t>::min)() && right->AsInt() == -1)) {
                error = "operator % requires integers and a valid nonzero divisor";
                return false;
            }
            result = Value(left->AsInt() % right->AsInt());
            return true;
        }
        const std::string& op = expression.text;
        if (op == "==" || op == "!=") {
            bool equal = left->IsNull() && right->IsNull();
            if (left->IsInt() && right->IsInt()) equal = left->AsInt() == right->AsInt();
            else if ((left->IsInt() || left->IsFloat()) && (right->IsInt() || right->IsFloat())) {
                const long double a = left->IsInt() ? static_cast<long double>(left->AsInt()) : left->AsFloat();
                const long double b = right->IsInt() ? static_cast<long double>(right->AsInt()) : right->AsFloat();
                equal = a == b;
            } else if (left->IsTag() && right->IsString()) equal = left->AsTag().name == right->AsString();
            else if (left->IsString() && right->IsTag()) equal = left->AsString() == right->AsTag().name;
            else if (!left->IsNull() && !right->IsNull()) equal = scalarEquals(*left, *right);
            result = Value(op == "==" ? equal : !equal);
            return true;
        }
        if ((!left->IsInt() && !left->IsFloat()) || (!right->IsInt() && !right->IsFloat())) {
            error = "ordered comparisons require numbers";
            return false;
        }
        if (left->IsInt() && right->IsInt()) {
            const int64_t a = left->AsInt(), b = right->AsInt();
            if (op == "<") result = Value(a < b);
            else if (op == "<=") result = Value(a <= b);
            else if (op == ">") result = Value(a > b);
            else if (op == ">=") result = Value(a >= b);
            else { error = "unknown comparison operator"; return false; }
            return true;
        }
        const long double a = left->IsInt() ? static_cast<long double>(left->AsInt()) : left->AsFloat();
        const long double b = right->IsInt() ? static_cast<long double>(right->AsInt()) : right->AsFloat();
        if (op == "<") result = Value(a < b);
        else if (op == "<=") result = Value(a <= b);
        else if (op == ">") result = Value(a > b);
        else if (op == ">=") result = Value(a >= b);
        else { error = "unknown comparison operator"; return false; }
        return true;
    }

    std::optional<TypedArray::ElemType> arrayElementType(const std::string& type) {
        if (type == "int") return TypedArray::ElemType::Int;
        if (type == "float") return TypedArray::ElemType::Float;
        if (type == "str" || type == "string") return TypedArray::ElemType::String;
        if (type == "bool") return TypedArray::ElemType::Bool;
        if (type == "tag") return TypedArray::ElemType::Tag;
        return std::nullopt;
    }

    bool arrayTypeMatches(const Type& type, TypedArray::ElemType actual, const Schema& schema) {
        if (type.kind == Type::Kind::Union)
            return std::any_of(type.alternatives.begin(), type.alternatives.end(),
                [&](const auto& item) { return arrayTypeMatches(*item, actual, schema); });
        if (type.kind == Type::Kind::Named && schema.aliases.count(type.name))
            return arrayTypeMatches(*schema.aliases.at(type.name), actual, schema);
        if (type.kind == Type::Kind::Named)
            return actual == TypedArray::ElemType::Tag ||
                   arrayElementType(schema.enums.at(type.name).type) == actual;
        if (type.kind == Type::Kind::Primitive)
            return arrayElementType(type.name) == actual;
        return false;
    }

    bool validType(const Type& type, const Schema& schema, std::set<std::string>& active,
                   std::string& error) {
        if (type.kind == Type::Kind::Named && !schema.enums.count(type.name)) {
            const auto alias = schema.aliases.find(type.name);
            if (alias == schema.aliases.end()) {
                error = "unknown schema type '" + type.name + "'";
                return false;
            }
            if (!active.insert(type.name).second) {
                error = "recursive schema type '" + type.name + "'";
                return false;
            }
            const bool valid = validType(*alias->second, schema, active, error);
            active.erase(type.name);
            return valid;
        }
        for (const auto& child : type.alternatives)
            if (!validType(*child, schema, active, error)) return false;
        for (const auto& field : type.fields)
            if (!validType(*field.type, schema, active, error)) return false;
        return true;
    }

    std::string typeDescription(const Type& type) {
        if (type.kind == Type::Kind::Primitive || type.kind == Type::Kind::Named) return type.name;
        if (type.kind == Type::Kind::Object) return "object";
        if (type.kind == Type::Kind::Array) return "array of " + typeDescription(*type.alternatives[0]);
        if (type.kind == Type::Kind::Map) return "map of " + typeDescription(*type.alternatives[0]);
        if (type.kind == Type::Kind::Range) return type.name + " range";
        std::string result;
        for (const auto& alternative : type.alternatives) {
            if (!result.empty()) result += " | ";
            result += typeDescription(*alternative);
        }
        return result;
    }

    bool validate(Value& value, const Type& type, const Schema& schema,
                  const std::string& path, std::string& error);

    void addLocation(std::string& error, const Value& value) {
        if (error.empty() || error.front() == '[' || value.sourceLine <= 0) return;
        const std::string file = value.sourceFile ? *value.sourceFile : "<data>";
        error = "[" + file + ":" + std::to_string(value.sourceLine) + "] " + error;
    }

    bool validateFields(Object& object, const std::vector<Field>& fields, const Schema& schema,
                        const std::string& path, const Value& owner, std::string& error) {
        if (schema.strict) {
            std::set<std::string> seen;
            for (const auto& entry : object.entries) {
                if (!seen.insert(entry.first).second) {
                    error = path + "." + entry.first + ": duplicate field";
                    addLocation(error, entry.second ? *entry.second : owner);
                    return false;
                }
                if (std::none_of(fields.begin(), fields.end(),
                                 [&](const Field& field) { return field.name == entry.first; })) {
                    error = path + "." + entry.first + ": unknown field";
                    addLocation(error, entry.second ? *entry.second : owner);
                    return false;
                }
            }
        }
        for (const auto& field : fields) {
            auto it = std::find_if(object.entries.begin(), object.entries.end(),
                [&](const auto& entry) { return entry.first == field.name; });
            const std::string fieldPath = path + "." + field.name;
            if (it == object.entries.end()) {
                if (!field.defaultValue) {
                    error = fieldPath + ": required field is missing";
                    addLocation(error, owner);
                    return false;
                }
                if (field.defaultValue->IsNull()) continue;
                auto defaultValue = std::make_shared<Value>(copyValue(*field.defaultValue));
                setSource(*defaultValue, owner);
                object.entries.emplace_back(field.name, std::move(defaultValue));
            }
        }
        for (const auto& field : fields) {
            auto it = std::find_if(object.entries.begin(), object.entries.end(),
                [&](const auto& entry) { return entry.first == field.name; });
            if (it == object.entries.end()) continue;
            const std::string fieldPath = path + "." + field.name;
            if (!it->second) {
                error = fieldPath + ": invalid missing value";
                addLocation(error, owner);
                return false;
            }
            if (!validate(*it->second, *field.type, schema, fieldPath, error)) {
                addLocation(error, it->second->sourceFile ? *it->second : owner);
                return false;
            }
            if (field.condition && !it->second->IsNull()) {
                std::optional<Value> result;
                std::string detail;
                if (!evaluate(*field.condition, *it->second, object, result, detail) ||
                    (result && (!result->IsBool() || !result->AsBool()))) {
                    error = fieldPath + ": where constraint failed (" + field.conditionText + ")";
                    if (!detail.empty()) error += ": " + detail;
                    addLocation(error, it->second->sourceFile ? *it->second : owner);
                    return false;
                }
            }
        }
        return true;
    }

    bool validate(Value& value, const Type& type, const Schema& schema,
                  const std::string& path, std::string& error) {
        if (value.IsNull()) return true;
        if (type.kind == Type::Kind::Union) {
            for (const auto& alternative : type.alternatives) {
                Value candidate = copyValue(value);
                std::string ignored;
                if (validate(candidate, *alternative, schema, path, ignored)) {
                    value = std::move(candidate);
                    return true;
                }
            }
        } else if (type.kind == Type::Kind::Primitive) {
            if (primitiveMatches(type.name, value)) return true;
        } else if (type.kind == Type::Kind::Named && schema.aliases.count(type.name)) {
            return validate(value, *schema.aliases.at(type.name), schema, path, error);
        } else if (type.kind == Type::Kind::Named) {
            const auto& enumeration = schema.enums.at(type.name);
            if (value.IsTag()) {
                const auto entry = enumeration.entries.find(value.AsTag().name);
                if (entry != enumeration.entries.end()) {
                    Value resolved = copyValue(entry->second);
                    resolved.sourceFile = value.sourceFile;
                    resolved.sourceLine = value.sourceLine;
                    value = std::move(resolved);
                    return true;
                }
            }
            for (const auto& entry : enumeration.entries)
                if (scalarEquals(value, entry.second)) return true;
        } else if (type.kind == Type::Kind::Object && value.IsObject()) {
            Object object = value.AsObject();
            if (!validateFields(object, type.fields, schema, path, value, error)) return false;
            const auto sourceFile = value.sourceFile;
            const int sourceLine = value.sourceLine;
            value = Value(std::move(object));
            value.sourceFile = sourceFile;
            value.sourceLine = sourceLine;
            return true;
        } else if (type.kind == Type::Kind::Map && value.IsObject()) {
            Object object = value.AsObject();
            for (auto& entry : object.entries) {
                if (!entry.second) {
                    error = path + "." + entry.first + ": invalid missing value";
                    return false;
                }
                if (!validate(*entry.second, *type.alternatives[0], schema,
                              path + "." + entry.first, error)) {
                    addLocation(error, *entry.second);
                    return false;
                }
            }
            const auto sourceFile = value.sourceFile;
            const int sourceLine = value.sourceLine;
            value = Value(std::move(object));
            value.sourceFile = sourceFile;
            value.sourceLine = sourceLine;
            return true;
        } else if (type.kind == Type::Kind::Array && value.IsArray()) {
            TypedArray array = value.AsArray();
            const auto size = static_cast<int64_t>(array.elements.size());
            if (!arrayTypeMatches(*type.alternatives[0], array.elemType, schema)) {
                error = path + ": incorrect typed-array element type";
                return false;
            }
            if (size < type.minimumSize || (type.maximumSize != -1 && size > type.maximumSize)) {
                error = path + ": array length outside allowed bounds";
                return false;
            }
            std::optional<TypedArray::ElemType> resolvedType;
            for (size_t i = 0; i < array.elements.size(); ++i) {
                const std::string itemPath = path + "[" + std::to_string(i) + "]";
                if (!array.elements[i]) {
                    error = itemPath + ": invalid missing value";
                    return false;
                }
                if (!validate(*array.elements[i], *type.alternatives[0], schema, itemPath, error)) {
                    addLocation(error, *array.elements[i]);
                    return false;
                }
                const Value& item = *array.elements[i];
                std::optional<TypedArray::ElemType> itemType;
                if (item.IsInt()) itemType = TypedArray::ElemType::Int;
                else if (item.IsFloat()) itemType = TypedArray::ElemType::Float;
                else if (item.IsString()) itemType = TypedArray::ElemType::String;
                else if (item.IsBool()) itemType = TypedArray::ElemType::Bool;
                else if (item.IsTag()) itemType = TypedArray::ElemType::Tag;
                if (itemType && resolvedType && itemType != resolvedType) {
                    error = itemPath + ": enum resolution produced mixed array element types";
                    addLocation(error, item);
                    return false;
                }
                if (itemType) resolvedType = itemType;
            }
            const Type* elementType = type.alternatives[0].get();
            while (elementType->kind == Type::Kind::Named && schema.aliases.count(elementType->name))
                elementType = schema.aliases.at(elementType->name).get();
            if (resolvedType) array.elemType = *resolvedType;
            else if (elementType->kind == Type::Kind::Named && schema.enums.count(elementType->name))
                array.elemType = *arrayElementType(schema.enums.at(elementType->name).type);
            const auto sourceFile = value.sourceFile;
            const int sourceLine = value.sourceLine;
            value = Value(std::move(array));
            value.sourceFile = sourceFile;
            value.sourceLine = sourceLine;
            return true;
        } else if (type.kind == Type::Kind::Range &&
                   ((type.name == "int" && value.IsIntRange()) ||
                    (type.name == "float" && value.IsFloatRange()))) {
            if (value.IsIntRange()) {
                const auto& range = value.AsIntRange();
                if (range.lo <= range.hi &&
                    (!type.minimum || range.lo >= type.minimum->AsInt()) &&
                    (!type.maximum || range.hi <= type.maximum->AsInt())) return true;
            } else {
                const auto& range = value.AsFloatRange();
                const auto number = [](const Value& bound) {
                    return bound.IsInt() ? static_cast<double>(bound.AsInt()) : bound.AsFloat();
                };
                if (std::isfinite(range.lo) && std::isfinite(range.hi) && range.lo <= range.hi &&
                    (!type.minimum || range.lo >= number(*type.minimum)) &&
                    (!type.maximum || range.hi <= number(*type.maximum))) return true;
            }
            error = path + ": range endpoints are outside the allowed bounds or reversed";
            return false;
        }
        error = path + ": expected " + typeDescription(type);
        return false;
    }

    bool validateDefaults(const Type& type, const Schema& schema, std::string& error) {
        for (const auto& child : type.alternatives)
            if (!validateDefaults(*child, schema, error)) return false;
        for (const auto& field : type.fields) {
            if (!validateDefaults(*field.type, schema, error)) return false;
            if (field.defaultValue && !field.defaultValue->IsNull()) {
                Value value = copyValue(*field.defaultValue);
                if (!validate(value, *field.type, schema, "default " + field.name, error))
                    return false;
            }
        }
        return true;
    }
}

bool ApplySchema(const std::string& source, const std::string& expectedTag,
                 Document& document, std::string& error) {
    Schema schema;
    SchemaParser parser(source);
    if (!parser.Parse(schema)) {
        error = parser.error;
        return false;
    }
    if (schema.tag != expectedTag) {
        error = "schema tag '" + schema.tag + "' does not match '" + expectedTag + "'";
        return false;
    }
    for (const auto& named : schema.enums) {
        const auto& enumeration = named.second;
        if (named.first == "int" || named.first == "float" || named.first == "str" ||
            named.first == "string" || named.first == "bool" || named.first == "tag" ||
            named.first == "key" || named.first == "range" || named.first == "map" ||
            named.first == "none" || named.first == "true" || named.first == "false") {
            error = "enum name '" + named.first + "' is reserved";
            return false;
        }
        if (enumeration.type != "int" && enumeration.type != "float" &&
            enumeration.type != "str" && enumeration.type != "string" &&
            enumeration.type != "bool" && enumeration.type != "tag") {
            error = "enum '" + named.first + "' has an unsupported underlying type";
            return false;
        }
        if (enumeration.entries.empty()) {
            error = "enum '" + named.first + "' has no entries";
            return false;
        }
        for (const auto& entry : enumeration.entries) {
            if (entry.first == "none" || entry.first == "true" || entry.first == "false" ||
                !primitiveMatches(enumeration.type, entry.second)) {
                error = "invalid entry '" + entry.first + "' in enum '" + named.first + "'";
                return false;
            }
        }
    }
    for (const auto& alias : schema.aliases) {
        if (schema.enums.count(alias.first) || alias.first == "int" || alias.first == "float" ||
            alias.first == "str" || alias.first == "string" || alias.first == "bool" ||
            alias.first == "tag" || alias.first == "key" || alias.first == "range" ||
            alias.first == "map" || alias.first == "none" || alias.first == "true" ||
            alias.first == "false") {
            error = "type name '" + alias.first + "' is reserved or duplicated";
            return false;
        }
    }
    for (const auto& alias : schema.aliases) {
        std::set<std::string> active{alias.first};
        if (!validType(*alias.second, schema, active, error)) return false;
    }
    for (const auto& alias : schema.aliases)
        if (!validateDefaults(*alias.second, schema, error)) return false;
    for (const auto& rule : schema.rules) {
        std::set<std::string> active;
        if (!validType(*rule.type, schema, active, error)) return false;
        if (!validateDefaults(*rule.type, schema, error)) return false;
        if (rule.defaultValue && !rule.defaultValue->IsNull()) {
            Value value = copyValue(*rule.defaultValue);
            if (!validate(value, *rule.type, schema, "default " + rule.name, error)) return false;
        }
    }
    std::set<int64_t> migrationStarts;
    for (const auto& migration : schema.migrations) {
        if (!schema.version || migration.to > *schema.version ||
            !migrationStarts.insert(migration.from).second) {
            error = "invalid or ambiguous migration guidance";
            return false;
        }
    }
    if (schema.version) {
        int64_t dataVersion = 1;
        bool seenVersion = false;
        const Value* versionValue = nullptr;
        for (const auto& entry : document.entries) {
            if (entry.first != "schema_version") continue;
            if (seenVersion || !entry.second.IsInt() || entry.second.AsInt() < 1) {
                error = "schema_version: expected one positive integer";
                addLocation(error, entry.second);
                return false;
            }
            seenVersion = true;
            versionValue = &entry.second;
            dataVersion = entry.second.AsInt();
        }
        if (dataVersion != *schema.version) {
            error = "data schema version " + std::to_string(dataVersion) +
                    " does not match required version " + std::to_string(*schema.version);
            while (dataVersion < *schema.version) {
                const auto migration = std::find_if(schema.migrations.begin(), schema.migrations.end(),
                    [&](const Schema::Migration& step) { return step.from == dataVersion; });
                if (migration == schema.migrations.end()) {
                    error += "; no migration guidance for version " + std::to_string(dataVersion);
                    break;
                }
                error += "; " + std::to_string(migration->from) + " -> " +
                         std::to_string(migration->to) + ": " + migration->guidance;
                dataVersion = migration->to;
            }
            if (versionValue) addLocation(error, *versionValue);
            else if (!document.entries.empty()) addLocation(error, document.entries.front().second);
            return false;
        }
    }
    Document validated;
    for (const auto& entry : document.entries)
        validated.entries.emplace_back(entry.first, copyValue(entry.second));
    for (auto& entry : validated.entries) {
        if (entry.first == "schema_version" && schema.version) continue;
        const auto rule = std::find_if(schema.rules.begin(), schema.rules.end(),
            [&](const Field& field) { return field.name == entry.first; });
        if (rule == schema.rules.end()) {
            if (schema.strict) {
                error = entry.first + ": unknown entry";
                addLocation(error, entry.second);
                return false;
            }
            continue;
        }
        if (!validate(entry.second, *rule->type, schema, entry.first, error)) {
            addLocation(error, entry.second);
            return false;
        }
        if (rule->condition && !entry.second.IsNull()) {
            const Object empty;
            const Object& context = entry.second.IsObject() ? entry.second.AsObject() : empty;
            std::optional<Value> result;
            std::string detail;
            if (!evaluate(*rule->condition, entry.second, context, result, detail) ||
                (result && (!result->IsBool() || !result->AsBool()))) {
                error = entry.first + ": where constraint failed (" + rule->conditionText + ")";
                if (!detail.empty()) error += ": " + detail;
                addLocation(error, entry.second);
                return false;
            }
        }
    }
    document = std::move(validated);
    return true;
}
}
