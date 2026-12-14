# Upstream compatibility tracking

SNSextras replaces, extends or reads parts of other mods. Each such point is a **touchpoint** with a **label**.

- `compat/upstream.json` records, per upstream mod, the version the code was built against and, per touchpoint, what
  the code relies on:
  - hashes of upstream files we replace (`override`) or build on (`extends`, `vendored`);
  - symbols that must still exist (`reads`, `api`): decorator names, StorageUtil keys, script properties, DLL exports,
    JSON fields;
  - field lists we mirror (`mirrors`), such as M.A.R.A.S's `ttm_event` fields;
  - file names the DLL detects (`detects`).
- Every repo file that relies on a touchpoint carries its label as a comment tag, `SNX:<LABEL>`, for example
  `SNX:MARAS-REL-0010`. Searching for the label finds every place to revisit.
- `compat/check.py` compares a new upstream release against the baseline and lists what changed, by label, with the
  files to revisit.

Upstream ids: `skyrimnet`, `skyrimnet-devkit`, `ostimnet`, `ded`, `fmr`, `severactions`, `maras`.

## When an upstream mod updates

1. Extract the new release into an empty folder. Keep the previous release's folder if you still have it.
2. Run the check (Python 3.9 or later, no packages):

   ```
   python3 -I compat/check.py --upstream maras=NEW_FOLDER --old maras=OLD_FOLDER
   ```

   Several `--upstream` options can be given at once. Without `--old`, changed files are reported without a diff.
3. Work through every label that is not `OK`:
   - `CHANGED` on an `override`: upstream changed the file we replace. Read the diff, then port what matters into our
     replacement (the `revisit:` lines name it), keeping our timing or gating.
   - `CHANGED` on `extends` or `vendored`: re-read the upstream file; for vendored headers copy the new ones in.
   - `SYMBOLS-MISSING`: a name the code uses is gone or renamed. Find the new name upstream, update the tagged files.
   - `SET-CHANGED`: a mirrored field list changed (for example M.A.R.A.S's `ttm_event` fields). Update the copy in the
     tagged file.
   - `MISSING`: the file moved. Fix the glob in `compat/upstream.json` and check again.
4. Run the prompt tests (`tests/prompts/README.md`), then rebuild with CI.
5. Record the new baseline:

   ```
   python3 -I compat/check.py --upstream maras=NEW_FOLDER --update-baseline --version maras=2.12.0
   ```

Run `python3 -I compat/check.py` with no options to lint. It checks that every label in the manifest is used in the
repo and every tag in the repo is defined. A new touchpoint needs both a manifest entry and tags in the files that
rely on it.
