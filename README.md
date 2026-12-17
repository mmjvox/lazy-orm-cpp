
> **Scope and Limitations:** LazyOrm generates SQL strings and parameterized
> queries (`ParameterizedQuery`), but does not execute queries, manage database
> connections, or perform automatic transaction rollback; execution and error
> handling are the caller's responsibility. ABI stability across releases is not
> guaranteed, so consumers should rebuild against updated headers and libraries
> (see the [public API inventory and compatibility notes](docs/public-contract.md)).
> Raw SQL escape hatches (`RAW_QUERY`, 1-element `WhereFilter`/`HavingFilter`,
> `[func]`, `[no']`/`[no`]`, and arithmetic `LIMIT` expressions) require trusted
> input. The automated test suite verifies SQL generation and CMake package
> consumption without running live database integration tests.

<p align="center">
  <img src="https://img.shields.io/badge/C++-20-blue?logo=c%2B%2B" alt="C++20"/>
  <img src="https://img.shields.io/badge/License-MIT-green" alt="License"/>
  <img src="https://img.shields.io/badge/CMake-3.15+-blue?logo=cmake" alt="CMake"/>
</p>

<h1 align="center">LazyOrm-CPP</h1>
<p align="center">A lazy ORM for C++ that makes SQL query building simple and elegant.</p>

<p align="center">
  <a href="#features">Features</a> •
  <a href="#quick-start">Quick Start</a> •
  <a href="#installation">Installation</a> •
  <a href="#examples">Examples</a> •
  <a href="#documentation">Documentation</a>
</p>

---

## Features

- **Simple API**: Build SQL queries with intuitive operator syntax
- **Multi-Database**: Support for MariaDB/MySQL, PostgreSQL, and SQLite
- **CRUD Operations**: INSERT, SELECT, UPDATE, DELETE with ease
- **Advanced Filters**: WHERE, ORDER BY, GROUP BY, LIMIT, HAVING
- **Bulk Operations**: Efficient bulk insert and update
- **Transactions**: SQL generation for MariaDB, PostgreSQL, and SQLite transactions
- **Type-Safe**: Strong typing with DbVariant for multiple data types
- **Parameterized Queries**: PostgreSQL `$1` and MariaDB/SQLite `?` placeholders with typed parameters
- **C++20**: Modern C++ features and best practices

---

## Quick Start

```cpp
#include "MariadbLazy.h"
#include <iostream>

int main() {
    LazyOrm::MariadbLazy lazyOrm;
    lazyOrm[LazyOrm::INSERT] = "users";
    lazyOrm["name"] = "John Doe";
    lazyOrm["email"] = "john@example.com";
    lazyOrm["age"] = 30;

    std::cout << lazyOrm.query_with_trim_consecutive_spaces() << std::endl;
    // Output: INSERT INTO users (`age`,`email`,`name`) VALUES ('30','john@example.com','John Doe') ;

    return 0;
}
```

### Parameterized Queries

```cpp
#include "PostgreLazy.h"

LazyOrm::PostgreLazy query;
query[LazyOrm::SELECT] = "users";
query << "id" << "name";
query[LazyOrm::WHERE] = {{"id", ">=", 18}};
query[LazyOrm::LIMIT] = {{20, 0}};

