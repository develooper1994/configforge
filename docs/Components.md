# Component map

Use this page to decide where a change, test, or document belongs. The
[architecture](Architecture.md) explains the detailed dependency rules;
[the guide](Guide.md) is for users of the library.

| Component | Responsibility and dependencies | Public entry | Where to start testing |
| --- | --- | --- | --- |
| [Serialization](../lib/serialize/README.md) | Reads and writes formats as document events. Uses common byte, text and value helpers and the platform file opener; does not choose configuration winners. | `cf_serialize.h`; `ConfigForge::configforge_serialize` from the full package. See the component's README for its own CMake entry point. | `lib/serialize/tests/`: formats, escaping, resource failure and the standalone API link. |
| [Configuration](../lib/config/README.md) | Loads sources, resolves priorities, validates definitions, tracks provenance and handles reload. Its bridge turns serializer events into keys. | `configforge.h`; `ConfigForge::configforge`. | `lib/config/tests/`: resolution, sources, provenance, reload and the [binary image](../lib/config/docs/ImageFormat.md). |
| Common implementation | `lib/port`, `lib/numeric`, `lib/base`, `lib/text`, `lib/lanes` and `lib/platform` implement the shared primitives and platform boundary. | Use the supported header/target of the package you need, not the internal CMake targets as packages. | Each component's `tests/` checks its own primitive. [Architecture: layers](Architecture.md#layers). |
| [Command-line tools](Tools.md) | The front door and subcommands use the library APIs. [Doctor](Doctor.md) analyzes provenance reports, rather than resolving configuration a second time. | The documented commands and output interfaces; the [guide](Guide.md) covers deployment. | Tool-specific tests cover arguments, output and errors; keep actual library/tool boundaries in root integration tests. |

Choose one CMake provider: the full library already contains the serializer
implementation. Tests that need only codecs should not depend on the
resolver to reach them.

## Run the smallest relevant suite first

From the repository root:

```sh
cmake -S lib/serialize -B build-serialize -DBUILD_TESTING=ON
cmake --build build-serialize --config Release
ctest --test-dir build-serialize -C Release --output-on-failure

cmake -S lib/config -B build-config -DBUILD_TESTING=ON
cmake --build build-config --config Release
ctest --test-dir build-config -C Release --output-on-failure
```

For a change that crosses a component boundary, also run the root
[build and verification workflow](../CONTRIBUTING.md).
Integration tests should exercise the interaction; don't duplicate all
component tests at the root.

## Where documents belong

- Put build instructions, internal invariants, format details owned by one
  component, and links to its tests with that component. For example, the
  [binary image specification](../lib/config/docs/ImageFormat.md) belongs to
  configuration, not to the serialization SDK.
- Keep user journeys, shared architecture and cross-component design decisions
  in the central docs. [Formats](Formats.md) stays central: it describes
  support levels for users of either distribution.
- Use links instead of copying specifications. When moving a document,
  keep the former public URL and anchored headings pointing to its new home.
  Verify both the repository links and the rendered documentation.
- Add another standalone project only when it has a real consumer or needs
  an independent build or test matrix. A large directory alone is not a reason.
