# Getting-started examples: behavior and transcript checks

Base: C guide [#288](https://github.com/develooper1994/configforge/pull/288)
at `0bee6cfe17681ad792f6a009f6f54f3e09a8a683`, containing dev
`08161c4b498bbd582dffb66a5bfc131476d82dfb`. This is evidence for
existing [#235](https://github.com/develooper1994/configforge/pull/235);
land the C prerequisite first.

The two branches edit the same example runner. After combining them,
the runner must pass the interpreter/Cargo prefix on every invocation;
the automatically merged file only passed it to the first command.
The C transcript, exact range diagnostic and unknown-flag check are
retained. All bindings now also check the default, out-of-range
rejection, environment override and CLI-over-environment precedence.
The transcript comparison without the environment override is unchanged.

Local Linux x86-64 Release shared build, GCC 14.2, CMake 4.5.1,
Python 3.12.16 and Rust/Cargo 1.89.0:

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_SHARED_LIBS=ON -DCF_BUILD_EXAMPLES=ON -DBUILD_TESTING=ON -DCF_RUST=ON
cmake --build build --parallel 4 --target start start_cpp
START_SERVER__PORT=1234 ctest --test-dir build --output-on-failure \
  -R '^(example\.start($|_cpp$|_python$|_rust$)|gate\.start$|work\.start$)'
```

The parent environment contains a different port to ensure the default
fixture is isolated. All six selected tests passed locally. These checks
do not replace exact hosted CI, native platform coverage or independent
review. No product code or runtime performance was changed.
