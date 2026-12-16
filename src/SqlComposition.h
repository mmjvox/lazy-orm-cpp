#ifndef LAZYORM_SQL_COMPOSITION_H
#define LAZYORM_SQL_COMPOSITION_H

#include "FilterVariant.h"
#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace LazyOrm::SqlComposition {

enum class Dialect { MariaDB, PostgreSQL, SQLite };

inline bool containsNullByte(const std::string &text)
{
    return text.find('\0') != std::string::npos;
}

inline bool isValidIdentifierComponent(const std::string &component)
{
    if (component.empty() || containsNullByte(component)) {
        return false;
    }
    const unsigned char first = static_cast<unsigned char>(component.front());
    if (!(std::isalpha(first) || first == '_')) {
        return false;
    }
    return std::all_of(component.begin() + 1, component.end(), [](unsigned char ch) {
        return std::isalnum(ch) || ch == '_';
    });
}

inline bool parseTableIdentifier(const std::string &tableName,
                                 std::string &schema,
                                 std::string &table)
{
    schema.clear();
    table.clear();
    if (tableName.empty() || containsNullByte(tableName)) {
        return false;
    }

    const size_t dot = tableName.find('.');
    if (dot == std::string::npos) {
        if (!isValidIdentifierComponent(tableName)) {
            return false;
        }
        table = tableName;
        return true;
    }

    // Support at most one schema qualifier: schema.table.
    if (tableName.find('.', dot + 1) != std::string::npos) {
        return false;
    }

    const std::string schemaPart = tableName.substr(0, dot);
    const std::string tablePart = tableName.substr(dot + 1);
    if (!isValidIdentifierComponent(schemaPart) || !isValidIdentifierComponent(tablePart)) {
        return false;
    }

    schema = schemaPart;
    table = tablePart;
    return true;
}

inline std::string quoteComponent(const std::string &component, char quoteChar, bool *ok = nullptr)
{
    if (component.empty() || containsNullByte(component)) {
        if (ok) *ok = false;
        return {};
    }
    std::string result;
    result.reserve(component.size() + 2);
    result.push_back(quoteChar);
    for (char ch : component) {
        result.push_back(ch);
        if (ch == quoteChar) {
            result.push_back(quoteChar);
        }
    }
    result.push_back(quoteChar);
    return result;
}

inline std::string quoteStringLiteral(const std::string &in, Dialect dialect, bool *ok = nullptr)
{
    if (dialect != Dialect::MariaDB && containsNullByte(in)) {
        if (ok) *ok = false;
        return {};
    }

    std::string out;
    out.reserve(in.size() + 2);
    out.push_back('\'');
    if (dialect == Dialect::MariaDB) {
        for (char ch : in) {
            if (ch == '\0') {
                out.push_back('\\');
                out.push_back('0');
            } else if (ch == '\\' || ch == '\'') {
                out.push_back('\\');
                out.push_back(ch);
            } else {
                out.push_back(ch);
            }
        }
    } else {
        // PostgreSQL (standard_conforming_strings=on) and SQLite double
        // single quotes and treat backslashes as ordinary characters.
        for (char ch : in) {
            if (ch == '\'') {
                out.push_back('\'');
            }
            out.push_back(ch);
        }
    }
    out.push_back('\'');
    return out;
}

