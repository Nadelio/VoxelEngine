#include "DataFormat.hpp"
#include "DataSchema.hpp"

#include <cassert>
#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>

namespace DataFormat {
    const Value* Object::Get(const std::string& key) const {
        for (const auto& [k, v] : entries) {
            if (k == key) return v.get();
        }
        return nullptr;
    }

    const Value* Object::GetPresent(const std::string& key) const {
        const Value* value = Get(key);
        return value && !value->IsNull() ? value : nullptr;
    }

    const Value* Document::Get(const std::string& key) const {
        for (const auto& [k, v] : entries) {
            if (k == key) return &v;
        }
        return nullptr;
    }

    namespace {
        enum class TK {
            Ident,
            Integer,
            Float,
            String,
            DotDot,
            Colon,
            Comma,
            LBracket,
            RBracket,
            LBrace,
            RBrace,
            Newline,
            End,
            Error,
            Keybind
        };

        struct Token {
            TK          kind;
            std::string text;
            int         line = 1;
        };

        struct Lexer {
            const std::string& src;
            std::size_t        pos  = 0;
            int                line = 1;

            explicit Lexer(const std::string& s) : src(s) {}

            Token peek() {
                const std::size_t savedPos  = pos;
                const int         savedLine = line;
                Token t = next();
                pos  = savedPos;
                line = savedLine;
                return t;
            }

            Token next() {
                while (pos < src.size() &&
                    (src[pos] == ' ' || src[pos] == '\t' || src[pos] == '\r'))
                    ++pos;

                if (pos >= src.size()) return {TK::End, "", line};

                const char c = src[pos];

                if (c == '\n') { ++pos; ++line; return {TK::Newline, "\n", line}; }

                if (c == '#') {
                    while (pos < src.size() && src[pos] != '\n') ++pos;
                    return next();
                }

                if (c == ':') { ++pos; return {TK::Colon,    ":",  line}; }
                if (c == ',') { ++pos; return {TK::Comma,    ",",  line}; }
                if (c == '[') { ++pos; return {TK::LBracket, "[",  line}; }
                if (c == ']') { ++pos; return {TK::RBracket, "]",  line}; }
                if (c == '{') { ++pos; return {TK::LBrace,   "{",  line}; }
                if (c == '}') { ++pos; return {TK::RBrace,   "}",  line}; }

                if (c == '<') return scanKeybind();

                if (c == '.') {
                    if (pos + 1 < src.size() && src[pos + 1] == '.') {
                        pos += 2;
                        return {TK::DotDot, "..", line};
                    }
                    ++pos;
                    return {TK::Error, ".", line};
                }

                if (c == '"')  return scanString();

                if (std::isalpha(static_cast<unsigned char>(c)) || c == '_')
                    return scanIdent();

                const bool startsNumber =
                    std::isdigit(static_cast<unsigned char>(c)) ||
                    (c == '-' && pos + 1 < src.size() &&
                    std::isdigit(static_cast<unsigned char>(src[pos + 1])));
                if (startsNumber) return scanNumber();

                ++pos;
                return {TK::Error, std::string(1, c), line};
            }

        private:
            Token scanString() {
                const int startLine = line;
                ++pos;
                std::string result;
                while (pos < src.size() && src[pos] != '"') {
                    if (src[pos] == '\n') break;
                    if (src[pos] == '\\' && pos + 1 < src.size()) {
                        ++pos;
                        switch (src[pos]) {
                            case 'n':  result += '\n'; break;
                            case 't':  result += '\t'; break;
                            case '"':  result += '"';  break;
                            case '\\': result += '\\'; break;
                            default:   result += '\\'; result += src[pos]; break;
                        }
                    } else {
                        result += src[pos];
                    }
                    ++pos;
                }
                if (pos < src.size() && src[pos] == '"') ++pos;
                return {TK::String, std::move(result), startLine};
            }

