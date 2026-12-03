// Minimal JSON value + parser.  Tolerates // and /* */ comments and a UTF-8 BOM
// (handy in config files); otherwise strict.
#pragma once
#include <string>
#include <utility>
#include <vector>

namespace hg {

class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Json() = default;
    static Json null() { return Json(); }
    static Json boolean(bool v);
    static Json number(double v);
    static Json string(std::string v);
    static Json array();
    static Json object();

    Type type() const { return type_; }
    bool is_null() const { return type_ == Type::Null; }
    bool is_bool() const { return type_ == Type::Bool; }
    bool is_number() const { return type_ == Type::Number; }
    bool is_string() const { return type_ == Type::String; }
    bool is_array() const { return type_ == Type::Array; }
    bool is_object() const { return type_ == Type::Object; }

    bool as_bool() const { return bool_; }
    double as_number() const { return num_; }
    const std::string& as_string() const { return str_; }
    const std::vector<Json>& items() const { return arr_; }
    const std::vector<std::pair<std::string, Json>>& members() const { return obj_; }

    const Json* find(const std::string& key) const;  // object lookup, nullptr if absent
    Json& set(const std::string& key, Json value);   // object insert/replace
    Json& push(Json value);                          // array append

    std::string dump(int indent = 2) const;
    static Json parse(const std::string& text);  // throws ConfigError
    static std::string type_name(Type t);

private:
    void dump_to(std::string& out, int indent, int level) const;
    Type type_ = Type::Null;
    bool bool_ = false;
    double num_ = 0.0;
    std::string str_;
    std::vector<Json> arr_;
    std::vector<std::pair<std::string, Json>> obj_;
};

}  // namespace hg
