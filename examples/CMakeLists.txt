## Small, self-contained examples demonstrating the dataset API.
##
## They are built as part of the project so that they stay compilable, but they
## are not installed. Each example is exercised by a smoke test on the committed
## test data.
add_executable(rastro_example_inspect
  inspect.cpp
)
target_link_libraries(rastro_example_inspect
  PRIVATE
    rastro_dataset
    rastro_fmt
)
target_compile_options(rastro_example_inspect PRIVATE ${RASTRO_COMMON_FLAGS})

add_executable(rastro_example_convert
  convert.cpp
)
target_link_libraries(rastro_example_convert
  PRIVATE
    rastro_dataset
    rastro_fmt
)
target_compile_options(rastro_example_convert PRIVATE ${RASTRO_COMMON_FLAGS})

## Smoke tests over the committed real-data subset.
set(rastro_example_data "${CMAKE_SOURCE_DIR}/test_data/ska_low_visibility_subset.ms")

add_test(NAME rastro_example_inspect COMMAND rastro_example_inspect "${rastro_example_data}")

# The conversion writes a UVH5 file; remove it first so the test can be re-run.
set(rastro_example_convert_output "${CMAKE_CURRENT_BINARY_DIR}/rastro_example_convert.uvh5")
add_test(NAME rastro_example_convert_clean COMMAND ${CMAKE_COMMAND} -E rm -rf "${rastro_example_convert_output}")
set_tests_properties(rastro_example_convert_clean PROPERTIES FIXTURES_SETUP rastro_example_convert_output)
add_test(
  NAME rastro_example_convert
  COMMAND rastro_example_convert "${rastro_example_data}" "${rastro_example_convert_output}" uvh5
)
set_tests_properties(rastro_example_convert PROPERTIES FIXTURES_REQUIRED rastro_example_convert_output)
