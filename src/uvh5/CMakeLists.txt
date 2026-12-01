## Reusable library with the UVH5 (HDF5) reading and writing logic.
##
## The reader/writer use HighFive on top of HDF5 and reuse the shared
## format-independent property API (rastro_meas). The UVH5 compression pipeline
## (zlib/deflate, shuffle, LZF) is configured through `Uvh5WriterOptions`.
add_library(rastro_uvh5
  measurement_set.cpp
  uvh5_io.cpp
  uvh5_reader.cpp
  uvh5_writer.cpp
)

target_include_directories(rastro_uvh5
  PUBLIC
    ${CMAKE_SOURCE_DIR}/src
)

target_compile_options(rastro_uvh5 PRIVATE ${RASTRO_COMMON_FLAGS})

target_link_libraries(rastro_uvh5
  PUBLIC
    rastro_meas
    HighFive::HighFive
    HDF5::HDF5
)

## Self-contained UVH5 writer/reader round-trip test, including compression.
add_executable(rastro_uvh5_roundtrip_test tests/uvh5_roundtrip_test.cpp)
target_link_libraries(rastro_uvh5_roundtrip_test PRIVATE rastro_uvh5)
target_compile_options(rastro_uvh5_roundtrip_test PRIVATE ${RASTRO_COMMON_FLAGS})
add_test(NAME rastro_uvh5_roundtrip COMMAND rastro_uvh5_roundtrip_test)
