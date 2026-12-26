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

On top of the merges:

3. **Single-symbol pattern matching** (`pattern::match_simple`, `core/Props.hh/.cc`): a pattern which
   is one plain name (no children, no wildcard, not a number) is matched to a node of the same name
   by comparing the parent relation and, unless the pattern is an index, checking that the node has
   no children. No comparator is needed. `get_with_pattern_ext` still uses the general matcher,
   because its caller reads the replacement maps. Checked by running both matchers side by side in a
   scratch build: no difference in about 5 million matches in the test suite and 3.5 million in the
   benchmark scripts. Test: `tests/properties.cdb` test07 (also passes on `master`).

4. **`substitute::can_apply` clears the comparator after the name test** instead of before it, so not
   for the many rules rejected by name. Main script 1.270 s -> 1.200 s (-5.5%, medians of 15
   alternating runs each).

5. **Cheaper index classification** (`core/IndexClassifier.cc/.hh`, `core/Algorithm.cc`). Index map
   entries are moved between maps (C++17 `merge`/`extract`) instead of copied, and intersecting with
   an empty map returns at once. `check_indices` does all the checks of `classify_indices` without
   returning the indices of sums; `rename_replacement_dummies` uses it when there are no indices
   outside the replacement (81% of its 6399 calls in the main script), and so does
   `check_index_consistency`. Main script 1.230 s -> 1.120 s (-9%, medians of 15 alternating runs
   each). Checked by running the original classifier side by side in a scratch build: no difference
   in contents, order or error message in about 350000 calls. Test: `tests/dummies.cdb` test09 (also
   passes on `master`).

   Do not skip the classification altogether in that case: doing so in six
   algorithms saved about the same (0.13 s against 0.11 s, not measured side by side), but lost
   errors. For example, `distribute` on the product `a*b` of two Python expressions then no longer
   reports an index which occurs three times.

6. **`repeat=True` finishes the children of a node before the node itself** (`Algorithm::apply_until_stable`),
   only for `substitute`. First done for the terms of a sum only: main script 1.20 s -> 1.10 s, `action3a`
   16.7 s -> 13.7 s; now for every type of node. **Changes results in some cases**, see "Repeated tests of the
   same terms" below. Tests: `tests/substitute.cdb` test135.

7. **Quick check of the indices** (`IndexClassifier::surely_consistent`), used by `check_indices` before
   the full check. Main script 1.15 s -> 1.03 s, `action3a` 14.1 s -> 11.4 s. See "Quick check of the
   indices" below. Test: `tests/dummies.cdb` test10 (also passes on `master`).

8. **Replacement map of `Ex_comparator` as a `boost::container::flat_map`**, ordered by the address of the names,
   and only restored after a failed attempt if something was added. Test: `tests/substitute.cdb` test134b.
9. **Patterns `name{#}` are matched without a comparator** (`pattern::match_simple`). Test:
   `tests/properties.cdb` test08. Together with 8.: main script 1.03 s -> 0.96 s, `action3a` 11.4 s -> 10.4 s.
   See "Replacement map" below. Both tests also pass on the version before.
10. **Global names for the multipliers 0, 1 and -1** (`rat_zero`, `rat_one`, `rat_minus_one` in `Storage.hh`), and
    `cleanup_numericalflat` skips factors with multiplier 1. Main script 1.05 s -> 0.97 s, `action3a`
    10.7 s -> 9.5 s. See "Multipliers 0, 1 and -1" below. Test: `tests/algebra.cdb` test38 (also passes on `master`).

11. **`IndexClassifier::fill_index_position_map` goes through the indices once** instead of once for every index
    (each step of `index_iterator` needs property lookups). `big3` -4%, `action2`, `big2` and `action3a` -2%, main
    script -1%. Making the list only once for both calls in `canonicalise` gave nothing more. Covered by the existing
    tests for `canonicalise`.
12. **Fewer copies of single indices in the index maps** (`IndexClassifier::index_map_t`). `action2`, `big3` and
    `action3a` -7%, `big2` -9%, main script -5%; about half of it from each of:
    - entries are made in the map with `emplace`; `insert(value_type(Ex(it), it))` made three `Ex` objects;
    - the comparator is transparent, so that an index is looked up with `find(it)` instead of `find(Ex(it))`, and
      merging into an empty map swaps the two maps.

    The entries and their order stay the same: compared on 10800 random cases, half of them with inconsistent
    indices. Covered by the existing tests.
