# Don't hide a failed file flush

Base: dev `08161c4b498bbd582dffb66a5bfc131476d82dfb`; previous PR #216
head: `54191340c6dce545fa0abfbef1585495cda7448c`.

On macOS the adapter tries `F_FULLFSYNC` before renaming a temporary
file and when explicitly syncing an open writer. An unsupported command
falls back to `fsync`. Other errors now go to the existing error path.
A successful second call must not erase an I/O or out-of-space failure
from the first. Directory sync and every non-macOS path are unchanged.

[Apple's fcntl manual](https://developer.apple.com/library/archive/documentation/System/Conceptual/ManPages_iPhoneOS/man2/fcntl.2.html)
explains the stronger flush. The unsupported cases follow the analogous
barrier-to-full fallback in
[Apple XNU's fcntl implementation](https://github.com/apple-oss-distributions/xnu/blob/main/bsd/kern/kern_descrip.c)
(`ENOTTY`, `ENOTSUP`, `EINVAL`; also handle a distinct `EOPNOTSUPP`).

Run the policy test with a Linux GCC/Ninja build configured
with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`:

```sh
python3 evidence/2.7.0/fullfsync-errors/run-linux.py build
```

It compiles the actual adapter with its macOS branch enabled and stubs
the two sync calls at link time. Ten cases passed on GCC 14.2,
including a failing fallback and preserving individual sync errors.
This is not a macOS SDK build, an on-device flush test, or a performance
result. Hosted macOS validation remains required.
