# compress

Compression's two interfaces, `cf_unpacker` and `cf_packer`, their options
with each method's own defaults, the one-call `cf_unpack` and `cf_pack`, and
one bound against a compressed document that makes too much (D-196, D-197,
D-221). Bytes in and bytes out: it knows nothing of serialization, codecs or
configuration. A method (gzip, zstd, xz, lz4, a program's own) is a value that fills
an interface; the backends are build options of their own.

Optional and off by default: `-DCF_WITH_COMPRESS=ON` builds it into the
library; nothing of it is compiled otherwise (D-221 point 6b).

* **Depends on**: port, numeric, base
* **Public headers**: `cf_compress.h`
* **Version**: ConfigForge's: `CF_VERSION_*` in `cf_version.h` (`lib/config`).
* **Tests**: `tests/`

## Build it alone

```sh
cmake -S lib/compress -B build-compress -DBUILD_TESTING=ON
cmake --build build-compress
ctest --test-dir build-compress
```
