# PrismFlow release checks

Run the candidate from its complete application directory with Python 3.9 or later.

```sh
python3 tests/prismflow/release_check.py /path/to/rainbow16-orca-slicer
```

The check runs the profile and G-code unit tests, then slices 38 fresh U1 projects serially. It uses the repository's U1 printer and process profiles, a synthetic box and simple PLA settings. All output stays in a temporary directory unless you add `--keep <new-directory>` for offline replay. These are test files. Do not send them to a printer.

Each individual slot needs exactly one initial change. Slot 1 is exercised on T0 and T3. The suite also checks direct spools, mixed routing, reversed heads, the 16 connection layouts, tool numbers, marker timing and order, Type 3 tower material and mode isolation for NORMAL and Rainbow5. A missing executable, failed slice or validation error terminates packaging.

Windows release scripts use the check_prismflow target. CPack checks the staged NSIS payload, including custom staged directories. Linux checks the launcher before creating the AppImage. Native local macOS builds check the app and macOS Actions checks the signed bundle before ZIP creation. Run the same command before any manual repackaging or upload outside these paths. Reconfigure existing CMake builds after updating these packaging hooks.

The public suite verifies the file format without the private firmware sources or a connected device. The layout fixtures are also exercised by the C++ sync test. Hardware acceptance remains separate.