13. **Cheaper copies of trees** (`core/tree.hh`), in three commits; together `action2`, `big2` and `big3` -3%,
    `action3a` -4%, main script -1%. On `master`, which makes many more copies: main script and `action2` -12%
    (the first two commits alone -4% and -5%).
    - Fix: after a move assignment from an empty tree, the feet node still pointed to the head of the other tree, so
      that the next `set_head` wrote to the wrong tree, or to freed memory. `Ex::operator=` gets there through
      `std::swap`: after `ex=Ex(); ex.set_head(...)`, `ex` did not have the new node. Not known to happen in a
      calculation.
    - Copying a node no longer makes its top node twice (it was made, and then replaced by a second copy).
    - The head and feet nodes are members of the tree instead of being allocated. `swap(tree&)` relinks the nodes, so a
      saved `end()` now stays with its tree object (nothing in `core` relies on that).

    Test: "C++: moving an Ex" in `core/test_internals.cc` (see 14.) covers the fix; `swap`, moves and copies, also with
    empty trees, were tested separately with AddressSanitizer. The branches for the node map change `tree.hh` too, so expect conflicts there
    (mostly `head->` against `head.`).
14. **`Ex` has a move constructor.** `std::move` on an `Ex` and a growing `std::vector<Ex>` made full copies before. The
    nodes, state and history move along, and the source is left empty. No measurable gain. Test: "C++: moving an Ex" in
    `core/test_internals.cc`.
15. **`cleanup_productlike` compares adjacent factors before it looks up `SelfAntiCommuting`**, instead of after it.
    They are rarely identical, so nearly all lookups were wasted. All scripts -4% to -5%. The result cannot depend on
    the order; also compared on 1500 random products. Covered by the existing tests (`tests/algebra.cdb`,
    `tests/basic.cdb`).
16. **Direct-mapped cache in front of the candidate cache** (`Properties::candidates`, `core/Props.hh`). A key (node
    name, property type) has one possible slot in an array; if the slot has another key, the hash table is searched as
    before and the slot is overwritten. Emptied together with the hash table. The larger scripts -5%, main script -3%.
    The size is a constant (24 KB; there is one `Properties` per kernel):

    | Slots | Misses | `action2` | `big3` | `action3a` |
    |---|---|---|---|---|
    | 1024 (used) | 1-3% | -4% | -5% | -5% |
    | 256 | 8-9% | -3% | -4% | -4% |
    | 64 | 27-29% | -2% | -3% | -2% |

    Covered by `tests/properties.cdb` test03-06b, which change properties between lookups.
17. **Fewer copies in xperm** (`core/modules/xperm_new.cc`), which took 9-12% of the run, 45% of that in
    `malloc`/`free`. `big2` and `action3a` -4%, `action2` and `big3` -2%, main script -1%.
    - The candidates in `double_coset_rep` (`alphastruct`) are moved instead of copied when their vector grows, and
      allocate once instead of four times.
    - `one_schreier_orbit` no longer copies every permutation to look up one point in it (most of the gain).

    Checked by running the old and the new xperm on a million random problems (slot symmetries, dummies, repeated
    indices): same results. Also tried: one block of memory per call for all lists of `double_coset_rep`,
    `schreier_vector` and `F1`. This gave 0-2% more for about 80 changed lines, so it was left out.
18. **Two fixes for wildcards in rules**, taken from `claude/pattern-store`. These change results, but only where a
    rule was applied wrongly (also on `master`):
    - what follows a `#` in a rule was not compared: `f(A_{#}, B) -> Q` replaced `f(A_{m}, C)`
      (`tests/substitute.cdb` test136, there test135);
    - the children of a repeated name wildcard were ignored: `A?_{m} A?_{n} -> C_{m n}` turned `D_{p} E_{q} E_{p}`
      into `D_{p} C_{q n}` instead of `D_{p} C_{q p}` (test137, there test136).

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
| **both (the two merges)** | **1.56 s** | **−85%** | 0.71 s | 0.74 s |

With single-symbol matching added, measured later against the two merges (alternating runs, medians;
these times come from a runner with less overhead, so compare them only with each other):

| Variant | main script (12 runs) | small script 2 (6) | small script 5 (6) |
|---|---|---|---|
| the two merges | 1.555 s | 0.475 s | 0.510 s |
| **+ single-symbol matching** | **1.310 s** (−16%) | 0.470 s | 0.500 s |

(First table: the other rows are from the matrix in the investigation report, 5 interleaved rounds. The
last main-script row is 3 runs interleaved with `master` (10.43/10.38/10.35 s against 1.57/1.56/1.56 s,
load 3.5–4.7); its small-script numbers are from the matrix's caches + Lazy_Ex row. All 55 ctest
tests pass on this branch, also with single-symbol matching. Start-up alone is about 0.55 s, so the main script's own work went from
~9.8 s to ~1.0 s.)

### Heavier benchmarks (use these from now on)

