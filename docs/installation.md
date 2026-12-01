# Installation

This guide explains how to install and build LazyOrm-CPP in your project.

## Requirements

- **CMake**: Version 3.15 or higher

- **C++ Compiler**: A compiler supporting C++20 mode together with a standard
-  library implementing the features used by LazyOrm-CPP and its `lazyvariant`
-  dependency, including `std::string::starts_with()`,
-  `std::string::ends_with()`, and `std::ranges::find_if_not()`.
-  Floating-point `std::from_chars()` support is also required.
-  Compiler version alone does not establish compatibility.

  - GCC 12.0+
  - Clang 19.0+
  - MSVC 19.28+

## Installation Methods

### CMake

#### Building from Source

1. Clone the repository:
```bash
git clone https://github.com/mmjvox/lazy-orm-cpp.git
cd lazy-orm-cpp
```

2. Create a build directory:
```bash
mkdir build
cd build
```

3. Configure with CMake:
```bash
cmake ..
```

4. Build the library:
```bash
cmake --build .
```

5. Install (optional):
```bash
cmake --install .
```

#### Using an installed lazyvariant

If you installed `lazyvariant` into a custom prefix (for example `/home/mmjvox/dev-libs/install`), point CMake at its package config directory when configuring LazyOrm-CPP:

```bash
cmake -S . -B build -Dlazyvariant_DIR=/home/mmjvox/dev-libs/install/lib/cmake/lazyvariant
```

You can also add the prefix to `CMAKE_PREFIX_PATH` or set the `lazyvariant_ROOT` environment variable. When no installed package is found, the build automatically falls back to the bundled submodule (if present).

#### Using in Your CMake Project

Add LazyOrm-CPP to your CMake project using `add_subdirectory`:

```cmake
cmake_minimum_required(VERSION 3.15)
project(MyProject)

# Add LazyOrm-CPP
add_subdirectory(path/to/lazy-orm-cpp)

# Link to your target
add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE lazyorm)
```

Or use CMake's `find_package` after installation:

```cmake
find_package(lazyorm REQUIRED)
add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE lazyorm::lazyorm)
```


## Build Options

The following CMake options are available:

| Option | Default | Description |
|--------|---------|-------------|
| `orm_tests` | `OFF` | Build the LazyOrm-CPP Catch2 suite |

To build tests:

```bash
cmake -Dorm_tests=ON ..
cmake --build .
```

## Including Headers

After installation, include LazyOrm-CPP headers in your code:

```cpp
#include "LazyOrm.h"
#include "MariadbLazy.h"
#include "PostgreLazy.h"
#include "SqliteLazy.h"
```

## Database Drivers

LazyOrm-CPP is a query builder and does not include database drivers.
Query builder of LazyOrm-CPP supports:

- **MariaDB/MySQL**
- **PostgreSQL**
- **SQLite**


## Installation Paths

By default, LazyOrm-CPP installs to:

- **Headers**: `/usr/local/include/LazyOrm/`
- **Library**: `/usr/local/lib/`
- **CMake config**: `/usr/local/lib/cmake/lazyorm/`

To customize installation paths:

```bash
cmake -DCMAKE_INSTALL_PREFIX=/custom/path ..
```

## Verifying Installation

To verify your installation, compile a simple test program:

```cpp
#include <iostream>
#include "LazyOrm.h"

int main() {
    LazyOrm::LazyOrm lazyOrm;
    std::cout << "LazyOrm-CPP installed successfully!" << std::endl;
    return 0;
}
```

Compile:
```bash
g++ -std=c++20 test.cpp -o test -I/usr/local/include/LazyOrm -I/usr/local/include/LazyVariant -L/usr/local/lib -llazyorm -llazyvariant
```

## Troubleshooting

### CMake Version Error

If you encounter a CMake version error, upgrade your CMake:
```bash
# Ubuntu/Debian
sudo apt-get install --only-upgrade cmake

# macOS with Homebrew
brew upgrade cmake
```

### C++20 Support

Ensure your compiler supports C++20:
```bash
g++ --version  # Should be 9.0+
clang++ --version  # Should be 10.0+
```

### Linking Errors

If you encounter linking errors, verify the library path is in your linker search path:
```bash
export LD_LIBRARY_PATH=/usr/local/lib:$LD_LIBRARY_PATH
```

Or add the path to `/etc/ld.so.conf.d/` and run `sudo ldconfig`.
