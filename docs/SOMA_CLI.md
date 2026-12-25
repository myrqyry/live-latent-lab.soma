# Soma CLI 0.1.0

A local-first, standalone Qt Core/Network program for the headless parts of
Soma. It does not load OBS, launch models, send messages to streaming
chat services, invoke MCP tools, or execute saved OBS workflows. Explicit
text chat with a configured local model endpoint is supported. The dock retains reviewed execution
authority. No automatic provider or cloud fallback.

## Build

From the repository root (CMake 3.20+, C++17, Qt6 Core and Network; Python 3
only for the CLI subprocess tests):

    cmake -S src/cli -B build-cli -DCMAKE_BUILD_TYPE=Release
    cmake --build build-cli --parallel 2
    ctest --test-dir build-cli --output-on-failure
    cmake --install build-cli --prefix "$PWD/build-cli/stage"

Use an external build directory if local storage is limited. The ordinary
Soma build also includes the target (SOMA_BUILD_CLI=ON). Disable it with
SOMA_BUILD_CLI=OFF. STARTER_SHARED_PACKAGE=ON excludes the CLI target
entirely; the OBS module package and resources do not acquire a CLI binary.
The ordinary build compiles the target but does not install it into the
module stage. Use the standalone install command above for the CLI.

## Discover and use

    soma-cli --help     # or -h
    soma-cli --version  # or -V
    soma-cli schema
    soma-cli schema agents save
    soma-cli models list --json --fields name,model --limit 10
    soma-cli models scan --dir /absolute/model/directory
    soma-cli skills list --json
    soma-cli workflows list --json
    soma-cli diagnose log --file /absolute/path/to/log.txt
    soma-cli diagnose log --latest
    soma-cli diagnose log --previous
    soma-cli ledger status --json
    soma-cli ledger capture --input inventory.json --reason before-change
    soma-cli ledger diff --input inventory.json --which good
    soma-cli overlay options --view chat --json

The nine command groups are models (list/scan/save/remove), agents
(list/get/save/remove), skills (list/enable/disable/import/remove),
workflows (list/get/remove), diagnose (log/crash/recording), ledger
(status/show/verify/capture/diff/canary), overlay
(options/draft/url/patch), server (models/chat/mcp-list) and schema.
Use schema for the exact supported flags, operand counts and input fields.
Fields projection uses dot paths; unknown fields are rejected. Lists default
to `--limit 50` (range 1–256). They return `data.items` with
`meta.total`, `meta.truncated` and `meta.next_cursor` when applicable.
Pass `--cursor <token>` to advance to the next page. The
opaque cursor is an offset into a fresh bounded result, not a durable
snapshot. Model discovery is the existing bounded nonrecursive GGUF
header/filename scan, not weight validation or inference qualification. `diagnose log` requires
exactly one of `--file`, `--latest`, or `--previous`.

### Storage and mutation

By default the CLI uses the conventional platform OBS plugin config path.
Set SOMA_CONFIG_DIR or --config-dir explicitly for portable or isolated
OBS profiles. The explicit flag wins. Files are model-profiles.json,
agent-profiles.json, agent-skills.json and workflows.json, shared with the
dock. Store readers and writers retain their existing validation,
capacity bounds, compare-before-write locks and atomic QSaveFile commits.
CLI reads do not create missing config directories. A running dock may
need to reload its cached store; the CLI does not synchronize a running
widget or forcibly override a concurrent writer.

Examples with a disposable directory (replace it deliberately when working
on the real profile):

    printf '%s' '{"name":"Producer","persona":"Concise assistant"}' |
      soma-cli agents save --config-dir /tmp/soma-example --input - --dry-run

    printf '%s' '{"name":"Producer","persona":"Concise assistant"}' |
      soma-cli agents save --config-dir /tmp/soma-example --input -

    soma-cli agents remove PROFILE_ID --config-dir /tmp/soma-example --dry-run

    soma-cli agents remove PROFILE_ID --config-dir /tmp/soma-example --yes

Model save accepts name, executable and model paths plus optional
gpu_layers, context, threads, no_thinking, embedding, projector,
mtp_draft, mtp_draft_max, self_spec, image_max_tokens and embedding_pooling
(mean by default; last or cls for embedding profiles). It retains the
domain store's upsert semantics. Agent save accepts name, persona, optional memory and id
for an existing agent. Skill import reads Markdown with the existing
name/description frontmatter; imported skills start disabled.
Workflow get exposes recipe data only. Removal always requires --yes
(or --force) except in dry runs, including interactive TTY use. No prompts.

Dry runs exercise the same domain validation and bounded serialization
against a loaded snapshot, return before/after data and do not create a
directory, lock or write a file. They are not a reservation, guarantee
of write permissions, or guarantee another process will not change the
snapshot. A preview UUID is not a persisted ID.

### Settings ledger and canary qualification

`ledger` stores redacted, immutable OBS settings snapshots under
`<config-dir>/ledger/audits/<machine-key>/snapshots/`. A stable machine key
uses host, architecture, CPU, RAM and GPU model/VRAM only, excluding driver
version, encoder sessions, UUIDs, live show state, output paths, cumulative
counters and logs. Each capture records canonical SHA-256 hashes, a
decision surface and a path-level diff basis.

