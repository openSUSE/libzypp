#include <string>

#include <boost/test/unit_test.hpp>

#include <zypp/target/rpm/RpmDbOutput.h>

using zypp::target::rpm::detail::RunPosttransOutputParser;
using Result = RunPosttransOutputParser::Result;

BOOST_AUTO_TEST_CASE(lua_scriptlet_output_is_forwarded)
{
  RunPosttransOutputParser parser;
  std::string output;

  BOOST_CHECK( parser.process( "D: loading rpm configuration", output ) == Result::ignore );

  BOOST_CHECK( parser.process( "D: %posttrans: running <lua> scriptlet.", output ) == Result::scriptStart );
  BOOST_CHECK_EQUAL( output, "RIPOFF:%posttrans" );

  BOOST_CHECK( parser.process( "warning: deprecated Lua API", output ) == Result::output );
  BOOST_CHECK_EQUAL( output, "warning: deprecated Lua API" );

  BOOST_CHECK( parser.process( "warning: another deprecated Lua API", output ) == Result::output );
  BOOST_CHECK_EQUAL( output, "warning: another deprecated Lua API" );

  BOOST_CHECK( parser.process( "error: diagnostic from script", output ) == Result::output );
  BOOST_CHECK_EQUAL( output, "error: diagnostic from script" );

  BOOST_CHECK( parser.process( "post-transaction information", output ) == Result::output );
  BOOST_CHECK_EQUAL( output, "post-transaction information" );
}

BOOST_AUTO_TEST_CASE(non_lua_scriptlet_output_keeps_existing_filtering)
{
  RunPosttransOutputParser parser;
  std::string output;

  BOOST_CHECK( parser.process( "D: %posttrans: scriptlet start", output ) == Result::scriptStart );
  BOOST_CHECK_EQUAL( output, "RIPOFF:%posttrans" );

  BOOST_CHECK( parser.process( "+ traced shell command", output ) == Result::ignore );
  BOOST_CHECK( parser.process( "ordinary script output", output ) == Result::output );
  BOOST_CHECK_EQUAL( output, "ordinary script output" );
}
