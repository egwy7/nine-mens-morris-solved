function(morris_test name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE morris_core)
  add_test(NAME ${name} COMMAND ${name})
endfunction()

morris_test(test_board)
morris_test(test_movegen)
morris_test(test_reference)
