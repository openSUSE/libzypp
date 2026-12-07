
# to find the KeyRingTest receiver
INCLUDE_DIRECTORIES( ${LIBZYPP_SOURCE_DIR}/tests/zypp )

ADD_TESTS(
  Blacklisted
  IdString
  LookupAttr
  Pool
  Queue
  Map
  Solvable
  SolvableSpec
  SolvParsing
  SplitIdent
  WhatObsoletes
  WhatProvides
)

# bsc#1290573: The use-after-free SplitIdent_test checks for is only
# detectable by memcheck. Run it under valgrind too, if available.
FIND_PROGRAM( VALGRIND_EXECUTABLE valgrind )
IF ( VALGRIND_EXECUTABLE )
  ADD_TEST( NAME SplitIdent_valgrind_test
            COMMAND ${VALGRIND_EXECUTABLE} -q --error-exitcode=1 $<TARGET_FILE:SplitIdent_test> --catch_system_errors=no )
ENDIF()
