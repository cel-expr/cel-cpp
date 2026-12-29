# Migrating to the `/cel-cpp` Source Tree Layout

To better support non-Bazel toolchains (such as CMake) and coexist cleanly
with `cel-c` / `libcel` without top-level directory or `#include` collisions,
the core `cel-cpp` library, tool, and test-support packages have moved under
`/cel-cpp/<pkg>/`.

Top-level workspace directories (`bazel/`, `codelab/`, `conformance/`, `.bcr/`,
`.github/`, `ci/`) and root configuration files (`MODULE.bazel`, `README.md`,
`SECURITY.md`, etc.) remain at the repository root.

## How to Use the New Layout

### Bazel Consumers

Update `deps` and `load(...)` labels from `@cel-cpp//<pkg>:...` to
`@cel-cpp//cel-cpp/<pkg>:...`:

| Old Label | New Label |
| :--- | :--- |
| `@cel-cpp//common:value` | `@cel-cpp//cel-cpp/common:value` |
| `@cel-cpp//compiler` | `@cel-cpp//cel-cpp/compiler` |
| `@cel-cpp//runtime` | `@cel-cpp//cel-cpp/runtime` |
| `@cel-cpp//validator:ast_depth_validator` | `@cel-cpp//cel-cpp/validator:ast_depth_validator` |
| `@cel-cpp//testing/testrunner:cel_cc_test.bzl` | `@cel-cpp//cel-cpp/testing/testrunner:cel_cc_test.bzl` |

Prefix C++ `#include` paths for core packages with `"cel-cpp/"` (while
`conformance/...` and `codelab/...` stay unprefixed):

```cpp
// Before:
#include "checker/validation_result.h"
#include "common/value.h"
#include "compiler/compiler.h"
#include "compiler/compiler_factory.h"
#include "compiler/standard_library.h"
#include "runtime/activation.h"
#include "runtime/runtime.h"
#include "runtime/standard_runtime_builder_factory.h"
#include "validator/ast_depth_validator.h"

// After:
#include "cel-cpp/checker/validation_result.h"
#include "cel-cpp/common/value.h"
#include "cel-cpp/compiler/compiler.h"
#include "cel-cpp/compiler/compiler_factory.h"
#include "cel-cpp/compiler/standard_library.h"
#include "cel-cpp/runtime/activation.h"
#include "cel-cpp/runtime/runtime.h"
#include "cel-cpp/runtime/standard_runtime_builder_factory.h"
#include "cel-cpp/validator/ast_depth_validator.h"
```

### Non-Bazel Toolchains (CMake / Direct Compiler Invocations)

Target the canonical `/cel-cpp/` layout directly: add the `cel-cpp` repository
root (plus generated protobuf/ANTLR include roots) to your `-I` include path
and include headers with `#include "cel-cpp/<pkg>/<header>.h"`. No forwarding
headers are checked into the repository for non-Bazel builds.

## Temporary Bazel Forwarding Rules

During the transition window, deprecated root `BUILD` shims using
`cel_compat_cc_library` (in `//bazel:compat.bzl`) remain at `@cel-cpp//<pkg>`
for public packages and allowlisted helpers (`internal:status_macros`,
`internal:utf8`, `internal:testing_descriptor_pool`,
`internal:testing_message_factory`, and `testutil:util`), alongside
`//testing/testrunner:cel_cc_test.bzl`.

How it works:

1. At Bazel build time, `cel_compat_cc_library` reads `direct_public_headers`
   from the canonical `//cel-cpp/<pkg>:<target>` and generates thin forwarding
   headers in `bazel-bin/<pkg>/...` that `#include "cel-cpp/<pkg>/..."`.
2. It merges both the generated compilation context and the canonical target's
   `CcInfo` directly so you can migrate incrementally: switch C++ `#include`s to
   `"cel-cpp/..."` while still depending on `@cel-cpp//<pkg>:<target>`, then
   switch `BUILD` `deps` to `@cel-cpp//cel-cpp/<pkg>:<target>`.

### Limitations During the Transition Window

- **Bazel-only**: Forwarding headers are generated at Bazel build time only.
- **Direct public headers only (no transitive legacy includes)**: Each
  `cel_compat_cc_library` generates forwarding headers only for its own target's
  `direct_public_headers`, and canonical targets under `//cel-cpp/...` include
  each other via `"cel-cpp/..."`. Consumers that depended on a target like
  `@cel-cpp//runtime` while transitively `#include`-ing `"common/value.h"` must
  either add a direct dep on `@cel-cpp//common:value` or update the `#include`
  to `"cel-cpp/common/value.h"`.
- **Target labels only**: Direct file labels such as `@cel-cpp//common:value.h`
  are not exported from the legacy root packages; depend on rule labels instead.
- **Internal packages excluded**: Internal implementation packages
  (`*/internal` except allowlisted targets, `common/ast`, `eval`,
  `eval/{compiler,eval,tests,testutil}`, `optimizer`, `runtime/standard`,
  `testdata`, and `cel-cpp`-internal helpers) are available under
  `//cel-cpp/...` only.
- **Tagged-release cadence**: Root forwarding shims are refreshed on tagged
  releases until they are removed in a future release.