The main script now runs in about 1.1 s, a third of it start-up, so heavier scripts were added
(2026-12-24, also private; ask the user). `big2`, `big3`, `big4` apply two or three generators to one or
two fields, with the same steps as the main script. `action2` and `action3a` are the first stages of a
real calculation (4 rules of about 400 terms; the same plus one rule of about 2000 terms). Output
is identical to `master` for every variant. Medians of 2 runs (first three rows) or 5 runs, four
at a time:

| Variant | `big2` | `big3` | `big4` |
|---|---|---|---|
| `master` | 91.1 s | 89.4 s | 15.4 s |
| Lazy_Ex comparator only | 67.0 s | 66.0 s | 12.1 s |
| property caches only | 26.6 s | 26.7 s | 4.71 s |
| the two merges | 9.36 s | 9.87 s | 2.04 s |
| + single-symbol matching | 7.24 s | 7.87 s | 1.71 s |
| + clearing the comparator later | 6.82 s | 7.35 s | 1.61 s |
| + cheaper index classification | 6.05 s | 6.47 s | 1.46 s |
| + finishing terms one by one | 5.11 s | 5.43 s | not measured |
| + quick check of the indices | 4.58 s | 4.62 s | not measured |
| + replacement map, `name{#}` | 4.22 s | 4.13 s | not measured |
| + finishing the children of any node first | 4.21 s | 4.15 s | not measured |
| + names for the multipliers 0, 1 and -1 | 3.87 s | 3.79 s | not measured |
| + index positions in one go | 3.76 s | 3.67 s | not measured |
| + fewer copies of indices | 3.44 s | 3.44 s | not measured |
| + cheaper copies of trees | 3.35 s | 3.35 s | not measured |
| + comparing factors before `SelfAntiCommuting` | 3.21 s | 3.26 s | not measured |
| + direct-mapped cache for properties | 3.00 s | 3.07 s | not measured |
| **+ fewer copies in xperm** | **2.85 s** | **2.99 s** | not measured |

(Last eleven rows: measured later, 2 or 3 runs at a time, each against the row above it, which then gave 6.09 s and
6.45 s, 5.23 s and 5.55 s, 4.58 s and 4.60 s, 4.12 s and 4.10 s, 4.19 s and 4.16 s,
3.84 s and 3.81 s, 3.77 s and 3.67 s, 3.45 s both,
3.38 s and 3.41 s, 3.14 s and 3.22 s, and 2.98 s and 3.06 s.)

| Script | `master` (1 run) | up to index classification | finishing terms one by one | quick check of the indices | replacement map, `name{#}` | children first, multipliers 0, 1 and -1, index positions | fewer copies of indices | cheaper copies of trees | comparing factors before `SelfAntiCommuting` | direct-mapped cache for properties | fewer copies in xperm |
|---|---|---|---|---|---|---|---|---|---|---|---|
| `action2` | 38.9 s | 3.5 s | 3.2 s | 2.8 s | 2.5 s | 2.2 s | 2.0 s | 2.0 s | 1.9 s | 1.8 s | 1.8 s |
| `action3a` | 170 s | 15.8 s | 13.7 s | 11.4 s | 10.4 s | 9.1 s | 8.4 s | 8.2 s | 8.0 s | 7.6 s | 7.3 s |

For every change use `action2` and `big3` (only about 7% start-up and Python); before a commit also
`action3a`. Of the example notebooks, `kerr` is no use here: about 89% of it is the sympy bridge.

The profiles below were taken before single-symbol matching was added.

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

## Memory use of the caches (measured 2026-12-24: small, no cap needed)

Sizes at exit, from temporary counters in a scratch build (allocator block sizes; output identical
to `master`):

| Cache | main script | small script 2 | small script 5 |
|---|---|---|---|
| cast cache | 395 KB | 309 KB | 374 KB |
| candidate cache | 97 KB | 43 KB | 73 KB |
| comparator pool | 0.8 KB | 0.4 KB | 0.6 KB |

Peak RSS of the main script (median of 5): `master` 154.0 MB, `Lazy_Ex` only 154.3 MB, caches only
155.4 MB, this branch 155.1 MB; single runs vary by 1-2 MB. Start-up alone is about 108 MB.

- The candidate cache ends the main script with 1152 entries for 93 names. It is bounded by
  (distinct names) x (property types), so it does not grow with the length of an expression;
  roughly 5 KB per name at worst. 88% of the entries are empty lists, but dropping those would save
  only 65 KB and lose the immediate "no such property" answer.
- The cast cache has 17942 entries over 611 property objects (at most 61 each), so it is bounded by
  about 1 KB per declared property.

## Repeated tests of the same terms (`repeat=True`)

