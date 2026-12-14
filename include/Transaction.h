#ifndef TRANSACTION_H
#define TRANSACTION_H

#include "LazyOrm.h"
#include <string>
#include <vector>

namespace LazyOrm {

// SQL generation only. The caller owns execution, connection use, and rollback.
class Transaction
{
protected:
    std::vector<LazyOrm> mQueries;

public:
    Transaction();
    Transaction &operator=(const Transaction &other);
    virtual ~Transaction() = default;
    Transaction(const std::initializer_list<LazyOrm> queries);
    void append(const LazyOrm query);
    virtual std::string queryString() const = 0 ;
    virtual std::string queryStringWithoutBegining() const = 0;
    // Compatibility alias for queryString(); preserves all SQL whitespace.
    std::string query_with_trim_consecutive_spaces();
    std::vector<LazyOrm> queries() const;
};

}

#endif // TRANSACTION_H
