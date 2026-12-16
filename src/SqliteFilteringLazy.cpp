#include "SqliteFilteringLazy.h"
#include "SqlComposition.h"

namespace LazyOrm {
SqliteFilteringLazy::SqliteFilteringLazy()
{

}

void SqliteFilteringLazy::setLimitConditions(const std::initializer_list<FilterVariant> &filtersList)
{
    const auto filters = SqlComposition::flatten(filtersList);
    mLimitConditions = filters.size() == 1 ? FilterVariant(filters.front()) : FilterVariant(filters);
}

void SqliteFilteringLazy::setOrderConditions(const std::initializer_list<FilterVariant> &filtersList)
{
    mOrderConditions = SqlComposition::flatten(filtersList);
}

void SqliteFilteringLazy::setGroupConditions(const std::initializer_list<FilterVariant> &filtersList)
{
    mGroupConditions = SqlComposition::flatten(filtersList);
}

std::string SqliteFilteringLazy::orderbyString() const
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

std::string SqliteFilteringLazy::limitString() const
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
            if(arg.size()==3){
                auto middleVar = arg[1];
                if(middleVar.trim()==","){
                    retStr.append(string_join(" OFFSET ",{arg[0],arg[2]}, QuoteFor::LimitType));
                }
            } else {
                retStr.append(string_join(" OFFSET ",arg, QuoteFor::LimitType));
            }
        }
        else if constexpr (std::is_same_v<T, DbVariant>) {
            retStr.append(arg.toString());
        }
    }, mLimitConditions);

    retStr.append(" ");

    return retStr;
}

std::string SqliteFilteringLazy::groupString() const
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
            body = SqlComposition::quoteIdentifier(arg, SqlComposition::Dialect::SQLite, false, true, false, &ok);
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

SqliteFilteringLazy::SqliteFilteringLazy(const FilteringAbstractLazy &abstractLaz)
{
    *this = abstractLaz;
}

void SqliteFilteringLazy::operator=(const FilteringAbstractLazy &abstractLaz)
{
    copyStateFrom(abstractLaz);
}

}