`repeat` traversed the whole expression until a pass changed nothing, so every term which was already
done got tested against all rules again. Counted in a scratch build (exactly the same term, already
tested without a match in the same call):

| Script | terms tested | of which repeated | part of the time in `substitute` |
|---|---|---|---|
| `action3a` | 104900 | 49% | 40% |
| `big3` | 27900 | 45% | 39% |
| `action2` | 33900 | 41% | 28% |
| main script | 4000 | 35% | 27% |

`Algorithm::apply_until_stable` now finishes the children of a node one by one, then acts on the node itself, and
starts again with the result if that changed it. Only for algorithms which declare `finish_children_first()`, at
the moment only `substitute`.

The first version (7bdeb689) did this only for the terms of a sum, with the old passes inside each term.
Medians for that version, 3 runs at a time (`action3a`: 1 run), output identical to `master`:

| Script | before | after |
|---|---|---|
| `action2` | 3.71 s | 3.22 s (-13%) |
| `big2` | 6.09 s | 5.11 s (-16%) |
| `big3` | 6.45 s | 5.43 s (-16%) |
| `action3a` | 16.71 s | 13.72 s (-18%) |
| main script | 1.20 s | 1.10 s (-8%) |

With one term which needs 40 rewrites in a sum of 4000, `substitute` goes from 0.61 s to 0.016 s.

The general version does not depend on the type of the node. This was the user's choice because of that, not
because of speed: it takes 1-3% longer than the first version in `action2`, `big2`, `big3` and `action3a`, and the
same in the main script. Output of these scripts is still identical to `master`.

- **Changes behaviour** if a rule matches a halfway stage of something below it. `A D` with
  `{A -> B, B -> C, B D -> E}` gives `C D`, and `E` on `master`: `A` is finished before the product gets its turn.
  The same for `f{A}` with a rule for `f{B}`, and for sums (`A + B` with `{A -> C, C -> D, C+B -> X, D+B -> Y}`
  gives `Y`, and `X` on `master`). Use separate calls of `substitute` if the order matters.
- Random expressions against `master` (2000, leaving out those which crash `master`): different in 11 of 986 cases
  with rules for single names, and in 24 of 906 cases with one product rule added. Those looked at were due to the
  order, to `0**0` (depends on whether the base or the exponent vanishes first), or the same value with
  the numerical factors written differently.
- Rules which never finish on a node by itself (`A -> C, C -> A`) are not stopped by a rule for the parent which
  happens to match in between.
- Alternative which was tried: keep the passes, but remember the addresses of the finished terms and skip those.
  Equally fast, and always the same result as `master`. Not chosen because of the bookkeeping (stored
  node addresses have to stay valid), and because finishing one part after the other fits better with a later per-term
  "Simplify" or with parallel processing.
- Other algorithms (`distribute`, `canonicalise`, ...) spend hardly any time on terms they had already
  finished with, so a combined "Simplify" would gain little from avoiding repeated tests.
- This needed a fix in `apply_deep`: when the node it was asked to act on got replaced by zero, the zero
  was propagated beyond that node.
- Not fixed here: `propagate_zeroes` erases the top node if that is a power of which the exponent vanishes, so
  `substitute($B**A$, $A -> 0$)` crashes without `repeat=True`, as on `master`. To be fixed upstream.

## Quick check of the indices

After every change `rename_replacement_dummies` looks at the replacement. This took 21% of `action3a` and
19% of `big3`, nearly all of it in classifying the indices. It never had to rename anything in the 130000
calls from `collect_terms`, `sort_product`, `distribute`, `eliminate_kronecker` and `rename_dummies` in
the heavier scripts, but it is what reports inconsistent indices.

`surely_consistent` goes through the expression with short lists of index names, without allocating memory or
copying trees. It answers "certainly consistent" or "do not know"; in the latter case the full check runs
as before and reports the error, if there is one. It does not know for: the same index three times, a pair
with both indices up or both down, a pair which also occurs elsewhere in the product, terms with different
free indices, wildcards, indices with a multiplier, more than 64 different indices. In the four heavier
scripts it settles 99.3% of 204000 checks. **It has to follow when `classify_indices` gets stricter.**

| Script | before | quick check | instead: skip the check in the five algorithms |
|---|---|---|---|
| `action2` | 3.34 s | 2.76 s (-17%) | -13% |
| `big2` | 5.23 s | 4.58 s (-12.5%) | not measured against "before" |
| `big3` | 5.55 s | 4.62 s (-17%) | -13.5% |
| `action3a` (1 run) | 14.06 s | 11.35 s (-19%) | -15% |
| main script | 1.15 s | 1.03 s (-10.5%) | not measured |

