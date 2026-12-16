cmake_minimum_required(VERSION 3.15)

function(run)
    execute_process(COMMAND ${ARGV} RESULT_VARIABLE status)
    if(NOT status EQUAL 0)
        message(FATAL_ERROR "Failed: ${ARGV}")
    endif()
endfunction()

set(configure "${CMAKE_COMMAND}" -G "${GENERATOR}"
    "-DCMAKE_CXX_COMPILER=${COMPILER}")
if(SHARED_LIBS)
    list(APPEND configure "-DBUILD_SHARED_LIBS=ON")
endif()
if(PLATFORM)
    list(APPEND configure -A "${PLATFORM}")
endif()
if(TOOLSET)
    list(APPEND configure -T "${TOOLSET}")
endif()
if(CONFIG)
    list(APPEND configure "-DCMAKE_BUILD_TYPE=${CONFIG}")
    set(build_config --config "${CONFIG}")
    set(test_config -C "${CONFIG}")
endif()

function(build_and_run dir)
    run("${CMAKE_COMMAND}" --build "${dir}" ${build_config} --parallel 4)
    run("${CMAKE_COMMAND}" -E chdir "${dir}" "${CMAKE_CTEST_COMMAND}" ${test_config} --output-on-failure)
endfunction()

# Each run starts without cached package locations or stale installed headers.
set(consumer ${configure} -S "${CMAKE_CURRENT_LIST_DIR}")
file(REMOVE_RECURSE "${WORK}")
run(${consumer} -B "${WORK}/source" "-DORM_SOURCE=${SOURCE}"
    -DCMAKE_DISABLE_FIND_PACKAGE_lazyvariant=ON "-DCMAKE_INSTALL_PREFIX=${WORK}/stage"
    -DCMAKE_INSTALL_LIBDIR=custom/lib -DCMAKE_INSTALL_INCLUDEDIR=custom/headers)
build_and_run("${WORK}/source")
run("${CMAKE_COMMAND}" --install "${WORK}/source" ${build_config})
file(RENAME "${WORK}/stage" "${WORK}/moved")
set(bundled "-DORM_CONFIG=${WORK}/moved/custom/lib/cmake/lazyorm")
run(${consumer} -B "${WORK}/installed" ${bundled} -DREQUEST=1.1)
build_and_run("${WORK}/installed")

execute_process(COMMAND ${consumer} -B "${WORK}/incompatible" ${bundled} -DREQUEST=2.0
    RESULT_VARIABLE status ERROR_VARIABLE diagnostic)
if(status EQUAL 0 OR NOT diagnostic MATCHES "lazyormConfig.cmake")
    message(FATAL_ERROR "Expected version rejection: ${diagnostic}")
endif()

# A standalone lazyvariant install exercises its own default include layout.
function(install_package name src)
    run(${configure} -S "${src}" -B "${WORK}/${name}-build" ${ARGN}
        "-DCMAKE_INSTALL_PREFIX=${WORK}/${name}" -DCMAKE_INSTALL_LIBDIR=lib)
    run("${CMAKE_COMMAND}" --build "${WORK}/${name}-build" ${build_config} --parallel 4 --target install)
endfunction()

install_package(dependency "${SOURCE}/lazy-variant")
set(dependency "-Dlazyvariant_DIR=${WORK}/dependency/lib/cmake/lazyvariant")
install_package(orm "${SOURCE}" ${dependency})
if(EXISTS "${WORK}/orm/lib/cmake/lazyvariant")
    message(FATAL_ERROR "External dependency was installed twice")
endif()
run(${consumer} -B "${WORK}/external" "-DORM_CONFIG=${WORK}/orm/lib/cmake/lazyorm" ${dependency})
build_and_run("${WORK}/external")