            Token scanKeybind() {
                const int startLine = line;
                ++pos; // consume '<'
                std::string raw;
                while (pos < src.size() && src[pos] != '>' && src[pos] != '\n') {
                    if (src[pos] == '\\' && pos + 1 < src.size()) {
                        raw += '\\';
                        raw += src[pos + 1];
                        pos += 2;
                    } else {
                        raw += src[pos];
                        ++pos;
                    }
                }
                if (pos < src.size() && src[pos] == '>') ++pos; // consume '>'
                return {TK::Keybind, std::move(raw), startLine};
            }

            Token scanIdent() {
                const std::size_t start = pos;
                while (pos < src.size() &&
                    (std::isalnum(static_cast<unsigned char>(src[pos])) ||
                        src[pos] == '_'))
                    ++pos;
                return {TK::Ident, src.substr(start, pos - start), line};
            }

            Token scanNumber() {
                const std::size_t start   = pos;
                bool              isFloat = false;

                if (src[pos] == '-') ++pos;

                while (pos < src.size() &&
                    std::isdigit(static_cast<unsigned char>(src[pos])))
                    ++pos;

                if (pos < src.size() && src[pos] == '.') {
                    const bool nextIsDot   = (pos + 1 < src.size() && src[pos + 1] == '.');
                    const bool nextIsDigit =
                        (pos + 1 < src.size() &&
                        std::isdigit(static_cast<unsigned char>(src[pos + 1])));
                    if (!nextIsDot && nextIsDigit) {
                        isFloat = true;
                        ++pos;  // consume '.'
                        while (pos < src.size() &&
                            std::isdigit(static_cast<unsigned char>(src[pos])))
                            ++pos;
                    }
                }

                if (pos < src.size() && (src[pos] == 'e' || src[pos] == 'E')) {
                    isFloat = true;
                    ++pos;
                    if (pos < src.size() && (src[pos] == '+' || src[pos] == '-')) ++pos;
                    while (pos < src.size() &&
                        std::isdigit(static_cast<unsigned char>(src[pos])))
                        ++pos;
                }

                const std::string text = src.substr(start, pos - start);
                if (pos < src.size() && (src[pos] == 'f' || src[pos] == 'F')) {
                    isFloat = true;
                    ++pos;
                }

                return {isFloat ? TK::Float : TK::Integer, text, line};
            }
        };

        struct Parser {
            Lexer       lex;
            std::string error;
            Token       current;

            explicit Parser(const std::string& src) : lex(src), current(lex.next()) {}

            bool failed() const { return !error.empty(); }

            void advance() { current = lex.next(); }

            void skipNewlines() {
                while (current.kind == TK::Newline) advance();
            }

            bool expect(TK kind, const char* what) {
                if (current.kind != kind) {
                    error = "line " + std::to_string(current.line) +
                            ": expected " + what +
                            ", got '" + current.text + "'";
                    return false;
                }
                advance();
                return true;
            }

            bool parseNumericToken(int64_t& outInt, double& outFloat, bool& outIsFloat) {
                if (current.kind == TK::Integer) {
                    outIsFloat = false;
                    try { outInt = std::stoll(current.text); }
                    catch (...) {
                        error = "line " + std::to_string(current.line) +
                                ": integer out of range '" + current.text + "'";
                        return false;
                    }
                    advance();
                    return true;
                }
                if (current.kind == TK::Float) {
                    outIsFloat = true;
                    try { outFloat = std::stod(current.text); }
                    catch (...) {
                        error = "line " + std::to_string(current.line) +
                                ": float out of range '" + current.text + "'";
                        return false;
                    }
                    advance();
                    return true;
                }
                error = "line " + std::to_string(current.line) +
                        ": expected a number, got '" + current.text + "'";
                return false;
            }

            Value parseValue() {
                const int line = current.line;
                Value value = parseValueImpl();
                value.sourceLine = line;
                return value;
            }

