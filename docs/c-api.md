# C API

Header: [`C64Core.h`](../Packages/C64Core/Sources/C64Core/include/C64Core.h). Swift uses
`import C64Core`.

| Function | Returns |
|---|---|
| `c64_core_api_version` | `C64_CORE_API_VERSION` of the built library |
| `c64_core_version_string` | Static string owned by the library |
| `c64_core_c_standard` | `__STDC_VERSION__` of the build |

All are safe from any thread. Nothing is allocated, so there is no ownership to manage yet.
