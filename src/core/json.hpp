// A small, strict JSON reader for the documents the multiplayer layer receives (KCD:MP's own
// http_status reply, the companion's replies) and for the trainer's own settings files. Pure (no I/O), bounded (size and depth
// limits), and never throws - malformed input yields false plus a reason.
#pragma once
#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace kt::net {

constexpr std::size_t kMaxJsonBytes = 64 * 1024;
constexpr int kMaxJsonDepth = 32;

struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string text;
    std::vector<JsonValue> items;
    std::map<std::string, JsonValue> members;

    bool is_null() const { return type == Type::Null; }
    bool is_bool() const { return type == Type::Bool; }
    bool is_number() const { return type == Type::Number; }
    bool is_string() const { return type == Type::String; }
    bool is_array() const { return type == Type::Array; }
    bool is_object() const { return type == Type::Object; }

    // Wrong-type access is safe: a neutral value, never UB.
    bool as_bool() const { return is_bool() && boolean; }
    double as_number() const { return is_number() ? number : 0.0; }
    std::string as_string() const { return is_string() ? text : std::string(); }
    // nullptr when this is not an object or the key is absent.
    const JsonValue* get(const std::string& key) const;
};

bool parse_json(std::string_view input, JsonValue& out, std::string& error, std::size_t max_bytes = kMaxJsonBytes);
std::string json_quote(std::string_view text);  // "text" with the quotes, escaped

}  // namespace kt::net
