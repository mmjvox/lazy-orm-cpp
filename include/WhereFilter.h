#ifndef WHEREFILTER_H
#define WHEREFILTER_H

#include "DbVariant.h"
#include <stdexcept>
#include <type_traits>

namespace LazyOrm {

class WhereFilter{

    friend class AbstractLazy;
    friend class JoinAbstract;

private:
    virtual std::string leadingString() const;
    bool isWhereFilter() const;
    bool isVariantVaector() const;
    void makeNested();

protected:
    std::vector<std::vector<DbVariant>> mNestedDbVariant;
    std::vector<WhereFilter> mNestedWhereFilters;
    virtual std::string string_join(const std::string &delimiter, const std::vector<DbVariant> &container) const;

public:
    WhereFilter();
    virtual ~WhereFilter();

    WhereFilter(std::string str);
    WhereFilter(DbVariant variant);
    // Direct construction from a C string otherwise has two conversions.
    // Keep it explicit so literals inside a condition remain DbVariant tokens.
    template<class T> requires (std::is_same_v<T, const char *> || std::is_same_v<T, char *>)
    explicit WhereFilter(T text)
        : WhereFilter(std::string(text ? text : throw std::invalid_argument("Null condition text"))) {}

    // Strings and DbVariants can each convert to both a filter and a token.
    template<class T> requires (std::is_same_v<T, std::string> || std::is_same_v<T, DbVariant>)
    WhereFilter(std::initializer_list<T> tokens)
    {
        append(std::vector<DbVariant>(tokens.begin(), tokens.end()));
    }
    WhereFilter(std::initializer_list<WhereFilter> wfs);
    WhereFilter(std::initializer_list<std::variant<std::vector<DbVariant>,DbVariant>> variants);
    WhereFilter(std::vector<DbVariant> variants);
    WhereFilter(std::vector<WhereFilter> wfs);

    void operator=(const WhereFilter &wf);
    bool operator==(const WhereFilter& other) const;
    const std::vector<WhereFilter>& nestedWhereFilters() const;
    const std::vector<std::vector<DbVariant>>& nestedDbVariant() const;

    bool empty() const;

    std::string toString() const;

    void append(std::vector<DbVariant> variants);
    void append(std::initializer_list<std::variant<std::vector<DbVariant>,DbVariant>> variants);
    void append(std::vector<WhereFilter> wfs);
    void setWhereFilterVector(std::vector<WhereFilter> wfs);
};

}

#endif // WHEREFILTER_H
