#include "PostgreFilteringLazy.h"
#include "SqlComposition.h"

namespace LazyOrm {
PostgreFilteringLazy::PostgreFilteringLazy()
{

}

void PostgreFilteringLazy::setLimitConditions(const std::initializer_list<FilterVariant> &filtersList)
{
    const auto filters = SqlComposition::flatten(filtersList);
    mLimitConditions = filters.size() == 1 ? FilterVariant(filters.front()) : FilterVariant(filters);
}

void PostgreFilteringLazy::setOrderConditions(const std::initializer_list<FilterVariant> &filtersList)
{
    mOrderConditions = SqlComposition::flatten(filtersList);
}

void PostgreFilteringLazy::setGroupConditions(const std::initializer_list<FilterVariant> &filtersList)
{
    mGroupConditions = SqlComposition::flatten(filtersList);
}

std::string PostgreFilteringLazy::orderbyString() const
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
            body = setDoubleQuoteForOrderType(arg);
        }
    }, mOrderConditions);

    if (body.empty()) {
        return {};
    }
    return " ORDER BY " + body + " ";
}

std::string PostgreFilteringLazy::limitString() const
{
    const auto parsed = SqlComposition::limit(mLimitConditions);
    if (!parsed.valid) {
        return {};
    }
    if(mLimitConditions.empty())
    {
        return {};
    }

    const auto &limits = parsed.values;

    if(limits.empty()){
        return {};
    }

    std::string retStr(" LIMIT ");
    retStr.append(limits[0].trim());
    if(limits.size()>1){
        retStr.append(" OFFSET "+limits[1].trim());
    }
    retStr.append(" ");

    return retStr;
}

std::string PostgreFilteringLazy::groupString() const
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
            body = SqlComposition::quoteIdentifier(arg, SqlComposition::Dialect::PostgreSQL, false, true, false, &ok);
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

PostgreFilteringLazy::PostgreFilteringLazy(const FilteringAbstractLazy &abstractLaz)
{
    *this = abstractLaz;
}

void PostgreFilteringLazy::operator=(const FilteringAbstractLazy &abstractLaz)
{
    copyStateFrom(abstractLaz);
}

std::string PostgreFilteringLazy::string_join(const std::string &delimiter, const std::vector<DbVariant> &container, QuoteFor setQuote) const
{
  size_t size = container.size();
  std::string output;
  for(size_t i = 0; i < size; ++i) {
        if (container[i].typeName() == "string" && container[i].trim().empty() &&
            !SqlComposition::containsNullByte(container[i].toString())) {
            continue;
        }
        std::string item;
        if(setQuote==GroupType){
            bool ok = true;
            item = SqlComposition::quoteIdentifier(
                container[i], SqlComposition::Dialect::PostgreSQL, false, true, false, &ok);
            if (!ok || item.empty()) {
                return {};
            }
        }
        else if(setQuote==OrderType){
            item = setDoubleQuoteForOrderType(container[i]);
            if (item.empty()) {
                return {};
            }
        }
        else if(setQuote==LimitType){
            item = container[i].toString();
        }
        else {
            item = container[i].toString();
        }
        if (!output.empty()) {
            output.append(delimiter);
        }
        output.append(item);
  }
  return output;
}

}
