#include "assertions.hpp"

#include "haikan/error.hpp"

#include <boost/test/test_tools.hpp>



void assert_not_an_error(sol::object const& result)
{
    if (result.is<haikan::error>())
    {
        haikan::error const& e = result.as<haikan::error const&>();
        BOOST_TEST_FAIL("Got unexpected haikan::error: " << e.what << ", " << e.where);
    }
}
