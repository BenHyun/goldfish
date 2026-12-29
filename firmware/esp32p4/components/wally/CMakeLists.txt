# libwally-core 1.6.1 (the commit ../../../platformio.ini pins), built from its
# amalgamation with the other targets' config: bitcoin only, small footprint.
set(fw "${CMAKE_CURRENT_LIST_DIR}/../../..")
set(w "${CMAKE_CURRENT_LIST_DIR}/libwally-core")
idf_component_register(
    SRCS "${fw}/lib/wally/wally_amalgamation.c"
    INCLUDE_DIRS "${w}/include"
    PRIV_INCLUDE_DIRS "${fw}/lib/wally/config" "${w}" "${w}/src" "${w}/src/ccan" "${w}/src/secp256k1/include")
target_compile_definitions(${COMPONENT_LIB} PUBLIC WALLY_ABI_NO_ELEMENTS PRIVATE BUILD_MINIMAL)
target_compile_options(${COMPONENT_LIB} PRIVATE -w)