auto parameterized = query.buildParameterized();
// parameterized.sql: SELECT "id","name" FROM users WHERE ("id" >= $1) LIMIT $2 OFFSET $3 ;
// parameterized.params: typed DbVariant values {18, 20, 0}
```

The legacy `queryString()` API remains available. Use `buildParameterized()` when passing values separately to a database client.

Check for empty SQL to detect generation failure. A successful query may have no
parameters. The returned SQL and parameters own their data. Changing the query
type keeps previously configured properties and filters. Assign a fresh builder
to reset them. See [state and lifetime rules](docs/api.md#query-generation).

---

## Installation

### Requirements

- CMake 3.15 or higher
- A C++20 compiler and standard library with ranges and floating-point `std::from_chars`

### Build from Source

```bash
git clone --recurse-submodules https://github.com/mmjvox/lazy-orm-cpp.git
cd lazy-orm-cpp
cmake -S . -B build -DCMAKE_INSTALL_PREFIX="$HOME/lazyorm"
cmake --build build
cmake --install build
```

### Use in Your Project

Use the source tree directly with an existing application target.

```cmake
add_subdirectory(path/to/lazy-orm-cpp)
target_link_libraries(your_app PRIVATE lazyorm::lazyorm)
```

For an installation, configure your application with `-DCMAKE_PREFIX_PATH="$HOME/lazyorm"` and use the same target.

```cmake
find_package(lazyorm 1.2 CONFIG REQUIRED)
target_link_libraries(your_app PRIVATE lazyorm::lazyorm)
```

The target supplies C++20, headers and `lazyvariant`. CMake prefers an installed
`lazyvariant` package. In that case, make its prefix available to consumers too.
The bundled fallback installs both packages together. See the
[installation guide](docs/installation.md) for custom layouts and dependency selection.

---

## Examples

### SELECT with WHERE

```cpp
LazyOrm::MariadbLazy lazyOrm;
lazyOrm[LazyOrm::SELECT] = "users";
lazyOrm << "name" << "email" << "age";
lazyOrm[LazyOrm::WHERE] = {{"age", ">=", "18"}};
lazyOrm[LazyOrm::ORDERBY_DESC] = {{"created_at"}};
lazyOrm[LazyOrm::LIMIT] = "0,10";
```

### UPDATE with Conditions

```cpp
LazyOrm::MariadbLazy lazyOrm;
lazyOrm[LazyOrm::UPDATE] = "users";
lazyOrm["name"] = "John Doe";
lazyOrm["email"] = "newemail@example.com";
lazyOrm[LazyOrm::WHERE] = {{"id", "=", "1"}};
```

### DELETE with Filter

```cpp
LazyOrm::MariadbLazy lazyOrm;
lazyOrm[LazyOrm::DELETE] = "users";
lazyOrm[LazyOrm::WHERE] = {{"active", false}};
```

### Bulk INSERT

```cpp
LazyOrm::MariadbLazy lazyOrm;
lazyOrm[LazyOrm::BULK_INSERT] = "users";
lazyOrm.setProperties({
    {{"name", "John"}, {"email", "john@example.com"}, {"age", 30}},
    {{"name", "Jane"}, {"email", "jane@example.com"}, {"age", 25}},
    {{"name", "Bob"}, {"email", "bob@example.com"}, {"age", 35}}
});
```

### Transaction

```cpp
#include "TransactionMariadb.h"

LazyOrm::MariadbLazy q1, q2;
q1[LazyOrm::INSERT] = "users";
q1["name"] = "John";

q2[LazyOrm::INSERT] = "logs";
q2["action"] = "user_created";

LazyOrm::TransactionMariadb transaction({q1, q2});
std::string sql = transaction.queryString();
// SQL: START TRANSACTION; INSERT ... ; INSERT ... ; COMMIT;
```

Transaction classes generate SQL; they do not execute it or detect execution failures.
Execute the generated SQL on the same appropriate database connection. The caller
must detect failures and issue rollback as needed. An empty transaction generates
its backend's BEGIN and COMMIT statements. `queryStringWithoutBegining()` returns
only the contained statements. The legacy `query_with_trim_consecutive_spaces()`
method is an alias for `queryString()` and preserves SQL whitespace.
If any child fails generation, both transaction renderers return empty SQL.

### Complex WHERE

```cpp
LazyOrm::MariadbLazy lazyOrm;
lazyOrm[LazyOrm::SELECT] = "users";
lazyOrm << "name" << "age";

lazyOrm[LazyOrm::WHERE] = {
    {
        {"name", "like", "John%"},
        {"OR"},
        {"name", "like", "Jane%"}
    },
    {"AND"},
    {"age", "between", "18", "AND", "65"}
};
```

---

## Database Support

| Database | Class | Example |
|----------|-------|---------|
| MariaDB/MySQL | `MariadbLazy` | `LazyOrm::MariadbLazy` |
| PostgreSQL | `PostgreLazy` | `LazyOrm::PostgreLazy` |
| SQLite | `SqliteLazy` | `LazyOrm::SqliteLazy` |

---

## Documentation

- [Installation Guide](docs/installation.md)
- [Quick Start](docs/quick-start.md)
- [Use Cases](docs/usecases.md)
- [API Reference](docs/api.md)
- [Public API Contract](docs/public-contract.md)

---

## License

Licensed under the [MIT License](LICENSE).

---

## Author

**mmjvox** - [GitHub](https://github.com/mmjvox)