Two small pointers separate observation from proof:

- `latest` advances on every capture, including ordinary manual captures.
- `last-known-good` advances only when `--canary` names a passing
  `ledger canary` receipt from the same ledger directory.

`ledger canary --input -` evaluates an already-captured probe, expected
probe values, the inventory being proven, a fresh log segment and frame
deltas into a bounded `record:canary` receipt (`WORKS` or `BLOCKED`). It does
not start or stop OBS outputs or launch FFprobe. The receipt carries the
inventory's `machineKey` and `settingsHash`; capture refuses a receipt bound
to a different machine or settings snapshot. The receipt and every captured
snapshot are redacted before writing, refuse remaining secret markers, and
omit media paths and raw log lines. `ledger diff --input - --which latest|good`
compares a current inventory object against a stored pointer and reports
`MATCH` or `DRIFT` with exact changed, added and removed paths (capped at
250 displayed entries with the full count). `ledger verify` checks snapshot
schemas, machine keys, hashes, pointer targets, `verified-good`
classification and receipts offline.

`--dry-run` on `capture` or `canary` performs validation and redaction
without creating the ledger directory or writing files. Captured secret-like
keys are replaced with `[REDACTED]`; a receipt or snapshot that still
contains a secret marker is refused.

### Overlay and local services

    printf '%s' '{}' | soma-cli overlay url --view chat --channel mychannel --input -
    printf '%s' '{}' | soma-cli overlay patch --url 'http://127.0.0.1:5219/chat.html?channel=mychannel' --input -
    soma-cli server models --port 8080
    printf '%s' '{"prompt":"Hello"}' |
      soma-cli server chat --port 8080 --model LOCAL_MODEL --input - --stream --metrics --json
    soma-cli server mcp-list --url http://127.0.0.1:8000/mcp

Overlay uses the shared pure overlay contract, including supported
appearance options and existing URL preservation. `overlay url` accepts
`--platform twitch|kick` (default `twitch`), `--channel` and `--hosted`.
It only builds strings;
--hosted does not contact a remote service. Chat uses Soma's ordinary
text-only local inference transport. Model and chat calls use IPv4
loopback; MCP uses the existing explicit IPv4/IPv6 loopback HTTP endpoint
policy, initialize/list only. --key-env reads an explicitly named
environment variable for the local model API; no automatic credentials.
--max-tokens accepts 1–2048, default 256. Add --metrics to include an optional
receipt on successful text requests. JSON adds a metrics object to the final
result, not the streamed deltas; human output writes the receipt as one JSON
line to stderr, leaving the answer on stdout. Elapsed milliseconds are measured
locally. Valid input/output token counts, decode tokens per second, and draft
tokens accepted/generated appear only when the server reports them. On streams
the option requests OpenAI-style terminal usage. A provider that accepts the
option but omits usage still yields the elapsed time; no retry or automatic
fallback is attempted if a provider rejects it. Native diagnostic log and Windows
crash format support are unchanged; recording inspection is metadata,
not decode or media-integrity validation.

## Output contract

Explicit --json or --format json selects compact one-line JSON.
--pretty uses two-space indentation; explicit --format human wins over
--pretty and the environment. Conflicting explicit --json/--format human
are rejected. SOMA_ROBOT=1 or SOMA_OUTPUT=json selects JSON unless
explicitly overridden; a non-TTY stdout defaults to JSON. Human output
uses plain key/value rows without ANSI color (`--no-color` is accepted
as a global flag). No implicit stdin reads;
--input - explicitly consumes bounded data to EOF. JSON payloads are at
most 256 KiB; overlay settings 8192 bytes and imported skill text 128000
bytes. No unstructured Qt debug/info on stdout, warnings on stderr.

    {"ok":true,"data":{"items":[{"name":"Chat"}]},"meta":{"total":1,"truncated":false}}
    {"ok":false,"error":{"code":"RESOURCE_NOT_FOUND","message":"Resource not found.","retryable":false}}

Streaming robot mode is NDJSON: delta events followed by one terminal
success/error envelope. Pretty streaming is rejected. Partial deltas
are not a successful complete answer. Network waits are bounded;
SIGINT/SIGTERM during a network wait cancel the client and return 130
with INTERRUPTED on Linux. Normal OS signal behavior applies during
synchronous file operations/explicit input reads.

Exit categories: 0 success; 1 storage/I/O/internal; 2 usage/validation/
confirmation; 3 missing resource/file; 4 conflicts/lock/duplicates;
5 local service failure; 130 interrupted network wait. Error details
vary by operation. See schema for discovery; don't parse human text.

## Qualification boundary

Linux Qt 6.4.2 standalone and ordinary plugin build passed; linked CLI
has Qt Core/Network, no libobs or Widgets. The subprocess contract
covers real local store operations and dry-run bytes, malformed flags,
projections, cursors, delayed input, diagnostics, URL patching, local
HTTP generation (stream and nonstream), MCP listing, auth failure and
SIGTERM. Local HTTP/MCP are controlled loopback fixtures, not a real
model or production service qualification. The existing 28 native tests
also passed, and the final rebuilt CLI contract passed in both build
configurations. Shared configuration excludes CLI; layout tests pass.
No change to a live OBS profile or module, no Windows/macOS build claim.