            Value parseValueImpl() {
                if (failed()) return Value{};

                if (current.kind == TK::Keybind) {
                    return parseKeybind();
                }

                if (current.kind == TK::Integer || current.kind == TK::Float) {
                    int64_t loInt = 0;
                    double loFloat = 0.0;
                    bool   loFlt = false;
                    if (!parseNumericToken(loInt, loFloat, loFlt)) return Value{};

                    if (current.kind == TK::DotDot) {
                        advance();  // consume '..'
                        int64_t hiInt = 0;
                        double hiFloat = 0.0;
                        bool   hiFlt = false;
                        if (!parseNumericToken(hiInt, hiFloat, hiFlt)) return Value{};

                        if (loFlt || hiFlt)
                            return Value(FloatRange{loFlt ? loFloat : static_cast<double>(loInt),
                                                    hiFlt ? hiFloat : static_cast<double>(hiInt)});
                        else
                            return Value(IntRange{loInt, hiInt});
                    }

                    if (loFlt) return Value(loFloat);
                    return Value(loInt);
                }

                if (current.kind == TK::String) {
                    std::string s = current.text;
                    advance();
                    return Value(std::move(s));
                }

                if (current.kind == TK::Ident) {
                    std::string name = current.text;
                    advance();

                    if (name == "true")  return Value(true);
                    if (name == "false") return Value(false);
                    if (name == "none") return Value{};

                    if (current.kind == TK::LBracket) {
                        TypedArray::ElemType elemType;
                        if      (name == "int")    elemType = TypedArray::ElemType::Int;
                        else if (name == "float")  elemType = TypedArray::ElemType::Float;
                        else if (name == "string" || name == "str") elemType = TypedArray::ElemType::String;
                        else if (name == "bool")   elemType = TypedArray::ElemType::Bool;
                        else if (name == "tag")    elemType = TypedArray::ElemType::Tag;
                        else {
                            error = "line " + std::to_string(current.line) +
                                    ": unknown typed-array element type '" + name + "'";
                            return Value{};
                        }

                        advance();
                        TypedArray arr;
                        arr.elemType = elemType;

                        while (current.kind != TK::RBracket &&
                            current.kind != TK::End &&
                            !failed()) {
                            Value elem = parseValue();
                            if (failed()) return Value{};
                            arr.elements.push_back(
                                std::make_shared<Value>(std::move(elem)));

                            if (current.kind == TK::Comma) {
                                advance();
                                if (current.kind == TK::RBracket) break;
                            } else {
                                break;
                            }
                        }
                        if (!expect(TK::RBracket, "]")) return Value{};
                        return Value(std::move(arr));
                    }

                    return Value(Tag{std::move(name)});
                }

                if (current.kind == TK::LBrace) {
                    advance();
                    Object obj;
                    skipNewlines();

                    while (current.kind != TK::RBrace &&
                        current.kind != TK::End &&
                        !failed()) {
                        if (current.kind != TK::Ident) {
                            error = "line " + std::to_string(current.line) +
                                    ": expected identifier as object key, got '" +
                                    current.text + "'";
                            return Value{};
                        }
                        std::string key = current.text;
                        advance();
                        if (!expect(TK::Colon, ":")) return Value{};

                        Value val = parseValue();
                        if (failed()) return Value{};

                        obj.entries.push_back(
                            {std::move(key), std::make_shared<Value>(std::move(val))});

                        skipNewlines();
                        if (current.kind == TK::Comma) {
                            advance();
                            skipNewlines();
                            if (current.kind == TK::RBrace) break;
                        }
                    }
                    if (!expect(TK::RBrace, "}")) return Value{};
                    return Value(std::move(obj));
                }

                error = "line " + std::to_string(current.line) +
                        ": unexpected token '" + current.text + "' in value position";
                return Value{};
            }

            Value parseKeybind() {
                const std::string raw = current.text;
                advance();
                Keybind kb;
                std::string tok;
                for (std::size_t i = 0; i < raw.size(); ) {
                    if (raw[i] == '\\' && i + 1 < raw.size()) {
                        tok += raw[i + 1];
                        i += 2;
                    } else if (raw[i] == '+') {
                        if (!tok.empty()) { kb.keys.push_back(tok); tok.clear(); }
                        ++i;
                    } else if (raw[i] == ',') {
                        if (!tok.empty()) { kb.keys.push_back(tok); tok.clear(); }
                        kb.isSequence = true;
                        ++i;
                    } else {
                        tok += raw[i];
                        ++i;
                    }
                }
                if (!tok.empty()) kb.keys.push_back(tok);
                return Value(std::move(kb));
            }

