#include <zypp-core/Date.h>

#include <boost/test/unit_test.hpp>

#include <limits>

BOOST_AUTO_TEST_CASE(date_test)
{
  std::string format = "%Y-%m-%d %H:%M:%S";
  std::string date = "2009-02-14 00:31:30";
  BOOST_CHECK_EQUAL(zypp::Date(date,format).form(format), date);
}

BOOST_AUTO_TEST_CASE(date_format_out_of_range)
{
  // gmtime/localtime return a null tm for values they cannot represent.
  // Do not pass that to strftime.
  using Limit = std::numeric_limits<zypp::Date::ValueType>;
  BOOST_CHECK_NO_THROW( zypp::Date( Limit::max() ).form( "%Y-%m-%d" ) );
  BOOST_CHECK_NO_THROW( zypp::Date( Limit::min() ).form( "%Y-%m-%d" ) );
}
