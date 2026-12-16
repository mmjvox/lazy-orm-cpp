#ifndef LAZYORM_FILTER_SQL_H
#define LAZYORM_FILTER_SQL_H

#include "SqlComposition.h"
#include "WhereFilter.h"
#include <algorithm>
#include <cctype>

namespace LazyOrm::FilterSql {

inline bool nullOperand(const DbVariant &value)
{
    return value.typeName().empty() || (value.typeName() == "string" && value.toLowerString() == "null");
}

inline std::string value(const DbVariant &input,
                         SqlComposition::Dialect dialect = SqlComposition::Dialect::MariaDB,
                         bool *ok = nullptr)
{
    if (input.typeName().empty()) {
        return "NULL";
    }
    if (input.isList()) {
        const auto list = input.toList();
        if (list.empty() && dialect != SqlComposition::Dialect::SQLite) {
            if (ok) *ok = false;
            return {};
        }
        std::string result = "(";
        bool first = true;
        for (const auto &item : list) {
            if (!first) {
                result += ",";
            }
            if (item.isList()) {
                if (ok) *ok = false;
                return {};
            }
            if (item.typeName() == "string" || item.typeName().empty() || item.isBlob()) {
                result += value(item, dialect, ok);
                if (ok && !*ok) {
                    return {};
                }
            } else {
                result += item.toString();
            }
            first = false;
        }
        return result + ")";
    }
    return SqlComposition::quoteValue(input, dialect, false, true, ok);
}

inline std::string collapseWhitespace(const DbVariant &item, bool *valid = nullptr)
{
    if (item.typeName() != "string" || SqlComposition::containsNullByte(item.toString())) {
        if (valid) *valid = false;
        return {};
    }
    std::string token;
    bool space = false;
    for (unsigned char ch : item.toString()) {
        if (std::isspace(ch)) {
            space = !token.empty();
        } else {
            if (space) {
                token += ' ';
            }
            token += static_cast<char>(ch);
            space = false;
        }
    }
    return token;
}

inline std::string toLowerAscii(std::string text)
{
    for (char &ch : text) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return text;
}

inline bool isValidWhereOperator(const std::string &lowerOp)
{
    return lowerOp == "=" || lowerOp == "!=" || lowerOp == "<>" ||
           lowerOp == "<" || lowerOp == "<=" || lowerOp == ">" || lowerOp == ">=" ||
           lowerOp == "<=>" ||
           lowerOp == "is" || lowerOp == "is not" ||
           lowerOp == "in" || lowerOp == "not in" ||
           lowerOp == "like" || lowerOp == "not like" ||
           lowerOp == "ilike" || lowerOp == "not ilike" ||
           lowerOp == "similar to" || lowerOp == "not similar to" ||
           lowerOp == "regexp" || lowerOp == "not regexp" ||
           lowerOp == "rlike" || lowerOp == "not rlike" ||
           lowerOp == "glob" || lowerOp == "not glob" ||
           lowerOp == "match" || lowerOp == "not match";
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
    if (items[0].typeName() != "string" || SqlComposition::containsNullByte(items[0].toString())) {
        return {};
    }
    std::string token = normalizedLogicalToken(items[0]);
    if (items.size() == 2) {
        if (items[1].typeName() != "string" || SqlComposition::containsNullByte(items[1].toString())) {
            return {};
        }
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

inline std::string condition(const std::vector<DbVariant> &container,
                             SqlComposition::Dialect dialect,
                             const std::string &alias = {},
                             bool *ok = nullptr)
{
    const auto formatIdent = [&](const DbVariant &ident) -> std::string {
        const std::string quoted = SqlComposition::quoteIdentifier(ident, dialect, false, true, false, ok);
        if (ok && !*ok) {
            return {};
        }
        return alias.empty() ? quoted : alias + "." + quoted;
    };

    if (container.size() == 1) {
        if (container[0].isList()) {
            if (ok) *ok = false;
            return {};
        }
        const std::string raw = container[0].toString();
        if (SqlComposition::containsNullByte(raw)) {
            if (ok) *ok = false;
            return {};
        }
        return raw;
    }

    if (container.size() == 2) {
        const std::string ident = formatIdent(container[0]);
        if (ok && !*ok) return {};
        if (nullOperand(container[1])) {
            return ident + " IS NULL";
        }
        const std::string rhs = value(container[1], dialect, ok);
        if (ok && !*ok) return {};
        return ident + " = " + rhs;
    }

    if (container.size() == 3) {
        bool opValid = true;
        const std::string op = collapseWhitespace(container[1], &opValid);
        const std::string lowerOp = toLowerAscii(op);
        if (!opValid || !isValidWhereOperator(lowerOp)) {
            if (ok) *ok = false;
            return {};
        }
        const std::string ident = formatIdent(container[0]);
        if (ok && !*ok) return {};
        if ((lowerOp == "is" || lowerOp == "is not") && nullOperand(container[2])) {
            return ident + " " + op + " NULL";
        }
        if (container[2].isList() && lowerOp != "in" && lowerOp != "not in") {
            if (ok) *ok = false;
            return {};
        }
        const std::string rhs = value(container[2], dialect, ok);
        if (ok && !*ok) return {};
        return ident + " " + op + " " + rhs;
    }

    if (container.size() == 5) {
        bool op1Valid = true;
        bool op2Valid = true;
        const std::string op1 = collapseWhitespace(container[1], &op1Valid);
        const std::string op2 = collapseWhitespace(container[3], &op2Valid);
        const std::string lowerOp1 = toLowerAscii(op1);
        const std::string lowerOp2 = toLowerAscii(op2);
        if (!op1Valid || !op2Valid ||
            (lowerOp1 != "between" && lowerOp1 != "not between") ||
            lowerOp2 != "and") {
            if (ok) *ok = false;
            return {};
        }
        const std::string ident = formatIdent(container[0]);
        if (ok && !*ok) return {};
        const std::string low = value(container[2], dialect, ok);
        if (ok && !*ok) return {};
        const std::string high = value(container[4], dialect, ok);
        if (ok && !*ok) return {};
        return ident + " " + op1 + " " + low + " " + op2 + " " + high;
    }

    if (ok) *ok = false;
    return {};
}

// Traverse the existing condition tree, never SQL text. Sharing the traversal
// keeps grouping and parameter visitation order identical in both renderers.
template<class Condition>
std::string render(const WhereFilter &filter, const Condition &conditionFn, bool nested = false,
                   bool groupedRaw = false, bool *ok = nullptr)
{
    bool localOk = true;
    bool *okPtr = ok ? ok : &localOk;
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
        if (child.empty()) {
            continue;
        }
        const auto operation = logical(child);
        if (!operation.empty()) {
            append("", operation);
        } else {
            const std::string rendered = render(child, conditionFn, true, groupedRaw, okPtr);
            if (!*okPtr) {
                return {};
            }
            append(rendered, "");
        }
    }
    for (const auto &items : filter.nestedDbVariant()) {
        if (items.empty() || (items.size() == 1 && items[0].trim().empty() && !SqlComposition::containsNullByte(items[0].toString()))) {
            continue;
        }
        const auto operation = logical(items);
        if (!operation.empty()) {
            append("", operation);
        } else {
            std::string text = conditionFn(items);
            if (text.empty() || !*okPtr) {
                *okPtr = false;
                return {};
            }
            if (nested && (items.size() > 1 || groupedRaw)) {
                text = "(" + text + ")";
            }
            append(text, "");
        }
    }
    if (!*okPtr) {
        return {};
    }
    if (nested && parts > 1) {
        return "(" + result + ")";
    }
    return result;
}

}
#endif