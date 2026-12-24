# Develop.md: squeezing `off` without a tree overhaul

> **Before anything else**, read the untracked local notes
> `.superpowers/devel/local-setup.md` (machine-specific paths, the benchmark workload, the
> runners, how to run samply here, the user's standing rules and open items). They are kept out
> of this committed file on purpose.

Branch `claude/devel`, off `master` (ac2216e9, 2026-11-22). Handoff for whoever continues the
performance work. The goal: find out how much faster Cadabra can get **without** a structural
overhaul such as the labelled tree / node map / pattern store (branches `claude/readonly-nodes`,
`claude/pattern-store`, `claude/pattern-store-phase2`). That also gives a ceiling for what the
node map could ever add on top.

## What is on this branch

Two merges, each also a self-contained branch for an upstream PR:

1. **`compare_lazy_ex-master`** (b73fa1e7): the `compare_lazy_ex` work (upstream PR #376) rebased
   onto `master` without conflicts. `Ex_comparator`'s replacement maps hold `Lazy_Ex`
   (an iterator plus a `repl_t` op) instead of copied `Ex` subtrees, so matching no longer copies
   trees. It includes two fixes:
   - keep the resolved `Ex` alive in the `\greater`/`\less` condition checks (a dangling iterator);
   - `Lazy_Ex` equality compares the top-level multiplier
     (`subtree_compare(nullptr, a.it, b.it, -2, true, -2, true, a.op, b.op) == 0`; test44 in
     `tests/components.cdb`).
2. **`claude/property-caches`** (f98c95e5): caching in `Properties::get*` (`core/Props.hh/.cc`):
   - **cast cache** per `property` object: the `dynamic_cast` result per target type, computed once;
   - **candidate cache** per (node name, property type `T`): the list of dictionary entries that
     can be a `T`, in lookup order, plus whether any inheriting property is present. A lookup with
     no candidates and no inheritance returns at once, without a comparator. Invalidated through a
     `version_` counter bumped **after** every edit of the dictionary is complete (bumping before
     lets lookups made during the insert refill the cache with entries about to be deleted);
   - **comparator pool**: `Ex_comparator` objects are reused (`Ex_comparator::reset()`) instead of
     `new`/`delete` per lookup;
   - `get(it1, it2)` checks the property type before pattern matching (exactly equivalent).
   Tests: `tests/properties.cdb` test03–06b (they test behaviour and also pass on plain `master`;
   with the old invalidation bug they fail, and an AddressSanitizer build reports a
   heap-use-after-free). A draft PR text exists in the investigation directory (below).

The user's `prop_enhacements` (type-grouped property dictionary, Python property dictionary) is
**not** included: once the caches are in it adds no speed (3.43 s against 3.39 s), and it changes
which property wins when several match the same object (declaration order on `master`; by type,
then heap address, on `prop_enhacements`). Its rebase is kept as `prop_enhacements-master`
(c975945d), with a matching cache port `claude/property-caches-on-prop-enh` (d72a9ecb).

## Baseline and measurements

Workload: the user's benchmark scripts (not in the repository; ask the user). The main one loads
about 3500 lines of rule packages (index/property declarations, ~350 substitution rules) and
simplifies an expression of about 800 terms with `substitute` (`repeat=True`), `canonicalise`,
`sort_product`, `distribute`, `eliminate_kronecker`, `rename_dummies` and friends. Two smaller
scripts are dominated by start-up. Release builds (`-O3 -DNDEBUG`), macOS arm64 (Apple M4 Pro,
14 cores), single-threaded runs, interleaved, medians. Output byte-identical to `master` in every
run.

| Variant | main script | vs master | small script 2 | small script 5 |
|---|---|---|---|---|
| `master` | 10.40 s | — | 1.08 s | 1.20 s |
| + Lazy_Ex comparator only | 8.01 s | −23% | 1.03 s | 1.15 s |
| + property caches only | 3.39 s | −67% | 0.76 s | 0.81 s |
| `prop_enhacements` only | 6.41 s | −38% | 0.95 s | 1.02 s |
| **both (this branch)** | **1.56 s** | **−85%** | 0.71 s | 0.74 s |

(The other rows are from the matrix in the investigation report, 5 interleaved rounds. This branch's
main-script row is 3 runs interleaved with `master` (10.43/10.38/10.35 s against 1.57/1.56/1.56 s,
load 3.5–4.7); its small-script numbers are from the matrix's caches + Lazy_Ex row. All 55 ctest
tests pass on this branch. Start-up alone is about 0.55 s, so the main script's own work went from
~9.8 s to ~1.0 s.)

### Where the time went on `master` (samply, 9.8 s of samples)

Self time grouped by function-name patterns (approximate):

| Category | `master` | this branch (1.54 s of samples) |
|---|---|---|
| `dynamic_cast` (RTTI) | 36.9% | 0.3% |
| copying/destroying `Ex` trees | 9.0% | 3.4% |
| string compares (`memcmp`, `strcmp`) | 9.6% | 7.1% |
| property-lookup loops | 8.6% | 2.6% |
| `malloc`/`free` | 5.2% | 12.5% |
| Python interpreter (start-up, imports) | 1.2% | 8.3% |
| everything else (matching, cleanup, ...) | 29.4% | 65.8% |

On `master` the single biggest path was `Ex_comparator::can_swap` → `get<CommutingBehaviour>`
(18%): every factor-order check during product matching does a property lookup.

### Where the time goes on this branch (samply, 1.54 s)

- algorithms 68%: `substitute` 37% (of which trying rules, `can_apply` → `find_in_list` →
  `equal_subtree`, 26%; `match_subproduct` 17%; `rename_replacement_dummies` 15%, mostly
  `IndexClassifier::classify_indices`), `canonicalise` 9%, `distribute` 6%;
- parsing (`Ex_from_string`) 5.5%; start-up, imports, Python, GC about 27% (~0.4 s).
- Top self time: `subtree_compare` 10.5%, the `can_apply` lambda 4.5%, ordered maps keyed by
  name (string compares) ~7%, `Ex_comparator::compare` 3.4%, the candidate-cache hash 2.9%.

## Next task: memory use of the caches

The user asked for this first. The caches trade memory for time; estimates (unmeasured): cast cache
up to ~1 MB, candidate cache 0.5–2 MB (one entry per (name, property type) looked up since the last
declaration; declarations normally all come first, so it keeps everything looked up during the
run; it has no size cap), comparator pool tens of KB. Measure peak RSS (`/usr/bin/time -l`) of
`master`, the caches-only branch and this branch on the benchmark, and exact per-cache sizes
(entry counts, vector capacities, bucket counts) with temporary counters in a scratch build.
If the candidate cache turns out large, consider a cap or not storing empty lists.

## Candidates for further squeezing (not done; estimates)

1. **Single-node pattern fast path in property lookups.** `get<Indices>` is still ~18% of the
   profile, now from `pattern::match_ext`, not casts. Most `Indices` patterns are one bare name;
   the candidate cache could flag such entries and skip the general matcher. ~20 lines; est.
   0.15–0.3 s.
2. **Comparator reset cost.** `destroy_comparator` → `reset()` clears five containers on every
   lookup (~4%). Clear only what was used, or keep allocated nodes.
3. **Allocation churn** (`malloc`/`free` 12.5%): small allocations in matching (comparator maps,
   temporary `Ex`). A pmr arena per algorithm call, or reusing containers, could help.
4. **String-keyed ordered maps** (~7%): maps ordered by name compare the strings
   (`nset_t` iterators compared by their text). Where order does not matter, compare the interned
   iterators/pointers instead, or use hash maps.
5. **`rename_replacement_dummies` / `classify_indices`** (15% inside `substitute`): index
   classification per replacement; look for repeated work across rules and terms.
6. **Start-up** (~0.55 s per process): import sympy and matplotlib lazily (~0.3 s).
7. **`subtree_compare`** (10.5% self): the core comparison; check for avoidable calls (e.g. maps
   of `Lazy_Ex` ordered by full subtree comparison).

### A ceiling for the node map / pattern store

The pattern store only removes `can_apply` attempts on nodes whose top-level key cannot match a
rule. On this branch, trying rules costs ~26% of the samples (~0.4 s), and phase 2 showed that on
this workload the store skips mostly the *cheap* attempts: all 94 `StandardSimplify` rules have a
`\prod` head, so every product stays a candidate and `match_subproduct` still runs (40× fewer
`can_apply` calls saved only 6% of their time). Keeping the map on the `Ex` also cost other
algorithms ~0.4 s at the old speeds. So for this workload the node map's ceiling is well under
the ~0.4 s of rule trying, before map upkeep; finer keys inside products would be needed for it to
matter.

## Tools and how to measure

- **samply** (installed at `/opt/homebrew/bin/samply`) works from Claude Code only outside the
  sandbox (allowed for `samply record …` by the user's settings). It cannot set environment
  variables, so launch a small Python script that sets `PYTHONPATH`/`HOME` and `os.execv`s
  `cadabra2-cli`; samply follows the exec. Use `--save-only --unstable-presymbolicate` and an
  `-O2 -g` (RelWithDebInfo) build for symbols. Summaries: a script over the profile JSON and its
  `.syms.json` sidecar (self/inclusive per function, category shares).
- `/usr/bin/sample PID SECS` works inside the sandbox but attaches late (misses start-up).
- Scratch builds: `git clone --shared` into `$TMPDIR` (git worktree is blocked in the sandbox),
  configured Release, `-G Ninja`, `ENABLE_FRONTEND=OFF`, `USE_GTK4=OFF`, `ENABLE_PY_JUPYTER=OFF`,
  `BUILD_TESTS=ON`, `-DPython_EXECUTABLE=<venv>/bin/python`.
- Always check output identity against `master` and take medians of interleaved runs; note the
  load average. Two unexplained outliers (70 s, 213 s) were seen once each on `master`'s build.

The investigation records, local paths, scripts and raw numbers are in the untracked directories
`.superpowers/investigations/2026-12-24-off-profile/` and
`.superpowers/investigations/2026-12-24-master-lazy-props/` (report.md, pr-notes.md, patches).
