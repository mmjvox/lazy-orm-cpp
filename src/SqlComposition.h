#ifndef LAZYORM_SQL_COMPOSITION_H
#define LAZYORM_SQL_COMPOSITION_H

#include "FilterVariant.h"
#include <string>
#include <vector>

namespace LazyOrm::SqlComposition {

inline std::string mariaIdentifier(const std::string &name)
{
    if (name.starts_with("[no']") || name.starts_with("[no`]")) {
        return name.substr(5);
    }
    std::string result;
    size_t start = 0;
    do {
        const auto end = name.find('.', start);
        const auto component = name.substr(start, end == std::string::npos ? end : end - start);
        if (component.empty()) {
            return {};
        }
        if (!result.empty()) {
            result += ".";
        }
        if (component == "*") {
            result += "*";
        } else {
            result += "`";
            for (char ch : component) {
                result += ch;
                if (ch == '`') {
                    result += '`';
                }
            }
            result += "`";
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    } while (true);
    return result;
}

// Clause renderers own these separators. Only remove the duplicate separator
// at a fragment boundary; never normalize the contents of an SQL fragment.
inline void append(std::string &sql, const std::string &clause)
{
    if (!sql.empty() && sql.back() == ' ' && !clause.empty() && clause.front() == ' ') {
        sql.append(clause, 1);
    } else {
        sql.append(clause);
    }
}

inline std::vector<DbVariant> flatten(const std::initializer_list<FilterVariant> &filters)
{
    std::vector<DbVariant> result;
    for (const auto &filter : filters) {
        std::visit([&](const auto &value) {
            using T = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<T, DbVariant>) {
                result.push_back(value);
            } else {
                result.insert(result.end(), value.begin(), value.end());
            }
        }, filter);
    }
    return result;
}

struct Limit {
    bool valid = true;
    bool comma = false;
    bool scalar = false;
    std::vector<DbVariant> values;
};

// Decode only the existing value/vector/comma API, leaving SQL expressions
// opaque. Numeric ranges and expression validity remain the database's job.
inline Limit limit(const FilterVariant &input)
{
    Limit result;
    if (input.empty()) {
        return result;
    }
    result.values = input.toDbVariants();
    // A one-element array and a scalar are interchangeable across the
    // subscript, named filter and enum setter paths, including comma text.
    result.scalar = result.values.size() == 1;
    if (result.scalar) {
        const std::string text = result.values.front().toString();
        const auto comma = text.find(',');
        if (comma != std::string::npos && text.find_first_of("()'\"`") == std::string::npos) {
            result.values = {DbVariant(text.substr(0, comma)).trim(),
                             DbVariant(text.substr(comma + 1)).trim()};
            result.comma = true;
            result.valid = text.find(',', comma + 1) == std::string::npos;
        }
    } else if (result.values.size() == 3 && result.values[1].trim() == ",") {
        result.values = {result.values[0], result.values[2]};
        result.comma = true;
    }
    if (result.values.size() > 2) {
        result.valid = false;
    }
    for (const auto &value : result.values) {
        if (value.trim().empty() || value.trim() == ",") {
            result.valid = false;
        }
    }
    return result;
}

}
#endif
