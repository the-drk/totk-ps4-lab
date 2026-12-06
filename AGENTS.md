# Working rules

- This is an integration laboratory, not a playable game port. Keep that distinction explicit.
- Never modify sibling projects, the external PS4 kit, or `refs/` as part of routine work here.
- Read an upstream's contribution instructions before modifying a separately authorized fork.
- Do not import game code, assets, keys, firmware, saves, generated game source, or game shaders.
  Keep private work in ignored directories. Never print key values.
- Original scaffold code is MIT. Preserve per-component licenses and attribution for any future reuse.
- Use Jaguar `btver2`, no AVX2/FMA assumptions, no enhanced-Pro-only path by default.
- Do not remove kit stdio wrappers or image guards. Do not enable aggressive scheduling,
  memory compression, lazy mapping or GPU changes without isolated tests.
- A successful compile is not evidence of correct console execution or playable performance.
- Never auto-install SDKs, fetch games, upload packages, deploy to a console, or publish releases.
- Checks: `python3 -m unittest discover -s tests -v`, `python3 tools/lab.py guard`.
