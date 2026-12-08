# Game-logic unit tests that need no game files.
add_executable(pre2-password-test password_test.cpp)
target_link_libraries(pre2-password-test PRIVATE pre2-game)
pre2_warnings(pre2-password-test)
add_test(NAME game_password COMMAND pre2-password-test)

add_executable(pre2-tables-agree-test tables_agree_test.cpp)
target_link_libraries(pre2-tables-agree-test PRIVATE pre2-game)
pre2_warnings(pre2-tables-agree-test)
add_test(NAME game_tables_agree COMMAND pre2-tables-agree-test)