            std::optional<Document> parseDocument() {
                Document doc;
                skipNewlines();

                while (current.kind != TK::End && !failed()) {
                    if (current.kind != TK::Ident) {
                        error = "line " + std::to_string(current.line) +
                                ": expected 'identifier :' entry, got '" +
                                current.text + "'";
                        return std::nullopt;
                    }

                    std::string key = current.text;
                    advance();
                    if (!expect(TK::Colon, ":")) return std::nullopt;

                    Value val = parseValue();
                    if (failed()) return std::nullopt;

                    doc.entries.push_back({std::move(key), std::move(val)});

                    while (current.kind == TK::Newline) advance();
                }

                if (failed()) return std::nullopt;
                return doc;
            }
        };
    }

    std::optional<Document> ParseString(const std::string& source, std::string* errorMsg) {
        Parser p(source);
        auto doc = p.parseDocument();
        if (!doc && errorMsg) *errorMsg = p.error;
        return doc;
    }

    namespace {
        void SetSource(Value& value, const std::shared_ptr<const std::string>& file) {
            value.sourceFile = file;
            if (value.IsObject()) {
                for (auto& entry : std::get<Object>(value.data).entries)
                    if (entry.second) SetSource(*entry.second, file);
            } else if (value.IsArray()) {
                for (auto& entry : std::get<TypedArray>(value.data).elements)
                    if (entry) SetSource(*entry, file);
            }
        }

        bool SchemaTagForFile(const std::filesystem::path& path, std::string& source,
                              std::string& tag, std::string& error) {
            size_t pos = 0;
            while (pos < source.size()) {
                const size_t lineEnd = source.find('\n', pos);
                const size_t end = lineEnd == std::string::npos ? source.size() : lineEnd;
                const size_t first = source.find_first_not_of(" \t\r", pos);
                if (first == std::string::npos || first >= end || source[first] == '#') {
                    pos = lineEnd == std::string::npos ? source.size() : lineEnd + 1;
                    continue;
                }
                if (source[first] == '$') {
                    size_t last = first + 1;
                    if (last == end || !(std::isalpha(static_cast<unsigned char>(source[last])) ||
                                         source[last] == '_')) {
                        error = "invalid schema directive";
                        return false;
                    }
                    while (last < end && (std::isalnum(static_cast<unsigned char>(source[last])) ||
                                          source[last] == '_')) ++last;
                    tag = source.substr(first + 1, last - first - 1);
                    const size_t trailing = source.find_first_not_of(" \t\r", last);
                    if (trailing != std::string::npos && trailing < end && source[trailing] != '#') {
                        error = "unexpected text after schema directive";
                        return false;
                    }
                    source.replace(pos, end - pos, end - pos, ' ');
                }
                break;
            }
            if (tag.empty()) {
                const std::string stem = path.stem().string();
                const size_t dot = stem.rfind('.');
                if (dot != std::string::npos && dot + 1 < stem.size()) {
                    tag = stem.substr(dot + 1);
                    if (!(std::isalpha(static_cast<unsigned char>(tag[0])) || tag[0] == '_') ||
                        !std::all_of(tag.begin() + 1, tag.end(), [](unsigned char c) {
                            return std::isalnum(c) || c == '_';
                        })) {
                        error = "invalid schema tag in filename";
                        return false;
                    }
                }
            }
            return true;
        }

        bool ApplyFileSchema(const std::filesystem::path& path, const std::string& tag,
                             Document& document, std::string& error) {
            if (tag.empty()) return true;
            std::filesystem::path dir = std::filesystem::absolute(path).parent_path();
            for (;;) {
                const auto schemaPath = dir / (tag + ".schema.data");
                std::error_code ec;
                const bool exists = std::filesystem::exists(schemaPath, ec);
                if (ec) {
                    error = "cannot inspect schema '" + schemaPath.string() + "': " + ec.message();
                    return false;
                }
                if (exists) {
                    std::ifstream file(schemaPath);
                    if (!file) {
                        error = "cannot open schema '" + schemaPath.string() + "'";
                        return false;
                    }
                    std::ostringstream content;
                    content << file.rdbuf();
                    if (!ApplySchema(content.str(), tag, document, error)) {
                        error = "schema '" + schemaPath.string() + "': " + error;
                        return false;
                    }
                    return true;
                }
                const auto parent = dir.parent_path();
                if (parent == dir || parent.empty()) break;
                dir = parent;
            }
            error = "cannot find schema '" + tag + ".schema.data' for '" + path.string() + "'";
            return false;
        }
    }