- Skipping (returning `l_applied_no_new_dummies`) also loses 13 of 19 errors in a set of wrong expressions, and
  leaves `F_{m} (A_{m} B^{m} + A_{m} B^{m})` with an index which occurs three times. Do not do that.
- Checked by running both checks side by side in a scratch build: about 650000 calls (test suite, heavier
  scripts, random expressions), of which 144000 with an error; the quick check accepted none of these. Five
  versions of it which were broken on purpose were all found by this comparison, and by test10.
- The lists first had room for 24 names. In a complete calculation of the user (2026-12-26) products have more dummy
  indices than that: the quick check gave up on 12% of the checks in a sample of 4000 terms. With 64 names (`11b1b8f2`)
  it settled all of them, and the last stage of that calculation went from 229 s to 211 s (on `claude/devel-label`).
  No difference for `action2`, `big3` and `action3a`.

## Replacement map

`subtree_compare` was called 221 million times in `action3a`, 55% of it only to order the replacement map of
`Ex_comparator` (what was matched to which index or pattern) and 26% to order the maps of indices. Counted for the
replacement map in `action3a`: 43 million times cleared (95% empty), 42.5 million copies (86% of them restoring an
unchanged map after a factor did not match), 21 million searches (79% in an empty map), at most 21 entries.

Alternatives, medians against the version before (3 runs at a time):

| Replacement map | `action2` | `big3` | `action3a` | main script |
|---|---|---|---|---|
| `std::map`, by address of the name | -3.4% | -3.9% | -3.3% | not measured |
| `std::unordered_map` | -6.1% | -7.7% | -6.6% | -3.8% |
| `boost::container::flat_map`, by address | -6.8% | -8.0% | -6.5% | -5.6% |
| unsorted vector | -7.2% | -9.1% | -7.6% | -5.6% |
| `flat_map`, restore only if changed | -7.9% | -9.0% | -7.5% | -6.5% |
| **the same, and `name{#}` without comparator** | **-8.6%** | **-10.0%** | **-8.8%** | **-6.5%** |
| vector, undo by truncating, and `name{#}` | -9.0% | -11.0% | -9.3% | -6.5% |

- The vector is slightly faster, but needs a container class of our own. `std::flat_map` needs C++23, and
  `boost::unordered_flat_map` needs Boost 1.81 (we require 1.71; only tested with 1.92).
- Comparing the sizes is enough to see whether a map changed, because matching only adds entries.
- The order now differs from run to run. Only `\indexpairs` goes through the whole map, and it counts equal
  pairs. `evaluate` uses the first match in `index_value_map`, so that remains a `std::map` ordered by text.
- The maps are private. `substitute` and `evaluate` use `matched_to`, `object_matched_to` and `value_of_index` of
  `Ex_comparator`, so that `Lazy_Ex` is only used inside `Compare.hh/.cc`.

## Multipliers 0, 1 and -1

Multipliers are iterators into `rat_set`, in which every value is stored only once. `it->multiplier==rat_one` is
therefore the same as `*it->multiplier==1`, but the latter first builds a GMP fraction for the 1. The three
names are the user's idea; they are defined right after `rat_set`, so that these exact values get the entries, and
not e.g. `1.0`. Medians, 1-4 runs at a time, output identical to `master`:

| Script | before | names, `cleanup_numericalflat` | also the other comparisons |
|---|---|---|---|
| `action2` | 2.69 s | 2.39 s (-11%) | 2.38 s (-12%) |
| `big2` | 4.35 s | 4.00 s (-8%) | 3.97 s (-9%) |
| `big3` | 4.41 s | 4.01 s (-9%) | 3.97 s (-10%) |
| `action3a` (1 run) | 10.67 s | 9.63 s (-10%) | 9.52 s (-11%) |
| main script | 1.05 s | 0.99 s (-6%) | 0.97 s (-8%) |

- Use these names for new code which compares the multiplier of a node with 0, 1 or -1. This is also correct for
  fractions which are not reduced: GMP says that `0/5` is not equal to `0` (it compares numerator and denominator),
  but `rat_set` compares by value, so that both have the same entry.
- It does not work for a `multiplier_t` which is not in `rat_set`, such as a local variable.
- `flip_sign` only switches the entry for 1 and -1; use it instead of `multiply(..., -1)`.
- The display code still compares by value; it only runs when something is printed.

## Pattern labels (branch `claude/devel-label`)

Nodes can carry a label: the number of the pattern of the subtree in the `PatternStore` of the
kernel. A pattern consists of the names of the nodes, with these exceptions: of an index only the
type counts (the `Indices` set, a coordinate or number, or not declared), multipliers are left out, and all sums have the same
pattern, and so have all products (in the position of an index they count as indices). The aim is to skip comparisons of objects whose labels show
that they cannot match. This is the node map work without the map, and with labels computed on
request (`kernel.patterns->pattern_of(it)`) instead of after every change.

