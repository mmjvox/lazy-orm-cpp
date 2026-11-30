#ifndef LAZYORM_FILTER_SQL_H
#define LAZYORM_FILTER_SQL_H

#include "WhereFilter.h"
#include <algorithm>
#include <cctype>

namespace LazyOrm::FilterSql {

inline std::string value(const DbVariant &input)
{
    if (input.typeName().empty()) {
        return "NULL";
    }
    if (input.isList()) {
        std::string result = "(";
        bool first = true;
        for (const auto &item : input.toList()) {
            if (!first) {
                result += ",";
            }
            result += item.typeName() == "string" || item.typeName().empty()
                ? value(item) : item.toString();
            first = false;
        }
        return result + ")";
    }
    return input.setQuote();
}

inline std::string logical(const std::vector<DbVariant> &items)
{
    if (items.size() != 1) {
        return {};
    }
    std::string token = items[0].trim();
    std::transform(token.begin(), token.end(), token.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::toupper(ch)); });
    if (token == "AND" || token == "OR" || token == "NOT" ||
        token.starts_with("AND ") || token.starts_with("OR ")) {
        return token;
    }
    return {};
}

inline std::string logical(const WhereFilter &filter)
{
    if (filter.nestedWhereFilters().empty() && filter.nestedDbVariant().size() == 1) {
        return logical(filter.nestedDbVariant().front());
    }
    if (filter.nestedWhereFilters().size() == 1 && filter.nestedDbVariant().empty()) {
        return logical(filter.nestedWhereFilters().front());
    }
    return {};
}

// Traverse the existing condition tree, never SQL text. Sharing the traversal
// keeps grouping and parameter visitation order identical in both renderers.
template<class Condition>
std::string render(const WhereFilter &filter, const Condition &condition, bool nested = false)
{
    std::string result, pending;
    size_t parts = 0;
    const auto append = [&](const std::string &text, const std::string &operation) {
        if (!operation.empty()) {
            if (operation == "NOT" && !pending.empty()) {
                pending += " NOT";
            } else {
                pending = operation;
            }
            return;
        }
        if (text.empty()) {
            return;
        }
        if (!result.empty()) {
            result += " " + (pending.empty() ? "AND" : pending == "NOT" ? "AND NOT" : pending) + " ";
            ++parts;
        } else if (pending == "NOT" || pending.ends_with(" NOT")) {
            result += "NOT ";
            ++parts;
        }
        result += text;
        ++parts;
        pending.clear();
    };

    for (const auto &child : filter.nestedWhereFilters()) {
        const auto operation = logical(child);
        append(operation.empty() ? render(child, condition, true) : "", operation);
    }
    for (const auto &items : filter.nestedDbVariant()) {
        if (items.empty()) {
            continue;
        }
        const auto operation = logical(items);
        if (!operation.empty()) {
            append("", operation);
        } else {
            std::string text = condition(items);
            if (nested && items.size() > 1 && !text.empty()) {
                text = "(" + text + ")";
            }
            append(text, "");
        }
    }
    if (nested && parts > 1) {
        return "(" + result + ")";
    }
    return result;
}

}
#endif
