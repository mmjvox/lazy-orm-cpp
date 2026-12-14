#ifndef LAZYORM_FILTER_SQL_H
#define LAZYORM_FILTER_SQL_H

#include "WhereFilter.h"
#include <algorithm>
#include <cctype>

namespace LazyOrm::FilterSql {

inline bool nullOperand(const DbVariant &value)
{
    return value.typeName().empty() || (value.typeName() == "string" && value.toLowerString() == "null");
}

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
            result += item.typeName() == "string" || item.typeName().empty() || item.isBlob()
                ? value(item) : item.toString();
            first = false;
        }
        return result + ")";
    }
    return input.setQuote();
}

inline std::string normalizedLogicalToken(const DbVariant &item)
{
    std::string token;
    bool space = false;
    for (unsigned char ch : item.toString()) {
        if (std::isspace(ch)) {
            space = !token.empty();
        } else {
            if (space) {
                token += ' ';
            }
            token += static_cast<char>(std::toupper(ch));
            space = false;
        }
    }
    return token;
}

inline std::string logical(const std::vector<DbVariant> &items)
{
    if (items.empty() || items.size() > 2) {
        return {};
    }
    std::string token = normalizedLogicalToken(items[0]);
    if (items.size() == 2) {
        if ((token != "AND" && token != "OR") || normalizedLogicalToken(items[1]) != "NOT") {
            return {};
        }
        return token + " NOT";
    }
    if (token == "AND" || token == "OR" || token == "NOT" || token == "AND NOT" || token == "OR NOT") {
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
std::string render(const WhereFilter &filter, const Condition &condition, bool nested = false,
                   bool groupedRaw = false)
{
    // A raw fragment is opaque, but is still one operand when combined or
    // negated by the tree. Keep a standalone raw filter verbatim.
    groupedRaw = groupedRaw || filter.nestedWhereFilters().size() + filter.nestedDbVariant().size() > 1;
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
            result += " " + (pending.empty() ? "AND" : pending.starts_with("NOT") ? "AND " + pending : pending) + " ";
            ++parts;
        } else if (pending == "NOT" || pending.ends_with(" NOT")) {
            // Discard only a leading binary connective, not repeated NOTs.
            result += (pending.starts_with("AND ") ? pending.substr(4) :
                       pending.starts_with("OR ") ? pending.substr(3) : pending) + " ";
            ++parts;
        }
        result += text;
        ++parts;
        pending.clear();
    };

    for (const auto &child : filter.nestedWhereFilters()) {
        const auto operation = logical(child);
        append(operation.empty() ? render(child, condition, true, groupedRaw) : "", operation);
    }
    for (const auto &items : filter.nestedDbVariant()) {
        if (items.empty() || (items.size() == 1 && items[0].trim().empty())) {
            continue;
        }
        const auto operation = logical(items);
        if (!operation.empty()) {
            append("", operation);
        } else {
            std::string text = condition(items);
            if (nested && (items.size() > 1 || groupedRaw) && !text.empty()) {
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
