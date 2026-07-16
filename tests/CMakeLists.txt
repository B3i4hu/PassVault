# Tests

find_package(GTest CONFIG REQUIRED)

add_executable(test_crypto test_crypto.cpp)
target_link_libraries(test_crypto PRIVATE passvault_core GTest::gtest GTest::gtest_main)
add_test(NAME test_crypto COMMAND test_crypto)

add_executable(test_block_file test_block_file.cpp)
target_link_libraries(test_block_file PRIVATE passvault_storage GTest::gtest GTest::gtest_main)
add_test(NAME test_block_file COMMAND test_block_file)

add_executable(test_vault test_vault.cpp)
target_link_libraries(test_vault PRIVATE passvault_core passvault_storage passvault_util GTest::gtest GTest::gtest_main)
add_test(NAME test_vault COMMAND test_vault)
