# cf_core: the protocol, crypto and clock maths of the door display, with no ESP-IDF API other than mbedtls.
# The same sources build on a PC for test/host (see test/host/CMakeLists.txt).
set(CF_CORE_SRCS
    "src/cf_bytes.c"
    "src/cf_code.c"
    "src/cf_frame.c"
    "src/cf_hpke.c"
    "src/cf_msg.c"
    "src/cf_provision.c"
    "src/cf_record.c"
    "src/cf_time.c")

idf_component_register(SRCS ${CF_CORE_SRCS}
                       INCLUDE_DIRS "include"
                       PRIV_REQUIRES mbedtls)

target_compile_options(${COMPONENT_LIB} PRIVATE -Wall -Wextra -Wshadow -Wstrict-prototypes)
