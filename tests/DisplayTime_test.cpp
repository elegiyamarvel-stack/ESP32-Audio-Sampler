#include <cassert>

#include "display/DisplayTime.hpp"

int main()
{
    assert(DisplayTime::WholeSeconds(0) == 0);
    assert(DisplayTime::WholeSeconds(999) == 0);
    assert(DisplayTime::WholeSeconds(25000) == 25);
    assert(DisplayTime::WholeSeconds(25500) == 25);
    assert(DisplayTime::WholeSeconds(25999) == 25);
    assert(DisplayTime::WholeSeconds(26000) == 26);
    return 0;
}
