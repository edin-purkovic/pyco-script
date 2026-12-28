"""tests/answers/model_traps.py: model.py's drawn functions that trap in its model, each alone in a program that must trap
by the name the model gives.

Written by the compiler's second reader from the specification, apart from its author's sets."""
import model

COUNT = 150
SEEDED = True


def programs(seed):
    return model.drawn(seed, COUNT, True)
