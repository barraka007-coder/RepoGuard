#pragma once
#include "limits.hpp"
#include "github.hpp"
#include <charconv>
#include <variant>

namespace rg::api {
struct Json {
    struct Number { std::string digits; };
    using Object = std::map<std::string, Json, std::less<>>;
    using Array = std::vector<Json>;
    std::variant<std::monostate, bool, Number, std::string, Object, Array> value;
    const Json& field(std::string_view name) const {
        const auto* object = std::get_if<Object>(&value);
        const auto found = object ? object->find(name) : Object::const_iterator{};
        if (!object || found == object->end()) throw RemoteFailure{RemoteError::invalid};
        return found->second;
    }
    const Array& array() const {
        const auto* result = std::get_if<Array>(&value);
        if (!result) throw RemoteFailure{RemoteError::invalid};
        return *result;
    }
    const std::string& str() const {
        const auto* result = std::get_if<std::string>(&value);
        if (!result) throw RemoteFailure{RemoteError::invalid};
        return *result;
    }
    bool boolean() const {
        const auto* result = std::get_if<bool>(&value);
        if (!result) throw RemoteFailure{RemoteError::invalid};
        return *result;
    }
    uint64_t number() const {
        const auto* result = std::get_if<Number>(&value);
        uint64_t answer{};
        if (!result) throw RemoteFailure{RemoteError::invalid};
        const auto end = result->digits.data() + result->digits.size();
        const auto conversion = std::from_chars(result->digits.data(), end, answer);
        if (conversion.ec != std::errc{} || conversion.ptr != end) throw RemoteFailure{RemoteError::invalid};
        return answer;
    }
};

class Parser {
    std::string_view data_;
    std::stop_token stop_;
    size_t nodes_ = 0;
    [[noreturn]] static void bad() { throw RemoteFailure{RemoteError::invalid}; }
    void whitespace() {
        const auto offset = data_.find_first_not_of(" \t\r\n");
        data_.remove_prefix(offset == data_.npos ? data_.size() : offset);
    }
    bool take(char ch) {
        whitespace();
        if (data_.empty() || data_.front() != ch) return false;
        data_.remove_prefix(1);
        return true;
    }
    char next() {
        if (data_.empty()) bad();
        const auto ch = data_.front();
        data_.remove_prefix(1);
        return ch;
    }
    wchar_t hex4() {
        unsigned value = 0;
        for (int i = 0; i < 4; ++i) {
            const char ch = next();
            const auto nibble = ch >= '0' && ch <= '9' ? ch - '0' :
                ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
            if (nibble < 0) bad();
            value = (value << 4) + static_cast<unsigned>(nibble);
        }
        return static_cast<wchar_t>(value);
    }
    std::string string() {
        if (!take('"')) bad();
        std::string out;
        while (true) {
            const char ch = next();
            if (ch == '"') return out;
            if (static_cast<unsigned char>(ch) < 32 || out.size() >= limits::text_bytes) bad();
            if (ch != '\\') { out += ch; continue; }
            const auto escape = next();
            constexpr std::string_view from = "\"\\/bfnrt", to = "\"\\/\b\f\n\r\t";
            const auto index = from.find(escape);
            if (index != from.npos) { out += to[index]; continue; }
            if (escape != 'u') bad();
            std::wstring units(1, hex4());
            if (units[0] >= 0xd800 && units[0] <= 0xdbff) {
                if (next() != '\\' || next() != 'u') bad();
                units += hex4();
            }
            try { out += utf8(units); }
            catch (const Failed&) { bad(); }
        }
    }
    void digits() {
        const auto offset = data_.find_first_not_of("0123456789");
        if (offset == 0 || data_.empty()) bad();
        data_.remove_prefix(offset == data_.npos ? data_.size() : offset);
    }
    Json value(unsigned depth) {
        if (++nodes_ > limits::api_json_nodes || depth > 48) bad();
        if (nodes_ % 512 == 0) checkpoint(stop_);
        whitespace();
        if (data_.empty()) bad();
        if (take('{')) {
            Json::Object object;
            if (take('}')) return Json{std::move(object)};
            do {
                auto name = string();
                if (!take(':')) bad();
                if (!object.emplace(std::move(name), value(depth + 1)).second) bad();
            } while (take(','));
            if (!take('}')) bad();
            return Json{std::move(object)};
        }
        if (take('[')) {
            Json::Array array;
            if (take(']')) return Json{std::move(array)};
            do { array.push_back(value(depth + 1)); } while (take(','));
            if (!take(']')) bad();
            return Json{std::move(array)};
        }
        if (data_.starts_with('"')) return Json{string()};
        if (data_.starts_with("true")) { data_.remove_prefix(4); return Json{true}; }
        if (data_.starts_with("false")) { data_.remove_prefix(5); return Json{false}; }
        if (data_.starts_with("null")) { data_.remove_prefix(4); return Json{}; }
        const auto start = data_;
        if (data_.starts_with('-')) data_.remove_prefix(1);
        if (data_.starts_with('0')) data_.remove_prefix(1); else digits();
        if (data_.starts_with('.')) { data_.remove_prefix(1); digits(); }
        if (data_.starts_with('e') || data_.starts_with('E')) {
            data_.remove_prefix(1);
            if (data_.starts_with('+') || data_.starts_with('-')) data_.remove_prefix(1);
            digits();
        }
        const auto length = start.size() - data_.size();
        if (length > 128) bad();
        return Json{Json::Number{std::string(start.substr(0, length))}};
    }
public:
    Json parse(std::string_view bytes, std::stop_token stop) {
        try {
            // Validate UTF-8 once before parsing unescaped JSON strings.
            wide(bytes);
        } catch (const Failed&) { bad(); }
        stop_ = stop;
        data_ = bytes;
        nodes_ = 0;
        auto parsed = value(0);
        whitespace();
        if (!data_.empty()) bad();
        return parsed;
    }
};
}
