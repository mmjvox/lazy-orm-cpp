#include "MariadbFilteringLazy.h"
#include "SqlComposition.h"

namespace LazyOrm {
MariadbFilteringLazy::MariadbFilteringLazy()
{

}

void MariadbFilteringLazy::setLimitConditions(const std::initializer_list<FilterVariant> &filtersList)
{
    const auto filters = SqlComposition::flatten(filtersList);
    mLimitConditions = filters.size() == 1 ? FilterVariant(filters.front()) : FilterVariant(filters);
}

void MariadbFilteringLazy::setOrderConditions(const std::initializer_list<FilterVariant> &filtersList)
{
    mOrderConditions = SqlComposition::flatten(filtersList);
}

void MariadbFilteringLazy::setGroupConditions(const std::initializer_list<FilterVariant> &filtersList)
{
    mGroupConditions = SqlComposition::flatten(filtersList);
}

std::string MariadbFilteringLazy::orderbyString() const
{
    if(mOrderConditions.empty())
    {
        return {};
    }

    std::string body;
    std::visit([&body, this](auto&& arg) {
        using T = std::decay_t<decltype(arg)>;
        if constexpr (std::is_same_v<T, std::vector<DbVariant>>) {
            body = string_join(",", arg, QuoteFor::OrderType);
        }
        else if constexpr (std::is_same_v<T, DbVariant>) {
            body = setBackTickForOrderType(arg);
        }
    }, mOrderConditions);

    if (body.empty()) {
        return {};
    }
    return " ORDER BY " + body + " ";
}

std::string MariadbFilteringLazy::limitString() const
{
    if (!SqlComposition::limit(mLimitConditions).valid) {
        return {};
    }
    if(mLimitConditions.empty())
    {
        return {};
    }

    std::string retStr(" LIMIT ");

    std::visit([&retStr, this](auto&& arg) {
        using T = std::decay_t<decltype(arg)>;
        if constexpr (std::is_same_v<T, std::vector<DbVariant>>) {
            if(arg.size()==2){
                retStr.append(string_join(" OFFSET ",arg, QuoteFor::LimitType));
            }
            else{
                retStr.append(string_join(" ",arg, QuoteFor::LimitType));
            }
        }
        else if constexpr (std::is_same_v<T, DbVariant>) {
            retStr.append(arg.toString());
        }
    }, mLimitConditions);

    retStr.append(" ");

    return retStr;
}

std::string MariadbFilteringLazy::groupString() const
{
    if(mGroupConditions.empty())
    {
        return {};
    }

    std::string body;
    std::visit([&body, this](auto&& arg) {
        using T = std::decay_t<decltype(arg)>;
        if constexpr (std::is_same_v<T, std::vector<DbVariant>>) {
            body = string_join(",", arg, QuoteFor::GroupType);
        }
        else if constexpr (std::is_same_v<T, DbVariant>) {
            bool ok = true;
            body = SqlComposition::quoteIdentifier(arg, SqlComposition::Dialect::MariaDB, false, true, false, &ok);
            if (!ok) {
                body.clear();
            }
        }
    }, mGroupConditions);

    if (body.empty()) {
        return {};
    }
    return " GROUP BY " + body + " ";
}

MariadbFilteringLazy::MariadbFilteringLazy(const FilteringAbstractLazy &abstractLaz)
{
    *this = abstractLaz;
}

void MariadbFilteringLazy::operator=(const FilteringAbstractLazy &abstractLaz)
{
    copyStateFrom(abstractLaz);
}

}
