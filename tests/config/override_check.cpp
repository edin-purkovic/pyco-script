// config/override_check.cpp - pyco-script-config-override-check: builds only if <pyco-script/pyco_script.h> takes its
// configuration from the directory a host names (PYCO_SCRIPT_CONFIG_DIRECTORY). Its include path is the repository root
// and config/override, so the override is the only pyco_script_config.h the include path can find. If pyco_script.h
// reached the library's own copy by a relative path, the marker would be missing and the static_assert would stop the
// build.

#include <pyco-script/pyco_script.h>

static_assert(pyco_script::_CONFIG_OVERRIDE_MARKER == 7, "pyco_script.h must include <pyco_script_config.h> through the include path");

int main()
{
    return 0;
}
