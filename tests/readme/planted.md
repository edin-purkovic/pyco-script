# A README with each thing the check holds broken once

A program that returns another value than its last line says:

```pyco
main :: function() int {
    return 7
}
# 8
```

One that doesn't compile:

```pyco
main :: function() int {
    return "7"
}
# 7
```

One that doesn't say what it returns:

```pyco
main :: function() string {
    return "seven"
}
```

One whose `main` gives what the check doesn't read:

```pyco
main :: function() bool {
    return true
}
# false
```

A report in other words than the library's:

```text
division_by_nothing in average at main.pyco:2:18
  called from main at main.pyco:6:12
```

One with no program given for it:

```text
integer_overflow in main at main.pyco:1:1
```
