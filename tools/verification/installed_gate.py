#!/usr/bin/env python3
# tools/verification/installed_gate.py: the gate every claimant of pyco-script's runs (AQ338): `<gate>/gate.py`, the one
# copy `gate.py install` put beside the gate's state once its self-test passed, so a run on older bytes is judged by
# the newest rules; else this tree's own gate.py (a self-test's planted gate, or none installed yet). Python drivers
# take it as a module, `gate = installed_gate.load()`; a shell runs `python3 -I installed_gate.py` for its path.
import importlib.util, os, sys

sys.dont_write_bytecode = True  # nothing written beside the installed gate, nor into the tree
HERE = os.path.dirname(os.path.abspath(__file__))


def path():
    # The gate's directory as this tree's gate reads it: PYCO_SCRIPT_GATE, else its default.
    sys.path.insert(0, HERE)
    import gate as tree_gate  # noqa: E402
    installed = os.path.join(tree_gate._gate(), "gate.py")
    return installed if os.path.exists(installed) else os.path.join(HERE, "gate.py")


def load():
    spec = importlib.util.spec_from_file_location("gate", path())
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    sys.modules["gate"] = module
    return module


if __name__ == "__main__":
    print(path())