- **Writing to nodes.** The data of a node can only be read through iterators. Use `set_name`,
  `set_parent_rel`, `set_bracket`, `flip_parent_rel` or `modify`. The multiplier and `content` can
  still be changed directly, as labels do not depend on them.
- **Clearing.** A change clears the labels which depend on the changed node: its own and those above
  it, up to the first one which is not set or which belongs to a sum or product. This works because
  a label is only set after those it depends on. All other labels are kept, also when nodes are copied or
  moved, so a term which is moved around is not labelled again.
- **Below an index** sums and products do pass on changes, as the type of an index can depend on
  everything below it.
- **Properties.** The label contains the generation of the store, which is different for every store
  and changes with the properties. Older labels, and those of another kernel, are computed again.
- **Not in the tree walk.** A label of a sum or product says nothing about the labels below it; to
  have labels on the whole tree, request them for every node.
- **Checking.** Configure with `-DCADABRA_DEBUG_LABELS=ON`: every step of an algorithm then
  recomputes all labels and compares. The random test in `test_internals.cc` does so for all operations
  of `tree.hh`.

Cost of the labels alone, before anything used them (medians, against `claude/devel`; `benchmarking5` is short
and one step of the clock is 2%):

| script | labels never requested | label of every visited node requested | eager labels and node map |
|---|---|---|---|
| `benchmarking5` | +1.9% | +1.9% | |
| `action2` | +0.6% | +1.7% | +11% |
| `big2` | -0.7% | +0.7% | +17% |
| `big3` | +0.3% | +1.7% | +18% |
| `action3a` | +0.4% | +1.5% | +19% |

### Labels in `substitute`

- `PatternStore::could_match(rule, object)` tells whether an object with one label could be matched by (a part of) a
  rule with the other. It walks the two patterns together, once per pair, and then remembers the answer. It has to
  allow everything `Ex_comparator` does; e.g. `A_{m}` can match `A(1)` if the position of `m` is free.
- `RuleTable` lists, for each label, the rules which could match, so most nodes are done after one lookup. For a
  product or sum, it collects which factors of the rules occur (one bit for each), and a rule is only tried if
  all its factors do, twice if it needs two of the same pattern. Tables are found by the labels of the rules,
  not by the rules as an object, so changing a rule cannot leave an outdated table.
- `match_subproduct` and `match_subsum` skip factors and terms whose label cannot match.
- Not used with `set_value_matches_index` (`evaluate`), nor when an expression is substituted into itself.
- With `CADABRA_DEBUG_LABELS`, everything which is skipped is compared anyway, and must not match.

Medians of 3 runs, against `claude/devel`. "Names" is the same table, but only looks at the names of nodes and factors:

| script | `claude/devel` | rule table (`claude/devel-proposals`) | names | labels |
|---|---|---|---|---|
| `action2` | 1.81 s | 1.56 s (-14%) | 1.54 s (-15%) | 1.39 s (-23%) |
| `big2` | 2.90 s | 2.69 s (-7%) | 2.61 s (-10%) | 2.41 s (-17%) |
| `big3` | 3.01 s | 2.75 s (-9%) | 2.70 s (-10%) | 2.54 s (-16%) |
| `action3a` | 7.41 s | 6.56 s (-12%) | 6.36 s (-14%) | 5.93 s (-20%) |

`benchmarking5` (0.56 s) does not change measurably.

**Looking for the patterns of a rule in the tree instead?** In `action3a`, 2.47 of the 2.54 million visited nodes have
no rule for their label. Visiting nodes takes at most 120 ms (2%) in total, and that is the most that a map
from labels to nodes could save in `substitute`, before its upkeep. Only 13 of the 196 calls (11 ms) have no candidate at all.

**Contractions** (`057de58b`). Many rules are contractions, such as `\eps_{\alpha \beta} \eps^{\beta \gamma}`. In a product with
many similar factors, the factors of the rule are nearly always there, but not contracted that way. In 20,000 terms of a
complete calculation of the user, 749,000 rules were tried on products and 55,000 matched; only 91,000 had a needed
contraction at the right children.

- Each contraction between two factors of a rule (label and child of both ends) has a bit in `RuleTable`. They are part of the key
  of the table, as rules with the same labels can have different contractions.
- For a product, they are collected when the first rule has all its factors. A rule is only tried if all its contractions
  occur. Positions of indices are not looked at; that would only take the 91,000 to 85,000.
