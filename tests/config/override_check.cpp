// config/override_check.cpp - pyco-config-override-check: builds only if <pyco/pyco.h> takes its configuration from the
// directory a host names (PYCO_CONFIG_DIRECTORY). Its include path is the repository root and config/override, so the
// override is the only pyco_config.h the include path can find. If pyco.h reached the library's own copy by a relative
// path, the marker would be missing and the static_assert would stop the build.

#include <pyco/pyco.h>

static_assert(pyco::_CONFIG_OVERRIDE_MARKER == 7, "pyco.h must include <pyco_config.h> through the include path");

int main()
{
    return 0;
}
