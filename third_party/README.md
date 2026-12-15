# Third-party code

| Component | Version | Source | License | Used by |
|---|---|---|---|---|
| Unity | 2.7.0, commit `b6763fbd9cedfacaa89e2ad9fd00d615a234e355` | https://github.com/ThrowTheSwitch/Unity | MIT ([unity/LICENSE.txt](unity/LICENSE.txt)) | C tests only; never linked into the app |
| cJSON | 1.7.19, commit `c859b25da02955fef659d658b8f324b5cde87be3` | https://github.com/DaveGamble/cJSON | MIT ([cjson/LICENSE](cjson/LICENSE)) | SingleStep test runner only; never linked into the core or app |

Vendored unmodified: Unity's `src/unity.c`, `src/unity.h`, `src/unity_internals.h`; cJSON's `cJSON.c`,
`cJSON.h`; and both licenses.

Test data downloaded on request, never committed: Klaus Dormann's 6502 functional and interrupt tests
(GPL-3.0)
and SingleStepTests/65x02 (MIT). See [docs/cpu-6510.md](../docs/cpu-6510.md).

A fuller notice, with what the app does and does not contain, is in
[docs/third-party-notices.md](../docs/third-party-notices.md).