    std::optional<Document> ParseFile(const std::string& path, std::string* errorMsg) {
        std::ifstream f(path);
        if (!f.is_open()) {
            if (errorMsg) *errorMsg = "cannot open file: " + path;
            return std::nullopt;
        }
        std::ostringstream ss;
        ss << f.rdbuf();
        std::string source = ss.str(), tag, error;
        if (!SchemaTagForFile(path, source, tag, error)) {
            if (errorMsg) *errorMsg = error;
            return std::nullopt;
        }
        auto document = ParseString(source, &error);
        if (!document) {
            if (errorMsg) *errorMsg = path + ": " + error;
            return std::nullopt;
        }
        const auto file = std::make_shared<const std::string>(path);
        for (auto& entry : document->entries) SetSource(entry.second, file);
        if (!ApplyFileSchema(path, tag, *document, error)) {
            if (errorMsg) *errorMsg = error;
            return std::nullopt;
        }
        return document;
    }

    namespace {
        using Entry = std::pair<std::string, std::shared_ptr<Value>>;

        bool SameScalar(const Value& a, const Value& b) {
            if (a.IsInt() && b.IsInt()) return a.AsInt() == b.AsInt();
            if (a.IsString() && b.IsString()) return a.AsString() == b.AsString();
            if (a.IsTag() && b.IsTag()) return a.AsTag().name == b.AsTag().name;
            return false;
        }

        bool SameInteractionTarget(const Value& a, const Value& b) {
            if (SameScalar(a, b)) return true;
            if (a.IsInt() && b.IsString()) return std::to_string(a.AsInt()) == b.AsString();
            if (a.IsString() && b.IsInt()) return a.AsString() == std::to_string(b.AsInt());
            return false;
        }

        const Value* InteractionTarget(const Object& object, std::string& kind) {
            const Value* target = nullptr;
            for (const char* name : {"fluid", "block", "group"}) {
                if (const Value* candidate = object.Get(name)) {
                    if (target) return nullptr;
                    target = candidate;
                    kind = name;
                }
            }
            return target;
        }

        Object MergeObject(const Object& base, const Object& overlay, bool fluidRoot) {
            Object result = base;
            std::set<std::string> replaced;
            for (const auto& overlayEntry : overlay.entries) {
                const std::string& key = overlayEntry.first;
                const std::shared_ptr<Value>& value = overlayEntry.second;
                if (fluidRoot && key == "entry" && value && value->IsObject()) {
                    std::string targetKind;
                    const Value* target = InteractionTarget(value->AsObject(), targetKind);
                    auto match = result.entries.end();
                    if (target) {
                        match = std::find_if(result.entries.begin(), result.entries.end(),
                            [&](const Entry& entry) {
                                if (entry.first != key || !entry.second || !entry.second->IsObject())
                                    return false;
                                std::string existingKind;
                                const Value* existing = InteractionTarget(entry.second->AsObject(), existingKind);
                                return existing && existingKind == targetKind && SameInteractionTarget(*existing, *target);
                            });
                    }
                    if (match == result.entries.end()) {
                        result.entries.push_back({key, value});
                    } else {
                        auto merged = std::make_shared<Value>(
                            MergeObject(match->second->AsObject(), value->AsObject(), false));
                        merged->sourceFile = value->sourceFile;
                        merged->sourceLine = value->sourceLine;
                        match->second = std::move(merged);
                        result.entries.erase(std::remove_if(std::next(match), result.entries.end(),
                            [&](const Entry& entry) {
                                if (entry.first != key || !entry.second || !entry.second->IsObject())
                                    return false;
                                std::string existingKind;
                                const Value* existing = InteractionTarget(entry.second->AsObject(), existingKind);
                                return existing && existingKind == targetKind &&
                                       SameInteractionTarget(*existing, *target);
                            }), result.entries.end());
                    }
                    continue;
                }
                auto it = std::find_if(result.entries.begin(), result.entries.end(),
                    [&](const Entry& entry) { return entry.first == key; });
                if (it == result.entries.end()) {
                    result.entries.push_back({key, value});
                } else if (replaced.insert(key).second) {
                    if (it->second && value && it->second->IsObject() && value->IsObject()) {
                        auto merged = std::make_shared<Value>(
                            MergeObject(it->second->AsObject(), value->AsObject(), false));
                        merged->sourceFile = value->sourceFile;
                        merged->sourceLine = value->sourceLine;
                        it->second = std::move(merged);
                    } else {
                        it->second = value;
                    }
                    const auto first = it;
                    result.entries.erase(std::remove_if(std::next(first), result.entries.end(),
                        [&](const Entry& entry) { return entry.first == key; }), result.entries.end());
                } else {
                    result.entries.push_back({key, value});
                }
            }
            return result;
        }

