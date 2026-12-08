## Repository Map

A full codemap is available at `.slim/codemap/codemap.md` (local only, git-ignored).

Before working on any task, read `.slim/codemap/codemap.md` to understand:
- Project architecture and entry points
- Directory responsibilities and design patterns
- Data flow and integration points between modules

For deep work on a specific folder, read the mirrored map at `.slim/codemap/<folder>/codemap.md`
(e.g. `src/render/` -> `.slim/codemap/src/render/codemap.md`).

If the maps are missing or stale, regenerate with the `codemap` skill.

## Testing Rules

- Test behaviour through the public C ABI / JS API only (create, set props, inject input, check results). Never test internal classes or private state.
- No hardcoded counts or exact values (function counts, pixel-exact coordinates, internal fields). Check ranges, signs or before/after relations instead.
- During refactors, delete obsolete tests instead of porting them; add a few new tests after the refactor settles. Never change framework code just to keep an old test passing.
- If a test still fails after 10 minutes of work, decide whether it is obsolete: if yes delete it; if not, stop and report the exact failure.
- Two tiers: smoke tests (a few cases per module, seconds) run on every commit and gate CI; golden/scenes/bench are manual or pre-release only.
- Lanes run only the test file(s) of the module they touched. The full suite and CI run once at the end, by the orchestrator.
- Keep unit tests small: about 10-20 cases and under 500 lines per module file.

## Local First

- Build, install and test locally (build dir + `cmake --install` to a local prefix). Commit locally; do NOT push.
- The orchestrator pushes, waits for CI and tags a release once, after the local work is done.
- A test that is obsolete or no longer applicable is deleted (with its golden baseline), never adapted or ported.
- Release notes live in `.github/release-notes.md` and hold ONLY the current release (recent changes + caveats); replace the file for each release, do not accumulate history (GitHub release pages keep it).
