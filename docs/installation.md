# Installation

LazyOrm requires CMake 3.15 or later and a C++20 compiler and standard library
with ranges, `std::string::starts_with`, `std::string::ends_with` and floating-point
`std::from_chars`. The `lazyorm::lazyorm` target propagates C++20, the public
include directories and the `lazyvariant::lazyvariant` link dependency.
SQL generation requires no database driver or server.

## Build and install

```bash
git clone --recurse-submodules https://github.com/mmjvox/lazy-orm-cpp.git
cd lazy-orm-cpp
cmake -S . -B build -DCMAKE_INSTALL_PREFIX="$HOME/lazyorm"
cmake --build build
cmake --install build
```

For an existing clone, run `git submodule update --init --recursive` to get the
pinned dependency. A parent project can also supply the dependency target.
Otherwise LazyOrm first searches for an installed `lazyvariant` config package.

- **Bundled dependency.** If discovery fails, CMake builds the submodule.
  To select it explicitly, configure LazyOrm in a fresh build directory with
  `-DCMAKE_DISABLE_FIND_PACKAGE_lazyvariant=ON`. A full install runs both
  projects' install rules. Keep the two package directories together when
  moving the prefix. The LazyOrm config looks for its sibling `lazyvariant`
  config before loading the exported targets. Leave dependency discovery
  enabled when configuring the installed consumer.
- **External dependency.** Install `lazyvariant` first, then configure LazyOrm
  with `-Dlazyvariant_DIR=/path/to/lib/cmake/lazyvariant` or add its prefix to
  `CMAKE_PREFIX_PATH`. Installing LazyOrm leaves the external package in its
  own prefix. Make both packages discoverable when configuring the application.
  A missing required dependency fails configuration. With the pinned
  `lazyvariant` 1.3.1 standalone build, explicitly setting
  `-DCMAKE_INSTALL_INCLUDEDIR=include` avoids an incorrect `/LazyVariant`
  export. LazyOrm also handles that exact export using the include directory
  validated by the dependency config.

For shared libraries on Linux, add `-DBUILD_SHARED_LIBS=ON`. With a
multi-configuration generator such as Ninja Multi-Config, use the same
configuration for both commands, for example `cmake --build build --config Release`
and `cmake --install build --config Release`.

## Use the source tree

```cmake
cmake_minimum_required(VERSION 3.15)
project(MyProject LANGUAGES CXX)
add_subdirectory(path/to/lazy-orm-cpp)
add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE lazyorm::lazyorm)
```

The original `lazyorm` target remains available in the source build. For a
source directory outside your project, supply a binary directory as the second
argument to `add_subdirectory`, for example `add_subdirectory("${ORM_SOURCE}" orm)`.

## Use an installed package

```cmake
cmake_minimum_required(VERSION 3.15)
project(MyProject LANGUAGES CXX)
find_package(lazyorm CONFIG REQUIRED)
add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE lazyorm::lazyorm)
```

For a version check use `find_package(lazyorm 1.2 CONFIG REQUIRED)`. The
installed version must have the same major version and be at least the requested
version. Version 1.2.0 satisfies 1.0, 1.1, and 1.2, and rejects 1.3 and 2.0.

Use this `main.cpp` to verify public headers and linking.

```cpp
#include <LazyOrm.h>
#include <Result.h>

int main() {
    LazyOrm::Result rows;
    LazyOrm::MariadbLazy query("items", LazyOrm::SELECT);
    query << "id";
    return rows.hasError() || query.queryString().empty();
}
```

From the application directory, configure and build with the installed prefix.

```bash
cmake -S . -B build -DCMAKE_PREFIX_PATH="$HOME/lazyorm"
cmake --build build
```

For separate installations, use a quoted CMake list such as
`-DCMAKE_PREFIX_PATH="$HOME/lazyorm;$HOME/lazyvariant"`.

## Custom installation paths

`GNUInstallDirs` controls the locations relative to `CMAKE_INSTALL_PREFIX`.
Headers go under `${CMAKE_INSTALL_INCLUDEDIR}/LazyOrm`, archives and shared
libraries under `${CMAKE_INSTALL_LIBDIR}`, and runtime binaries under
`${CMAKE_INSTALL_BINDIR}`. Package files go under `${CMAKE_INSTALL_LIBDIR}/cmake/lazyorm`.

Use relative paths for relocatable installations. If the library directory is
outside CMake's usual search paths, point `lazyorm_DIR` directly at its config.

```bash
cmake -S . -B custom -DCMAKE_INSTALL_PREFIX="$HOME/lazyorm" \
  -DCMAKE_INSTALL_LIBDIR=custom/lib -DCMAKE_INSTALL_INCLUDEDIR=custom/headers
cmake --build custom
cmake --install custom
cmake -S /path/to/app -B app-build -Dlazyorm_DIR="$HOME/lazyorm/custom/lib/cmake/lazyorm"
```

## Tests

`orm_tests` defaults to `OFF`. Enable it to build the Catch2 tests. Native
builds with the submodule present also exercise standalone package consumers.

```bash
cmake -S . -B build-tests -Dorm_tests=ON
cmake --build build-tests
(cd build-tests && ctest --output-on-failure)
```

### Optional coverage instrumentation (`LAZYORM_COVERAGE`)

`LAZYORM_COVERAGE` is `OFF` by default and is not part of normal builds. When
enabled, it adds `--coverage` to the `lazyorm` library target and (when
`orm_tests=ON`) to the Catch2 test executables.

- **Compiler requirement:** GCC or Clang (`CMAKE_CXX_COMPILER_ID` matching
  `GNU` or `Clang`). Other compilers fail CMake configuration.
- **Configure, build, and run:**

```bash
cmake -S . -B build-cov -Dorm_tests=ON -DLAZYORM_COVERAGE=ON
cmake --build build-cov
(cd build-cov && ctest --output-on-failure)
```

- **Generated output:** Compiling with `--coverage` emits `.gcno` files in the
  build directory under each target's object directory (such as
  `build-cov/CMakeFiles/lazyorm.dir/src/` and `build-cov/tests/`), and running
  the instrumented tests writes `.gcda` execution-count files alongside them.
- **Reporting tools and limitations:** The project does not require `lcov` or
  `gcovr`. You can inspect line/execution counts with `gcov` (or `llvm-cov gcov`
  for Clang) or optional third-party tools. `--coverage` records line execution
  counts; do not treat aggregated inline-header coverage figures (including
  test framework and standard-library headers) as authoritative or assume
  branch coverage.