inline std::string quoteValue(const DbVariant &input, Dialect dialect, bool bulkMode = false,
                              bool allowMarkers = true, bool *ok = nullptr)
{
    const std::string type = input.typeName();
    if (type.empty()) {
        return "NULL";
    }
    if (input.isList()) {
        if (ok) *ok = false;
        return {};
    }
    if (type == "boolean") {
        return input.toBool() ? "true" : "false";
    }

    const std::string strVal = input.toString();
    if (type == "string" || input.isBlob()) {
        if (!bulkMode && type == "string") {
            const std::string lower = input.toLowerString();
            if (lower == "true" || lower == "false") {
                return strVal;
            }
            if (lower == "null") {
                return "NULL";
            }
            if (allowMarkers && (strVal.starts_with("[no']") || strVal.starts_with("[no`]"))) {
                const std::string expr = strVal.substr(5);
                if (containsNullByte(expr)) {
                    if (ok) *ok = false;
                    return {};
                }
                return expr;
            }
        }
        return quoteStringLiteral(strVal, dialect, ok);
    }

    // Numeric types render digits/sign/exponent/nan/inf inside single quotes
    // matching legacy DbVariant::setQuote().
    return "'" + strVal + "'";
}

inline std::string quoteIdentifier(const DbVariant &identifier, Dialect dialect, bool allowAlias,
                                   bool allowMarkers, bool forceDoubleQuote = false, bool *ok = nullptr)
{
    const std::string type = identifier.typeName();
    if (type.empty() || type == "boolean" || identifier.isBlob() || identifier.isList()) {
        if (ok) *ok = false;
        return {};
    }

    const std::string raw = identifier.toString();
    if (containsNullByte(raw)) {
        if (ok) *ok = false;
        return {};
    }

    const std::string strVal = identifier.trim();
    if (strVal.empty()) {
        if (ok) *ok = false;
        return {};
    }

    if (allowMarkers) {
        if (strVal == "*") {
            return "*";
        }
        if (strVal.starts_with("[no']") || strVal.starts_with("[no`]")) {
            const std::string expr = strVal.substr(5);
            if (DbVariant(expr).trim().empty()) {
                if (ok) *ok = false;
                return {};
            }
            return expr;
        }
        if (strVal.starts_with("[func]")) {
            const std::string expr = strVal.substr(6);
            if (DbVariant(expr).trim().empty()) {
                if (ok) *ok = false;
                return {};
            }
            return expr;
        }
    }

    const bool useDoubleQuote = forceDoubleQuote || dialect == Dialect::PostgreSQL;
    const char quoteChar = useDoubleQuote ? '"' : '`';

    if (allowAlias) {
        const std::string lower = DbVariant(strVal).toLowerString();
        auto asPos = lower.find(" as ");
        if (asPos == std::string::npos) {
            asPos = lower.find(" -> ");
        }
        if (asPos != std::string::npos) {
            const std::string col = DbVariant(strVal.substr(0, asPos)).trim();
            const std::string aliasRaw = DbVariant(strVal.substr(asPos + 4)).trim();
            if (col.empty() || aliasRaw.empty()) {
                if (ok) *ok = false;
                return {};
            }
            const std::string quotedCol = quoteComponent(col, quoteChar, ok);
            if (ok && !*ok) {
                return {};
            }

            std::string aliasContent = aliasRaw;
            if (aliasContent.size() >= 2 &&
                ((aliasContent.front() == '\'' && aliasContent.back() == '\'') ||
                 (useDoubleQuote && aliasContent.front() == '"' && aliasContent.back() == '"'))) {
                aliasContent = aliasContent.substr(1, aliasContent.size() - 2);
            }

            if (useDoubleQuote) {
                const std::string quotedAlias = quoteComponent(aliasContent, '"', ok);
                if (ok && !*ok) {
                    return {};
                }
                return quotedCol + " as " + quotedAlias;
            }
            const std::string quotedAlias = quoteStringLiteral(aliasContent, dialect, ok);
            if (ok && !*ok) {
                return {};
            }
            return quotedCol + " as " + quotedAlias;
        }
    }

    return quoteComponent(strVal, quoteChar, ok);
}

