#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace loomwright {

struct Value;

/// Shared, mutable storage for a list. The runtime runs on a single thread,
/// so the reference count is a plain counter: copying a value that holds a
/// list costs no atomic operation, unlike a shared pointer.
class ListBox {
public:
    ListBox() = default;
    explicit ListBox(std::vector<Value> values);

    ListBox(const ListBox& other);
    ListBox& operator=(const ListBox& other);
    ListBox(ListBox&& other) noexcept;
    ListBox& operator=(ListBox&& other) noexcept;
    ~ListBox();

    /// The elements. The storage is shared, so a change is visible in every
    /// copy of the list.
    std::vector<Value>& values();
    const std::vector<Value>& values() const;
    /// True when the box holds no list at all. This is NOT the same as an
    /// empty list: `Value::of_list({})` allocates storage for zero elements.
    /// Use `values().empty()` to count the elements.
    bool empty() const { return storage_ == nullptr; }

private:
    struct Storage {
        std::vector<Value> values;
        std::size_t references = 1;
    };

    Storage* storage_ = nullptr;
};

/// Shared, mutable storage for an ordered map. The runtime runs on a single
/// thread, so the reference count is a plain counter, just like `ListBox`.
/// Entries keep insertion order: a duplicate key replaces the value in place
/// and keeps the first position, so the last value wins.
class MapBox {
public:
    MapBox() = default;
    explicit MapBox(std::vector<std::pair<std::string, Value>> entries);

    MapBox(const MapBox& other);
    MapBox& operator=(const MapBox& other);
    MapBox(MapBox&& other) noexcept;
    MapBox& operator=(MapBox&& other) noexcept;
    ~MapBox();

    /// The entries. The storage is shared, so a change is visible in every
    /// copy of the map.
    std::vector<std::pair<std::string, Value>>& entries();
    const std::vector<std::pair<std::string, Value>>& entries() const;
    /// True when the box holds no map at all. This is NOT the same as an empty
    /// map: `Value::of_map({})` allocates storage for zero entries. Use
    /// `entries().empty()` to count the entries.
    bool empty() const { return storage_ == nullptr; }

private:
    struct Storage {
        std::vector<std::pair<std::string, Value>> entries;
        std::size_t references = 1;
    };

    Storage* storage_ = nullptr;
};

/// A .loom runtime value. The language has four scalar shapes (int, float,
/// bool, string) plus "no value", because script semantics such as
/// `str(1.5)`, `bool("")` and `round()` depend on them. Lists and ordered maps
/// are the containers a script uses to collect the values it works with.
struct Value {
    enum class Type { None, Int, Float, Bool, Str, List, Map };

    Type type = Type::None;
    long long integer = 0;
    double real = 0.0;
    bool boolean = false;
    std::string text;
    /// List elements. The storage is shared between copies, so `append`
    /// mutates a list in place and every copy sees the change.
    ListBox items;
    /// Ordered map entries. The storage is shared between copies, so
    /// `map_set` and `map_remove` mutate every copy.
    MapBox entries;

    Value() = default;

    static Value none() { return Value(); }
    static Value of_int(long long v);
    static Value of_float(double v);
    static Value of_bool(bool v);
    static Value of_str(std::string v);
    static Value of_list(std::vector<Value> values);
    static Value of_map(std::vector<std::pair<std::string, Value>> entries);

    bool is_none() const { return type == Type::None; }
    bool is_number() const { return type == Type::Int || type == Type::Float; }
    bool is_list() const { return type == Type::List; }
    bool is_map() const { return type == Type::Map; }
    bool truthy() const;

    /// The list elements. Throws when the value is not a list.
    std::vector<Value>& list_items();
    const std::vector<Value>& list_items() const;

    /// The ordered map entries. Throws when the value is not a map.
    std::vector<std::pair<std::string, Value>>& map_items();
    const std::vector<std::pair<std::string, Value>>& map_items() const;

    /// Integer/float coercion; throws RuntimeErrorLoomwright when the value
    /// cannot be converted.
    long long as_int() const;
    double as_double() const;

    /// The plain text of a value: `none`, `true`, `false`, `1`, `1.0`, the
    /// string itself, a bracketed list of the elements' plain text, or an
    /// ordered map rendered like `repr()`.
    std::string to_string() const;
    /// The text of a value in source form: like `to_string()`, except that a
    /// string is quoted and escaped and list elements and map entries use
    /// their source form.
    std::string repr() const;
};

/// Equality for the scalar shapes and containers the language exposes. Maps
/// compare by key/value regardless of insertion order; lists compare by
/// position.
bool value_equals(const Value& left, const Value& right);

/// Shortest round-trip float text ("1.5", "1.0", "1e+16").
std::string format_float(double value);

/// A quoted and escaped string literal ("a\"b\n").
std::string quote_string(std::string_view text);

}  // namespace loomwright
