#include "application/SamplerApplication.hpp"

extern "C" void app_main(void)
{
    static SamplerApplication application;
    application.Start();
}