        void SetField(Object& object, const std::string& key, const std::shared_ptr<Value>& value) {
            for (auto& entry : object.entries) {
                if (entry.first == key) {
                    entry.second = value;
                    return;
                }
            }
            object.entries.push_back({key, value});
        }

        void NormalizeFaces(Object& object, const char* field, bool nestedFirst) {
            const Value* texture = object.Get(field);
            if (texture && !texture->IsObject()) return;
            Object fields = texture ? texture->AsObject() : Object{};
            bool moved = false;
            for (const char* face : {"front", "back", "left", "right", "top", "bottom"}) {
                auto it = std::find_if(object.entries.begin(), object.entries.end(),
                    [&](const Entry& entry) { return entry.first == face; });
                if (it == object.entries.end()) continue;
                if (!nestedFirst || !fields.Get(face)) SetField(fields, face, it->second);
                object.entries.erase(it);
                moved = true;
            }
            if (moved) SetField(object, field, std::make_shared<Value>(std::move(fields)));
        }

        void ResolveLegacyModel(Object& object, const std::filesystem::path& dataPath) {
            const Value* model = object.Get("custom_model");
            if (!model || !model->IsString() || model->AsString().empty()) return;
            std::filesystem::path path(model->AsString());
            if (path.is_relative()) {
                if (!std::filesystem::exists(path)) path = dataPath.parent_path() / path;
                path = std::filesystem::absolute(path).lexically_normal();
                SetField(object, "custom_model", std::make_shared<Value>(path.string()));
            }
        }

        void NormalizeBlockModel(Object& object, const std::filesystem::path& dataPath) {
            const Value* model = object.Get("model");
            const Value* custom = object.Get("custom_model");
            if (model && model->IsObject()) return;
            ResolveLegacyModel(object, dataPath);
            custom = object.Get("custom_model");
            Object fields;
            if (model) {
                auto it = std::find_if(object.entries.begin(), object.entries.end(),
                    [](const Entry& entry) { return entry.first == "model"; });
                SetField(fields, "type", it->second);
            }
            if (custom) {
                auto it = std::find_if(object.entries.begin(), object.entries.end(),
                    [](const Entry& entry) { return entry.first == "custom_model"; });
                SetField(fields, "custom_model", it->second);
                object.entries.erase(it);
            }
            if (!fields.entries.empty())
                SetField(object, "model", std::make_shared<Value>(std::move(fields)));
        }

