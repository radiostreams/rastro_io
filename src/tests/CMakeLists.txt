## Cross-format round-trip test over the committed `test_data/` subset.
##
## Reads the real SKA-Low MSv2 subset with the library reader, streams it into
## each supported format with the library writer, reads the result back and
## compares geometry, metadata and every visibility sample against the origin.
## One CTest entry is registered per output format.
add_executable(rastro_format_roundtrip_test format_roundtrip_test.cpp)

target_include_directories(rastro_format_roundtrip_test
  PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_compile_options(rastro_format_roundtrip_test PRIVATE ${RASTRO_COMMON_FLAGS})

target_link_libraries(rastro_format_roundtrip_test
  PRIVATE
    rastro_msv2
    rastro_msv4
    rastro_uvh5
)

target_compile_definitions(rastro_format_roundtrip_test
  PRIVATE
    RASTRO_TEST_DATA_DIR="${CMAKE_SOURCE_DIR}/test_data"
)

add_test(NAME rastro_roundtrip_msv2 COMMAND rastro_format_roundtrip_test msv2)
add_test(NAME rastro_roundtrip_msv4 COMMAND rastro_format_roundtrip_test msv4)
add_test(NAME rastro_roundtrip_uvh5 COMMAND rastro_format_roundtrip_test uvh5)
