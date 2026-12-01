#ifndef WHEREFILTER_H
#define WHEREFILTER_H

#include "DbVariant.h"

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