        void RemoveInheritedModelPath(Object& current, const Object& incoming) {
            const Value* incomingModel = incoming.Get("model");
            if (!incomingModel) return;
            const Value* type = incomingModel;
            const Value* custom = incoming.Get("custom_model");
            if (incomingModel->IsObject()) {
                type = incomingModel->AsObject().Get("type");
                custom = incomingModel->AsObject().Get("custom_model");
            }
            if (!type || custom) return;
            if (type->IsArray()) {
                const auto& array = type->AsArray();
                if (array.elemType != TypedArray::ElemType::Tag || array.elements.size() != 1 ||
                    !array.elements[0]) return;
                type = array.elements[0].get();
            }
            if (!type->IsTag()) return;
            const std::string& tag = type->AsTag().name;
            if (tag != "cube" && tag != "x" && tag != "cross" && tag != "x_plane" &&
                tag != "hash" && tag != "hash_plane" && tag != "#" && tag != "billboard") return;
            current.entries.erase(std::remove_if(current.entries.begin(), current.entries.end(),
                [](const Entry& entry) { return entry.first == "custom_model"; }), current.entries.end());
            if (const Value* model = current.Get("model"); model && model->IsObject()) {
                Object fields = model->AsObject();
                fields.entries.erase(std::remove_if(fields.entries.begin(), fields.entries.end(),
                    [](const Entry& entry) { return entry.first == "custom_model"; }), fields.entries.end());
                SetField(current, "model", std::make_shared<Value>(std::move(fields)));
            }
        }
    }

