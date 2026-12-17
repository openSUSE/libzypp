ADD_SUBDIRECTORY( yum )
ADD_SUBDIRECTORY( susetags )

# to find the KeyRingTest receiver
INCLUDE_DIRECTORIES( ${LIBZYPP_SOURCE_DIR}/tests/zypp )

ADD_TESTS(
  DUdata
  ExtendedMetadata
  PluginServices
  PluginSigcheck
  RepoLicense
  RepoSigcheck
  RepoVariables
)

IF( NOT DISABLE_MEDIABACKEND_TESTS )
ADD_TESTS(
  MirrorList
)
ENDIF()

# The plugin executed by PluginSigcheck_test (a binary, so the test needs no shell on the host)
ADD_EXECUTABLE( sigcheck-testplugin SigcheckTestPlugin.cc )
TARGET_LINK_LIBRARIES( sigcheck-testplugin PUBLIC zypp_exe_compiler_flags zypp-allsym )
ADD_DEPENDENCIES( PluginSigcheck_test sigcheck-testplugin )
TARGET_COMPILE_DEFINITIONS( PluginSigcheck_test PRIVATE SIGCHECK_TESTPLUGIN="$<TARGET_FILE:sigcheck-testplugin>" )