inline std::string quoteUpdateIdentifier(const DbVariant &identifier, Dialect dialect,
                                         bool forceDoubleQuote = false, bool *ok = nullptr)
{
    const std::string raw = identifier.toString();
    if (containsNullByte(raw)) {
        if (ok) *ok = false;
        return {};
    }
    if (raw.starts_with("[update]")) {
        const std::string rest = DbVariant(raw.substr(8)).trim();
        if (rest.empty()) {
            if (ok) *ok = false;
            return {};
        }
        return quoteIdentifier(DbVariant(rest), dialect, false, false, forceDoubleQuote, ok);
    }
    return quoteIdentifier(identifier, dialect, false, false, forceDoubleQuote, ok);
}

inline std::string quoteOrderIdentifier(const DbVariant &var, Dialect dialect,
                                        Filters orderByType, bool *ok = nullptr)
{
    const std::string type = var.typeName();
    if (type.empty() || type == "boolean" || var.isBlob() || var.isList()) {
        if (ok) *ok = false;
        return {};
    }
    if (containsNullByte(var.toString())) {
        if (ok) *ok = false;
        return {};
    }
    const std::string trimmed = var.trim();
    if (trimmed.empty()) {
        if (ok) *ok = false;
        return {};
    }

    const std::string lowercaseArg = DbVariant(trimmed).toLowerString();
    std::string colPart = trimmed;
    std::string suffix;

    if (lowercaseArg.ends_with("[desc]")) {
        colPart = trimmed.substr(0, trimmed.size() - 6);
        suffix = " DESC";
    } else if (lowercaseArg.ends_with("[asc]")) {
        colPart = trimmed.substr(0, trimmed.size() - 5);
        suffix = " ASC";
    } else if (orderByType == ORDERBY_DESC) {
        suffix = " DESC";
    } else if (orderByType == ORDERBY_ASC) {
        suffix = " ASC";
    }

    const std::string quoted = quoteIdentifier(DbVariant(colPart), dialect, false, true, false, ok);
    if (ok && !*ok) {
        return {};
    }
    if (quoted.empty()) {
        if (ok) *ok = false;
        return {};
    }
    return quoted + suffix;
}

inline std::string mariaIdentifier(const std::string &name, bool allowWildcard = false)
{
    if (containsNullByte(name)) {
        return {};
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
            if (!allowWildcard) {
                return {};
            }
            result += "*";
        } else {
            result += quoteComponent(component, '`');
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

inline bool isValidLimitOperand(const DbVariant &value)
{
    const std::string type = value.typeName();
    if (type == "int" || type == "uint") {
        return true;
    }
    if (type != "string") {
        return false;
    }
    const std::string text = value.toString();
    if (containsNullByte(text)) {
        return false;
    }
    bool hasDigit = false;
    int parenDepth = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(text[i]);
        if (std::isdigit(ch)) {
            hasDigit = true;
            continue;
        }
        if (ch == ' ' || ch == '\t' || ch == '+' || ch == '%') {
            continue;
        }
        if (ch == '-') {
            if (i + 1 < text.size() && text[i + 1] == '-') {
                return false; // Reject SQL line comment syntax.
            }
            continue;
        }
        if (ch == '/') {
            if (i + 1 < text.size() && text[i + 1] == '*') {
                return false; // Reject SQL block comment syntax.
            }
            continue;
        }
        if (ch == '*') {
            if (i + 1 < text.size() && text[i + 1] == '/') {
                return false;
            }
            continue;
        }
        if (ch == '(') {
            ++parenDepth;
            continue;
        }
        if (ch == ')') {
            --parenDepth;
            if (parenDepth < 0) {
                return false;
            }
            continue;
        }
        return false;
    }
    return hasDigit && parenDepth == 0;
}

struct Limit {
    bool valid = true;
    bool comma = false;
    bool scalar = false;
    std::vector<DbVariant> values;
};

// Decode only the existing value/vector/comma API, rejecting non-numeric /
// non-arithmetic text and SQL comment/statement syntax.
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
        if (value.trim().empty() || value.trim() == "," || !isValidLimitOperand(value)) {
            result.valid = false;
        }
    }
    return result;
}

}
#endif