    std::optional<Document> ParseRegistryFile(const std::string& path,
                                              const std::string& definition,
                                              std::string* errorMsg) {
        auto document = ParseFile(path, errorMsg);
        if (!document) return std::nullopt;
        const std::filesystem::path basePath = std::filesystem::absolute(path);
        const std::filesystem::path folder = basePath.parent_path() / basePath.stem();
        std::error_code ec;
        const bool exists = std::filesystem::exists(folder, ec);
        if (ec) {
            if (errorMsg) *errorMsg = "cannot inspect registry directory '" + folder.string() + "': " + ec.message();
            return std::nullopt;
        }
        if (!exists) return document;
        if (!std::filesystem::is_directory(folder, ec) || ec) {
            if (errorMsg) *errorMsg = "registry path is not a directory: " + folder.string();
            return std::nullopt;
        }

        std::vector<std::filesystem::path> paths;
        std::filesystem::recursive_directory_iterator it(folder, ec), end;
        while (!ec && it != end) {
            if (it->is_regular_file(ec) && it->path().extension() == ".data")
                paths.push_back(it->path());
            if (!ec) it.increment(ec);
        }
        if (ec) {
            if (errorMsg) *errorMsg = "cannot read registry directory '" + folder.string() + "': " + ec.message();
            return std::nullopt;
        }
        std::sort(paths.begin(), paths.end());
        for (const auto& overridePath : paths) {
            std::string error;
            auto overlay = ParseFile(overridePath.string(), &error);
            if (!overlay) {
                if (errorMsg) *errorMsg = "cannot parse '" + overridePath.string() + "': " + error;
                return std::nullopt;
            }
            for (const auto& overlayEntry : overlay->entries) {
                const std::string& key = overlayEntry.first;
                const Value& value = overlayEntry.second;
                if ((key != definition && (key != "group" || definition == "biome")) || !value.IsObject()) {
                    if (errorMsg) *errorMsg = "unexpected registry entry '" + key + "' in '" + overridePath.string() + "'";
                    return std::nullopt;
                }
                const char* identityKey = key == "group" ? "name" : "id";
                const Value* identity = value.AsObject().Get(identityKey);
                if (!identity || (key == "biome" || key == "group"
                    ? (!identity->IsString() || identity->AsString().empty())
                    : (!identity->IsInt() || identity->AsInt() < 0 ||
                       static_cast<uint64_t>(identity->AsInt()) > UINT32_MAX ||
                       (key == "block" && static_cast<uint64_t>(identity->AsInt()) == UINT32_MAX)))) {
                    if (errorMsg) *errorMsg = "missing or invalid " + std::string(identityKey) + " in '" + overridePath.string() + "'";
                    return std::nullopt;
                }
                if (key == "fluid") {
                    for (const auto& field : value.AsObject().entries) {
                        if (field.first != "entry") continue;
                        std::string targetKind;
                        const Value* target = field.second && field.second->IsObject()
                            ? InteractionTarget(field.second->AsObject(), targetKind) : nullptr;
                        const bool validNumber = target && target->IsInt() && target->AsInt() >= 0 &&
                            static_cast<uint64_t>(target->AsInt()) <= UINT32_MAX;
                        if (!target || (targetKind == "group" ? !target->IsTag() :
                            (!validNumber && !target->IsString()))) {
                            if (errorMsg) *errorMsg = "invalid fluid interaction target in '" + overridePath.string() + "'";
                            return std::nullopt;
                        }
                    }
                }
                auto match = std::find_if(document->entries.begin(), document->entries.end(),
                    [&](const auto& existing) {
                        if (existing.first != key || !existing.second.IsObject()) return false;
                        const Value* other = existing.second.AsObject().Get(identityKey);
                        return other && SameScalar(*identity, *other);
                    });
                Object incoming = value.AsObject();
                if (key == "block") ResolveLegacyModel(incoming, overridePath);
                if (match == document->entries.end()) {
                    if (key != "group") {
                        const Value* name = incoming.Get("name");
                        const Value* gravity = incoming.Get("gravity");
                        if (!name || !name->IsString() || name->AsString().empty() ||
                            (key == "block" && (!gravity || !gravity->IsBool()))) {
                            if (errorMsg) *errorMsg = "incomplete new " + key + " in '" + overridePath.string() + "'";
                            return std::nullopt;
                        }
                        if (key == "block" || key == "fluid") {
                            const Value* texture = incoming.Get(key == "block" ? "texture" : "texture_map");
                            for (const char* face : {"front", "back", "left", "right", "top", "bottom"}) {
                                const Value* tile = incoming.Get(face);
                                if (!tile && texture && texture->IsObject()) tile = texture->AsObject().Get(face);
                                if (!tile || !tile->IsArray() || tile->AsArray().elements.size() != 2 ||
                                    !tile->AsArray().elements[0] || !tile->AsArray().elements[1] ||
                                    !tile->AsArray().elements[0]->IsInt() || !tile->AsArray().elements[1]->IsInt()) {
                                    if (errorMsg) *errorMsg = "invalid or missing texture face in '" + overridePath.string() + "'";
                                    return std::nullopt;
                                }
                            }
                        }
                    }
                    Value added(std::move(incoming));
                    added.sourceFile = value.sourceFile;
                    added.sourceLine = value.sourceLine;
                    document->entries.emplace_back(key, std::move(added));
                    continue;
                }
                Object current = match->second.AsObject();
                if (key == "block") {
                    RemoveInheritedModelPath(current, incoming);
                    if (current.Get("texture") || incoming.Get("texture")) {
                        NormalizeFaces(current, "texture", true);
                        NormalizeFaces(incoming, "texture", true);
                    }
                    const Value* currentModel = current.Get("model");
                    const Value* incomingModel = incoming.Get("model");
                    if ((currentModel && currentModel->IsObject()) ||
                        (incomingModel && incomingModel->IsObject())) {
                        NormalizeBlockModel(current, basePath);
                        NormalizeBlockModel(incoming, overridePath);
                    }
                } else if (key == "fluid" &&
                           (current.Get("texture_map") || incoming.Get("texture_map"))) {
                    NormalizeFaces(current, "texture_map", false);
                    NormalizeFaces(incoming, "texture_map", false);
                }
                Value merged(MergeObject(current, incoming, key == "fluid"));
                merged.sourceFile = value.sourceFile;
                merged.sourceLine = value.sourceLine;
                match->second = std::move(merged);
            }
        }
        std::ifstream baseFile(path);
        if (!baseFile) {
            if (errorMsg) *errorMsg = "cannot reopen registry file: " + path;
            return std::nullopt;
        }
        std::ostringstream baseContent;
        baseContent << baseFile.rdbuf();
        std::string source = baseContent.str(), tag, error;
        if (!SchemaTagForFile(path, source, tag, error) ||
            !ApplyFileSchema(path, tag, *document, error)) {
            if (errorMsg) *errorMsg = error;
            return std::nullopt;
        }
        return document;
    }
}