- They are not stored with the label of the product, as they change when an index is renamed, and labels do not.
- Factors of a rule with a pattern for any number of children, or with an index such as `m#`, are left out: there we do not
  know which child an index will match, or whether equal names are the same index.
- With `CADABRA_DEBUG_LABELS`, rules skipped for this reason are tried anyway, and must not match.

The largest `substitute` of that calculation went from 63.5 s to 46.3 s, all of them together from 147.6 s to 122.0 s, and
the calculation from 503 s to 479 s (one run of each, side by side). The script used for this timing also ran
`collect_terms` after every algorithm, which the notebook of the user does not do, in both runs. So the totals are too
high; the difference should be about right. With this corrected the calculation takes 391 s, and 651 s for the version
without the changes to xperm, the preprocessor and contractions. `action2`, `big2`, `big3` and `action3a`: 2-4%.

When wrapping algorithms in Python to time them: `post_process` is looked up in the scope of the caller, so a wrapper in
another module can change which one runs. When timing long runs, use `time.monotonic`: on macOS it stops while the computer sleeps, and `time.time` does not.

### Labels in property lookups

In `big3` and `action3a`, about 85% of the property lookups find nothing after one step in the candidate cache (~10 ns), and those
with a simple pattern take 15-25 ns; labels cannot improve on that. The expensive ones (0.5-2 us) match a pattern such as
`\delta^{m}_{n}`, or look for a common property of two objects. Their results are now kept, by label.

- The key is `PatternStore::position_label`: the label and the positions of the children. Without the positions, up to 40% of the
  lookups of a property would get a wrong answer from an object with the same label.
- It is only used if the result cannot depend on anything else (`position_label_suffices`). Each pattern has to be
  `name{#}` or have only indices, with different names, which are not coordinates or numbers and cannot take
  values other than numbers. Nodes with coordinates, numbers, or brackets around a child are always looked up in full.
- Properties inherited from children are found in the children, as before.
- The results are part of the candidate cache, so they go when the properties change.
- With `CADABRA_DEBUG_LABELS`, each result found by label is compared with a full lookup.

This takes property lookups in `action3a` from about 700 ms to 160 ms. Medians of 3 runs:

| script | `claude/devel` | labels in `substitute` | and in lookups |
|---|---|---|---|
| `action2` | 1.79 s | 1.36 s (-24%) | 1.20 s (-33%) |
| `big2` | 2.86 s | 2.39 s (-16%) | 2.02 s (-29%) |
| `big3` | 2.98 s | 2.49 s (-16%) | 2.08 s (-30%) |
| `action3a` | 7.30 s | 5.79 s (-21%) | 5.19 s (-29%) |

**What is left for labels.** Comparing objects takes 670 ms of 5.0 s in `action3a`, but about 400 ms of that compares the names
of indices in the maps of `IndexClassifier`, which labels leave out on purpose. Most of the rest are factors which do match. Only about 60 ms
(`cleanup_productlike`, `sort_product`, `collect_identical_tensors`) could be skipped by label.

## Signs from moving indices

`can_swap` works out whether two factors commute. Most of its time (about 80%) went into `can_swap_ilist_ilist`, which
looked up `Indices` and `CommutingBehaviour` for both indices of every pair, though the result only depends on indices
which have been declared to commute, anti-commute or not commute, which is rare. It now collects those first, and is
done if the first object has none. Medians: `big2` 2.86 to 2.77 s (-3%), `big3` 2.98 to 2.91 s (-2%), `action3a` 7.31 to 7.22 s
(-1%), `action2` within the noise (-0.6%).

Not changed: for two objects which are not products or sums, `can_swap` returns 1 at the end instead of the sign from the
indices, so for those only non-commuting indices have an effect.

## Comparing names of indices

`IndexClassifier` compares the names of indices many times, in its maps and in `determine_intersection`. Two small changes in
`Compare.cc`, which do not change any result:

- `subtree_compare` first tests whether the multipliers differ (two pointers), which is rare, and only then whether they
  matter, for which it has to look at the text of both names (number, wildcard).
- `subtree_exact_equal` returns at once if the names differ and wildcards are taken literally. Names are unique, so this
  does not need their alphabetical order.

The maps still compare names alphabetically, since their order can affect the output. Medians of 3 runs:

| script | before | multipliers | both |
|---|---|---|---|
| `action2` | 1.79 s | 1.74 s (-3%) | 1.72 s (-4%) |
| `big2` | 2.77 s | 2.70 s (-3%) | 2.56 s (-8%) |
| `big3` | 2.92 s | 2.83 s (-3%) | 2.77 s (-5%) |
| `action3a` | 7.22 s | 7.09 s (-2%) | 6.94 s (-4%) |

