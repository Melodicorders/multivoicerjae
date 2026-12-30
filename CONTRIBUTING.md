# Contributing

Issues and pull requests are welcome.

## Before you start

- For bugs, open an issue with the bug report template.
- For large changes, open an issue first so we can agree on the approach.

## Building

See [Build from source](README.md#build-from-source).

## Testing

Run the unit tests, which also run on every pull request:

```sh
cmake -B build -DMULTIVOICER_TESTS=ON
cmake --build build --config Release --target unit_tests --parallel
ctest --test-dir build -C Release --output-on-failure
```

`gate_test.cc` beside `gate.h` tests that class; what concerns all of them is in
`tests/robustness_test.cc`. New or changed code in the folders of `source/` comes
with a test:

- Each behaviour is tested in one place. `EffectsStrip` has tests for what it adds
  to its stages, not for the stages again.
- Tests share no objects and pass in any order.
- See a new test fail before you trust it: break the code it is about.
- Compare exactly only within one run; compilers round differently.

For a change that must not alter the sound, also run the
[comparison check](#changing-code-without-changing-the-sound). Before opening a
pull request, load the plugin in a DAW and check that:

- [ ] MIDI harmony, Auto harmony and the vowel pad make sound
- [ ] saving and reopening a project restores your settings
- [ ] Testing framework and more standardized testing TBD in a future update

For early testing, please report which OS and DAW you tested on and if there are any bugs or comments, please attach audio to accompany any textual description.

## Code style

The code follows the
[Google C++ Style Guide](https://google.github.io/styleguide/cppguide.html).
Only the window does not yet: `source/UI.cpp`, `Shared.hpp`, `Voicings.hpp` and
`Font.hpp`.

Each folder of `source/` uses only those above it:

| Folder | What it does |
|---|---|
| `dsp/` | effects and filters |
| `music/` | scales, intervals and tuning |
| `engine/` | makes the voices, the pad and the room of what is sung |
| `song/` | stores what was turned and caught, by its time in the song |
| `plugin/` | ties these to the host, the keyboard and the window |

Exceptions to the guide:

- C++17, not C++20.
- Names that DPF requires, such as `initParameter`, `run` and the `DISTRHO_*`
  macros.
- A long function that runs on every sample may stay in a header, below its
  class, if `compare.py --speed` shows that it must be inlined. Say so in a
  comment, and use the macros in `source/dsp/inlining.h`, not a compiler's own
  attributes. `EffectsStrip::Process()` is the only one so far.
- Short symbols may be used in formulas (`a1`, `a2`, `a3` in a filter), with the
  source cited beside them.

Where the guide leaves room, or is easily missed:

- Every file starts with the two-line notice that the others have: copyright and
  `SPDX-License-Identifier`.
- Headers hold declarations and one-line functions; everything longer goes into
  the `.cc` file. A class whose functions are all short needs no `.cc` file.
- Comments use `//`. In a header they say what something does and how to use it,
  beside the code how it works and why. Leave out what the code already says.
- Names say what a thing holds, with the unit where it has one (`threshold_db`).
  Loop counters may be short.
- Blank lines separate the steps of a function, and are used sparingly.
- A signal-processing class states what it computes, the method and its source,
  the units, and the range in which it holds. Numbers are named constants.

Format with the pinned version before you commit (`Font.hpp` is generated, leave
it alone):

```sh
uvx clang-format==19.1.7 -i path/to/file
```

`git config blame.ignoreRevsFile .git-blame-ignore-revs` keeps the formatting
commit out of `git blame`.

### Changing code without changing the sound

A refactoring must not change a single sample. Configure the build once, then
compare your source with the reference version:

```sh
cmake -B build
python3 tests/compare/compare.py            # every sample and saved byte
python3 tests/compare/compare.py --sanitize # address and undefined behaviour
python3 tests/compare/compare.py --speed    # within 5% of the reference
python3 tests/compare/compare.py --coverage # which lines the scenes run
```

The first of these also runs on every pull request. It needs clang and has been
run on macOS only. A change that is meant to alter the sound will fail the
comparison; say so in the pull request.

## Licensing

Unless you state otherwise, anything you submit for inclusion is licensed under
GPL-3.0-or-later, like the rest of the project. Submit only work you have the
right to license.

## Contact

Please contact melodicordersofficial@gmail.com for any business or serious inquiries.
