# FO4 Creation Kit performance research baseline (2026-12-25)

This is a source-only research snapshot. It does not change CKPE project files,
runtime configuration, build workflow, or default behavior. Nothing here is
installed automatically, and the native experiment is not a production fix
or drop-in patch. Future hypotheses should be tested in separate branches.

Upstream: [Perchik71 / Creation Kit Platform Extended](https://github.com/Perchik71/Creation-Kit-Platform-Extended).
The upstream LGPL-3.0 license and attribution are retained; these research source
additions are distributed under the repository LICENSE. Proprietary Bethesda
executables, game data, fixture-derived records, captured native machine-code
bytes, raw traces, DLLs, logs and local configuration are not distributed.

## UIA P1: integrated ObjectWindow provider, opt-in only

The exact reviewed patch is in `uia-p1/integration-pinned-release-p1.patch` (SHA-256
D2CFC4096379F8F68AB6A3C1670B22F4EE16F6A9E65943FAB3A6BCE7EFF3AA4B).
It was built against upstream source commit
`a2abacd8f7a411190facae232cf48d7fcac91268`, Release x64, MSVC v143
14.44.35207 / Windows SDK 10.0.26100.0, with zero warnings/errors. Synthetic
P1 RuntimeId negatives (rank/type/element size/bounds/status), valid
RuntimeId/selector, external UIA/mutation/recreate/MSAA and 10k fixture tests
passed. Tests and corrected provider sources are archived in `uia-p1/`.
The patch has also passed an exact `git apply --check` against the fork's
`be0e2c466bbe73bfce5a45fe1f502878ff7ec888` baseline, with project hunk line
offsets only. It has **not** been built or tested on that newer upstream
revision. The exact previously tested base must be used for reproduction.
Only a separate, explicitly approved development checkout should apply and
build the patch. Its ObjectWindow provider remains disabled by default; the
historical marker is `CKPEPlugins/ckpe-uia.experimental.enable`. Do not put
the marker in a normal installation.

A native manual A/B check was incomplete (A missing load start, B complete
sample bracket 19.385 s and post-load scoped query). Thus there is no matched
native full-load speedup claim for UIA.

## CELL B2: standalone guarded fixture-specific research

B2 is completely separate from the integrated UIA patch. The archived code is
the tested source/headers and synthetic test sources, except for five
intentionally excluded private/generated prerequisites:
`lean-plan.hpp` (a fixture-derived 89,181-event schedule), `allocator-signatures.hpp`
(contains bytes from locally installed binaries), and `test-raw-add.hpp`
(contains the local native code fixture), `guard-transforms.hpp` (observed native transformations and fixture-specific event), and `native-prefixes.hpp` (nine native code signature definitions moved out of the archived wrapper). Their expected SHA-256:

- lean-plan.hpp: F11D1DD87637BD52DF116BD936B3E248EA76275CD82E5D7A24B9801490A4F0DD
- allocator-signatures.hpp: DA818253660BC717264E68468A9430FBDBA291C920F39D6677920D18D8152739
- test-raw-add.hpp: E5B5F09D494341A15D914BCA4F70D97001652228276ECD3378216B7EA7F0299B
- guard-transforms.hpp: 87FC996F5526882E83E3831D274A6810169EEAFABC20588F7120115739E6FE19
- native-prefixes.hpp: 6F678AE64F4ED964FF2066F1DB99468A52D8891464E5AB93868537B9D867BF6E

Source packaging difference only: the wrapper replaces exactly nine contiguous
native prefix array definitions with a private include, in the same scope.
The retained original local wrapper SHA-256 is
981CAAAE9275B6E8ECA280A286908F4E37E92707023E03F75142F0372EB5E173.
For exact local reproduction, extract only the nine contiguous
`constexpr unsigned char` definitions named `loadSig` through `lookupSig`
from that authorized retained source into the private header (preserve the
original line endings and check its hash above). Replacing the include with
that header restores the byte-identical tested wrapper. The separately
retained authorized local native signature/transform artifacts must match
their hashes too. None of these private generated artifacts are distributed.

The original local `derive-lean-plan.py` is retained as provenance; its input
hash checks require earlier private capture/replay artifacts and will not
generate a valid schedule for arbitrary plugins. No such artifacts are
included. Without independently authorized local prerequisites the exact
native experiment and dependent tests are intentionally not buildable. Do not
substitute an invented plan, disable checks, or reuse a plan for another
fixture; a different input requires independent proof.

Original build: MinGW GCC 16.2, C++20, `-O2 -Wall -Wextra -Wpedantic -Werror
-static`; five synthetic test builds/runs passed. Tests:
binding/lease/read failure and pre/post readiness; batch signature negatives;
stock signature/masks; the 89,181-entry plan, CELL stream, lifetime/known
empty/revisit/alias/deferred-special/next-tail/guard/original-once controls;
wrapper test, including prior 5,000 differential cases, lifecycle, phase,
foreign/reentry, and exact argument checks. To run locally, compile each
`test-*.cpp` as a separate executable with those flags and a private local
include directory supplying only the five independently validated prerequisites.
Use disposable test outputs outside the repository, never the editor/game.
The native DLL is deliberately not built by the normal CKPE project or CI.
Two explicit experimental enable markers and the exact pinned executable,
module/config/input identity, lifecycle and plan guards were required in
the controlled test. Neither marker is distributed. Real native safety
checks are not removed. B2 reuses a phase binding with a temporary module
lease and defers some nonredirected diagnostic checks; module retention
does not guarantee immutable code, hidden mutation or ABA absence. Boundary
failures can invalidate a run after the fact, not repair it.

### Measured preliminary result

One repeat of a controlled same-binary, same-fixture sequential A/B pair
(FO4 CK 1.11.246, 25 Dec 2026):

| Measurement | A: native original | B: guarded experiment |
| --- | ---: | ---: |
| Measured load scope | 20.245117 s | 19.728341 s |
| Records scope | 12.228478 s | 11.901284 s |
| Planned ordinal native time | 1738.964 ms | 9.745 ms |

Load scope improved by 516.776 ms (2.55%) in this pair. B verified 89,181
planned ordinary misses, 501 first-due builds, 392,762 deferred original
calls, 178,362 dynamic pre/post guards, digest `4ace708c00d274e8`.
194 canonical checkpoints and final 23,469 owners / 422,436 rows matched;
phase/canonical/lease gates passed and 32/32 original hashes were restored.
No full per-event raw proof was captured in this B2 run. Guarded due overhead
887.758 ms is not a causal whole-load saving. Earlier lean B instead lost
2.029652 s (10.35%). This is one positive pair, not a stable general speedup,
a 2x load improvement, or production-equivalence proof; cache/memory/order
and ordinary background noise remain confounders.

Private evidence manifest SHA-256:
A 7F61E7E15FA08E679AD477E8AF80D63C09519F84BA5745AA73587BEE24E34B75;
B 1D6D60E64992FB105968B6002DDB1E6F3DF5CA72A7C613753215B301D1A6B0DB.
The manifests and their local paths/data are not published.

All upstream project code remains unchanged by this archival commit.
