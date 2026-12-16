# Native OBS plugin

Use skills/README.md to select the narrowest project-local SKILL.md. Before changing native code or CI, read the applicable sections of docs/ENGINEERING_GUIDE.md. Inspect the matching SDK headers, actual source and existing tests before applying a pattern.

Keep source IDs and user settings stable. Test real callback behavior and the staged module, not just compilation. Preserve user assets and existing build contracts; use isolated test profiles.

Use obs-plugin-ci for shared SDK and packaging mechanics; extend caller-specific verification for the actual features. Do not publish or replace a live OBS module merely because a build passes.

Read .meristem/PROJECT.md before nontrivial changes.
