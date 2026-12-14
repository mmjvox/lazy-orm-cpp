#ifndef LAZYTRANSACTION_H
#define LAZYTRANSACTION_H

#include "Transaction.h"


namespace LazyOrm {

class LazyTransaction : public Transaction
{
public:

    enum DBMS_TYPE : unsigned int
    {
        Postgres=0,
        MariaDB,
        Sqlite3
    };

    LazyTransaction();
    LazyTransaction(const std::initializer_list<LazyOrm> queries);

    std::string queryString(const DBMS_TYPE &dbms) const;
    std::string queryStringWithoutBegining(const DBMS_TYPE &dbms) const;
    // Compatibility alias for queryString(dbms); preserves all SQL whitespace.
    std::string query_with_trim_consecutive_spaces(const DBMS_TYPE &dbms) const;

    // Transaction interface
public:
    std::string queryString() const;
    std::string queryStringWithoutBegining() const;
};

}

#endif // LAZYTRANSACTION_H
