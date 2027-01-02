add_library(BlockTypeSupportsNgspiceSupport SHARED
    RegisterBlockFactories.cpp
    )


set(CMAKE_POSITION_INDEPENDENT_CODE ON)


find_package(Eigen3 REQUIRED NO_MODULE)

# -------------------------------------------------------------------
# Filesystem
# -------------------------------------------------------------------

# only if GCC version is 8 or lower, we need to link with stdc++fs for filesystem support

IF (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    EXECUTE_PROCESS(
        COMMAND ${CMAKE_CXX_COMPILER} -dumpversion
        OUTPUT_VARIABLE GCC_VERSION
    )
    if (GCC_VERSION VERSION_LESS 9)
        target_link_libraries(BlockTypeSupportsNgspiceSupport PRIVATE stdc++fs)
    endif()
endif()

# Include directories for header files
target_include_directories(BlockTypeSupportsNgspiceSupport PUBLIC ${PySysLinkBase_INCLUDE_DIRS})




target_link_libraries(BlockTypeSupportsNgspiceSupport
    PRIVATE
        PySysLinkBase::PySysLinkBase
        Eigen3::Eigen
        ${CMAKE_DL_LIBS}
)

pysyslink_link_yaml_cpp(BlockTypeSupportsNgspiceSupport)

# The log messages
pysyslink_link_logging(BlockTypeSupportsNgspiceSupport)

set_target_properties(BlockTypeSupportsNgspiceSupport PROPERTIES 
    POSITION_INDEPENDENT_CODE ON
    VERSION ${PROJECT_VERSION}
    IMPORTED_LOCATION "${CMAKE_INSTALL_PREFIX}${INSTALLED_DYNAMIC_LIB_NAME}.so"
    OUTPUT_NAME "${INSTALLED_DYNAMIC_LIB_NAME}"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
)

target_include_directories(BlockTypeSupportsNgspiceSupport
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>  # Include path for the build tree
        $<INSTALL_INTERFACE:include>                   # Include path for the installed tree
)

pysyslink_set_link_options(BlockTypeSupportsNgspiceSupport)
