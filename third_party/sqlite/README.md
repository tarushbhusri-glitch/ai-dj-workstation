# SQLite amalgamation (vendored)

* Version: 3.55.0 (`SQLITE_VERSION` in `sqlite3.h`)
* Licence: public domain (https://sqlite.org/copyright.html)
* Files: `sqlite3.c`, `sqlite3.h`, unmodified.
* Why vendored: one translation unit, no network access needed at configure time, and the exact
  bytes are pinned in git. CI (`.github/workflows/windows.yml`, step "Verify vendored SQLite")
  downloads the official amalgamation from sqlite.org and fails the build if these files differ.

SHA-256 at import:

```
d16663a4682aed21b2e595c68d94758b94c1efba655636093cf18f12b4c1df5a  sqlite3.c
40f64c4288bb9ec835d5f8926bfcbb610e715af625d4041a4d82beaaa3945ed6  sqlite3.h
```

To upgrade: replace both files with the new amalgamation, update this README and the version in
the CI verification step, and run the database tests.
