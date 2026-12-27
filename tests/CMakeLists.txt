include(FetchContent)
FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/release-1.12.1.zip
)
# For Windows: prevent overriding the parent project's compiler/linker settings
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

set(NGSPICE_TEST_LIBRARY_PATH "" CACHE FILEPATH "The ngspice shared library for the tests. By default, the one that the system finds.")

find_package(Eigen3 REQUIRED NO_MODULE)
find_package(fmt REQUIRED)
find_package(spdlog REQUIRED)

add_executable(NgspiceTests
    Ngspice_test.cpp
    ${PROJECT_SOURCE_DIR}/src/LoggerInstance.cpp
)
target_include_directories(NgspiceTests PRIVATE ${PROJECT_SOURCE_DIR}/src ${PySysLinkBase_INCLUDE_DIRS})
target_compile_definitions(NgspiceTests PRIVATE
    NGSPICE_LIBRARY_PATH="${NGSPICE_TEST_LIBRARY_PATH}"
    NETLISTS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/netlists"
    LIBRARY_WITHOUT_NGSPICE="$<TARGET_FILE:BlockTypeSupportsNgspiceSupport>"
)
target_link_libraries(NgspiceTests PRIVATE
    PySysLinkBase::PySysLinkBase gtest_main spdlog::spdlog_header_only Eigen3::Eigen yaml-cpp fmt::fmt ${CMAKE_DL_LIBS})
add_dependencies(NgspiceTests BlockTypeSupportsNgspiceSupport)

include(GoogleTest)
gtest_discover_tests(NgspiceTests PROPERTIES TIMEOUT 60)

find_package(Python3 COMPONENTS Interpreter)
execute_process(COMMAND ${Python3_EXECUTABLE} -c "import pytest, pysyslink_toolkit" RESULT_VARIABLE PYTHON_TESTS_ERROR ERROR_QUIET)
if(PYTHON_TESTS_ERROR EQUAL 0)
    add_test(NAME toolkit_plugin COMMAND ${Python3_EXECUTABLE} -m pytest -q -p no:cacheprovider ${CMAKE_CURRENT_SOURCE_DIR})
    set_tests_properties(toolkit_plugin PROPERTIES ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1")
else()
    message(STATUS "The tests of the toolkit plugin will not run, they need the Python packages pytest and pysyslink_toolkit")
endif()
