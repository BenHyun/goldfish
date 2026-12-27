# ../../../lib/quirc with the flags of its library.json.
set(q "${CMAKE_CURRENT_LIST_DIR}/../../../lib/quirc/src")
idf_component_register(SRCS "${q}/decode.c" "${q}/identify.c" "${q}/quirc.c" "${q}/version_db.c"
                       INCLUDE_DIRS "${q}")
target_compile_definitions(${COMPONENT_LIB} PUBLIC QUIRC_MAX_REGIONS=254 QUIRC_FLOAT_TYPE=float QUIRC_USE_TGMATH)
target_compile_options(${COMPONENT_LIB} PRIVATE -fsingle-precision-constant)
