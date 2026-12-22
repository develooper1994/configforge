# baked

Reading a configuration that was resolved when the program was built (D-208):
`configforge gen build --target c-baked` writes it as constant C tables, and
these functions find a key, read its value and say where it came from. They
allocate nothing and call no other component, so a program that links only the
generated file and `configforge_baked` holds no parser.

* **Depends on**: port, for its types
* **Public headers**: `cf_baked.h`
* **Version**: ConfigForge's: `CF_VERSION_*` in `cf_version.h` (`lib/config`).
* **Tests**: `tests/`, and `tests/gen_build` for the tables

## Build it alone

```sh
cmake -S lib/baked -B build/baked
cmake --build build/baked
ctest --test-dir build/baked
```
