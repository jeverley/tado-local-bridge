# Rules for the IB01

These add to the rules in the main `CLAUDE.md`. Its hard rules on the bench, channels, stock firmware, the HomeKit coprocessor and power are the IB01's too, and stay there.

## The map of the original project's files

`upstream-files.tsv` says where each file of `src/` in aavdiere/tado-bridge-firmware is here, in any folder of this repository. The weekly list of upstream changes reads it (`docs/build.md`, "IB01: upstream changes"), so that a fix can be ported to the right place.

- **Change the map in the same commit** when you move, rename, split, merge or remove a file that it names, or port a new file from there.
- **Always note the parts.** When code from a file of theirs is in more than one of ours, each place has its own line, and each line says which part it holds: in a few words, with one to three names of functions or constants from our file. This also goes for moving a few functions out of a file that stays. Then the line of the file they left is corrected too.
- **A part that is not here** gets a line with `-` in place of our file, and why.
- **Look at the code, not only at names.** A part may have been renamed on the way, such as `pair_found_answer()`, which is now `joiner_report_answer()`.
- **Run `make -C tests/host run-test_upstream_files`.** It finds a file that is gone, a place without its part, and a name that is no longer in the file. It cannot find code that moved without any name in the map, so that rests on this rule.
