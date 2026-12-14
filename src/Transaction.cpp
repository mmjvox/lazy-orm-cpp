#include "Transaction.h"

namespace LazyOrm {

Transaction::Transaction(){}

Transaction &Transaction::operator=(const Transaction &other)
{
    if (this != &other) {
        auto queries = other.mQueries;
        mQueries.swap(queries);
    }
    return *this;
}

Transaction::Transaction(const std::initializer_list<LazyOrm> queries)
{
    for(const auto &query : queries)
    {
        append(query);
    }
}

void Transaction::append(const LazyOrm query)
{
    mQueries.push_back(query);
}

std::string Transaction::query_with_trim_consecutive_spaces()
{
    // Retain the legacy entry point without rewriting SQL literals or comments.
    return queryString();
}

std::vector<LazyOrm> Transaction::queries() const
{
    return mQueries;
}

}
