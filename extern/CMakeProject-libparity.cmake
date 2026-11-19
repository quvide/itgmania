set(LIBPARITY_CPP_DIR "${SM_EXTERN_DIR}/libparity/ports/cpp"
    CACHE PATH "Directory of libparity's C++ port (its CMakeLists.txt)")
set(LIBPARITY_BUILD_CONFORM OFF CACHE BOOL "" FORCE)

# libparity sets -ffp-contract=off on its own target; its results depend on it.
add_subdirectory("${LIBPARITY_CPP_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/libparity")

set_property(TARGET "parity" PROPERTY FOLDER "External Libraries")
disable_project_warnings("parity")
