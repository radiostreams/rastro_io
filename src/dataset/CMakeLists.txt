## Facade library: format detection and construction of the reader variant.
##
## It is the only target that links every format library at once, so that the
## format libraries can keep depending solely on the format-independent
## `rastro_meas` core without a cycle.
add_library(rastro_dataset
  open.cpp
)

target_include_directories(rastro_dataset
  PUBLIC
    ${CMAKE_SOURCE_DIR}/include
  PRIVATE
    ${CMAKE_SOURCE_DIR}/src
)

target_compile_options(rastro_dataset PRIVATE ${RASTRO_COMMON_FLAGS})

target_link_libraries(rastro_dataset
  PUBLIC
    rastro_msv2
    rastro_msv4
    rastro_uvh5
)
