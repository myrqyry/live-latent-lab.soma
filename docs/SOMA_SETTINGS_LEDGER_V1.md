# Soma settings ledger ABI v1

Optional cooperative native interface for OBS plugins and local tooling. On
the OBS GUI/control thread, after the Soma dock is registered, find module ID
`live-latent-lab-soma` using `obs_get_module`, resolve `soma_ledger_v1` via
`os_dlsym(obs_get_module_lib(module), ...)`, and invoke:

    bool soma_ledger_v1(obs_data_t *request, obs_data_t *response);

Both objects are distinct, caller-owned, and remain owned by the caller.
Resolve on every invocation and never retain the function pointer. Do not
call during teardown, from audio/render threads, or in a headless host. No
callbacks or borrowed response storage cross the ABI.

All requests have integer `version=1` and string `op`. Responses have
`version=1`, boolean `ok`, string `state` (`ok`, `invalid`, `error` or
`rejected`), string `error`, and string `result` containing compact JSON.
`ok` means the operation was understood and completed, not that a drift or
empty-ledger check was true; inspect the `result` JSON.

| op | Additional input | Result |
| --- | --- | --- |
| `status` | none | Offline machine/pointer summary |
| `show` | `which` (`latest` or `good`), optional `machine` | Stored snapshot surface and hashes |
| `verify` | none | Offline snapshot/pointer/receipt integrity report |
| `capture` | `reason` (max 128), optional `canary` receipt path | Captures live stable inventory |
| `diff` | `which` (default `good`), optional `machine` | Live drift vs stored pointer |
| `inventory` | none | Current live stable inventory object |

Unknown ops return `false`. Validation failures return `true` with
`state=invalid` or `state=error`. The ledger stores state under the module's
OBS config `ledger` directory, shared with the standalone CLI's `ledger`
group. No model, network or OBS output action is performed. Capture happens
only on explicit caller request, never automatically on load or frontend
events.

## Stable content vs diagnostics

Live inventories are built on the GUI/control thread from machine facts,
OBS configuration, scene names and public audio input routing/gain:

- `machine`: hashed host identity, architecture, CPU model, logical
  processors and RAM GiB where available; GPU model/VRAM belongs to the
  inventory schema but is not collected by the current live probe;
- `obs`: version, profile, scene collection, canvas/output dimensions,
  fps rational, audio sample rate/speaker layout and scene names;
- `audio_inputs`: input name, mute state and linear gain.

Deliberately excluded from the decision surface: broadcast activity,
program scene, performance counters, output paths and counters, scene/source
UUIDs, logs, historical log/crash findings, recording health, media probe
diagnostics and every credential-like key. This prevents routine probing and
live show state from creating drift. Persisted snapshots and receipts are
redacted and refuse remaining secret markers.

## Canary binding

`record:canary` receipts are version 2 and carry the `machineKey` and
`settingsHash` of the inventory they proved. `capture` with `canary` only
advances `last-known-good` when the receipt is a passing (`WORKS`) receipt
stored in the ledger receipts directory and matches the exact captured
machine and settings snapshot. A receipt for a different configuration is
refused.
