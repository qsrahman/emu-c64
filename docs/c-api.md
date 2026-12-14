# C API

Header: [`C64Core.h`](../Packages/C64Core/Sources/C64Core/include/C64Core.h). Swift uses
`import C64Core`.

| Function | Returns |
|---|---|
| `c64_core_api_version` | `C64_CORE_API_VERSION` of the built library |
| `c64_core_version_string` | Static string owned by the library |
| `c64_core_c_standard` | `__STDC_VERSION__` of the build |

All are safe from any thread and allocate nothing.

[`c64_types.h`](../Packages/C64Core/Sources/C64Core/include/c64_types.h) defines `C64Byte`,
`C64Word`, `C64Cycle`, `C64Result`, `C64Error` (caller-owned), `C64VideoStandard`, `C64SidModel`
and `C64MachineModel`. No public function takes the last three yet.

## Internal components

The CPU, processor port and RAM headers are private to the core and its tests. Their rules:

- Each `create` returns an object the caller frees with the matching `destroy`; NULL is allowed.
- The CPU and port copy the `C64Bus` they are given and borrow its context, which must outlive them.
- None is thread-safe. The machine will give them a single owner.
- Ticking and memory access cannot fail and never allocate.