## Zero terms in long sums

`Algorithm::propagate_zeroes` removes a term which has become zero from a sum, and has to know whether the sum has more than
two terms. It counted all of them, which takes quadratic time if many terms of a long sum vanish. It now stops at three.
`action3a` 6.92 to 6.79 s (-2%); no difference for `action2`, `big2` and `big3`.

## Looking up names in a Python scope

`scope_has` tells whether a Python scope contains a name, e.g. `__cdbkernel__` whenever the kernel is needed. It went through
the whole dictionary, converting every key to a `std::string`; it now asks the dictionary. This matters for Python code
with many operations on small expressions, and more so if many names are defined: `action3a` 6.76 to 5.85 s (-14%), and
about 1% or less for `action2`, `big2` and `big3`. Keys which are not strings are now ignored; converting them could give an error.

## Brackets when printing long sums

`DisplayTerminal::needs_brackets` looked up the position of every node it prints, by counting from the first child, so
printing a long sum took quadratic time. Only the children of a `\frac` need it, so it is now looked up only for those.
In a profile of `big3` this takes `needs_brackets` from 258 ms to 1 ms (-10% in total); 1-2% or less for the others.

Tried and dropped: in `apply_deep`, skipping the depth of a node until something has changed, and comparing the name with
`\ldots` by pointer in `Ex::is_hidden`. The time moved to `tree::parent`, without a measurable gain.

## Canonicalising terms with many arrangements

Found with a complete calculation of the user (2026-12-26; sums of up to 800,000 terms), where 90% of `canonicalise`
was spent in xperm. The benchmarks above hardly show this: their terms have few arrangements. In a sample of the
large sum there were about 290 per term.

`double_coset_rep` fixes the slots one by one, and keeps all candidates which are still possible. For each it stored
an element `s` of the slot symmetries, an element `d` of the dummy symmetries and the list of slots which led to it,
and computed the configuration `s.g.d` from these in every step. Two changes (`87a59751`):

- Only `s.g.d` is kept. The next candidates are `u.(s.g.d).v^-1`, in which `u` and `v` only depend on the step and on
  one point each, so they are computed once per step.
- If a configuration appears with both signs, the term is zero. This was found by comparing all positive with all
  negative ones. The class `configurations` now does this with a hash table, which also drops duplicates (about 3%).

Results for `canonicalise` on `claude/devel-label`: 207 s -> 49 s for 472,208 terms, and 326 s -> 90 s for the
complete calculation. The whole calculation went from 759 s to 512 s, but the script used for this timing also ran
`collect_terms` after every algorithm, which the notebook of the user does not do; so these totals are too high, and
the times for `canonicalise` a little. All results are the same; also for 900,000 random cases with
metrics of each kind and repeated indices, comparing the old and the new function.

## Reading long sums

The preprocessor keeps the parts of a sum which it has read in `cur.parts`. For every term it puts `cur` on the stack
`accus` and takes it off again, and both copied all earlier terms: quadratic in the number of terms. The original is
cleared or removed right after, so `cur` is now moved (`654ebf72`, four lines in `PreProcessor.cc`). Note that `erase()`
does not reset `is_index`, which still works because moving leaves the simple members as they were.

8000 terms: 3.26 s -> 0.24 s. A rule with 13,268 terms (2.8 MB): 9.3 s -> 0.29 s. The time is now linear.

## Candidates for further squeezing (not done; estimates)

1. **Single-node pattern fast path in property lookups.** Done, see above: 0.25 s on the main
   script.
2. **Comparator reset cost.** `destroy_comparator` → `reset()` clears five containers on every
   lookup (~4% before single-symbol matching). Mostly done for the replacement map, see above.
3. **Allocation churn** (`malloc`/`free` 12.5%): small allocations in matching (comparator maps,
   temporary `Ex`). A pmr arena per algorithm call, or reusing containers, could help.
4. **String-keyed ordered maps** (~7%): maps ordered by name compare the strings
   (`nset_t` iterators compared by their text). Where order does not matter, compare the interned
   iterators/pointers instead, or use hash maps.
5. **`rename_replacement_dummies` / `classify_indices`** (15% inside `substitute`): index
   classification per replacement. Mostly done, see above (moving map entries, quick check, fewer copies).
6. **Start-up**: importing sympy and matplotlib takes 0.27 s per process. Not a target (user's
   decision, 2026-12-24): it is a one-time cost which only shows because the test scripts are small.
7. **`subtree_compare`** (10.5% self): the core comparison; most calls came from ordering maps.
   Done for the replacement map, see above; the maps of indices are left (26% of the calls, 4.5% of the time), but
   their order can decide which dummy names are chosen.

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
