# Chimera memory backend qualification (2026-12-04)

## Scope and provenance

- Upstream source inspected: https://github.com/shakfu/chimera/tree/11b8949fd6b13b9b43e844ccf5ef6a34ff69087d
- Actual binary: release 0.9.0, Linux x86_64 CPU artifact,
  SHA-256 1a969372af74997bff81c02dddf54667300d132ac42ac0d9dcc1134101801d91,
  checksum matched GitHub release metadata. Release tag 0.9.0 points
  at 12e7e79a6831263e8dfb6637014d287a1a89a9a2, not the inspected HEAD.
- Binary reports llama.cpp b12110, GGML 0.29.0, SQLite 3.47.0.
- Host: Ryzen 7 7700, Linux x86_64. Existing Nomic Embed Text model
  from Ollama's local blob store, no model downloads.
- No user memory or live OBS data involved. Only fixture documents and
  temporary SQLite databases. No installation or persistent server.

## Results

| Operation | Result |
| --- | --- |
| Native CPU binary startup/info | Pass |
| Nomic embedding CLI | Pass |
| CLI collection creation, ingest and semantic search | Pass |
| Embedding-only HTTP with RAG enabled | Pass |
| HTTP /v1/embeddings | Pass, 768 finite dimensions |
| Existing CLI data retrieved by HTTP hybrid search | Pass |
| HTTP ingest, stop server, reopen by CLI | Pass |
| Explicit --api-key, missing and incorrect keys | 401 on tested models, collection listing, embeddings endpoints |
| CHIMERA_API_KEY environment variable alone | Failed: release allowed unauthenticated models, collection listing, embeddings |
| SmolLM2-135M Q8_0 generation | SIGILL |
| Qwen3.5-0.8B Q4_K_M generation | SIGILL |
| Mixed chat + RAG server with SmolLM2 | SIGILL on startup |

GDB captured the generation crash at a VEX-encoded vpdpbusd instruction
on a YMM register. The host exposes AVX512 VNNI but not AVX-VNNI.
This establishes an instruction-set mismatch in the released execution
path; the precise upstream build/configuration cause remains unverified.
Do not replace Soma's working llama.cpp-compatible provider with this
release. Test a portable text-only rebuild (or newer verified release)
with the actual generation models before reconsidering.

The memory test starts Chimera in embedding-only mode and supplies the
same Nomic model for its RAG store. It does not establish single-copy
model residency or a unified text-generation/embedding server.

## Reproduce

    python3 scripts/verify-chimera-memory.py \
        --chimera /path/to/chimera \
        --embedding-model /path/to/compatible-embedding.gguf

This requires a compatible text embedding model; the ranking fixtures
were qualified with Nomic Embed Text. The script checks actual model
output, explicit authentication, CLI/HTTP interoperability and durable
cross-process SQLite retrieval. It uses loopback, disables proxies and
redirects, and cleans up its test process and temporary data. The
ephemeral test key is intentionally passed via argv because the release
environment-key path did not enforce authentication. Do not put real
keys on argv for long-running production processes.

## Integration direction

Keep generation on the existing verified llama.cpp-compatible path.
Chimera is a credible optional memory engine via the separate embedding
and vector-store API; avoid making it mandatory or enabling its redundant
speech/image engines. Upstream has optional text-only CMake switches
CHIMERA_WITH_WHISPER=OFF and CHIMERA_WITH_SD=OFF, which need a build test.
Before handling private user observations, qualify key handling and
browser-origin isolation for the exact chosen artifact.

Soma must own observation identity, provenance, timestamps, consent,
retention, agent access scope, and deduplication; the backend owns
embedding, storage, and search. Implement a bounded adapter and verify
actual persistent retrieval before wiring perception data to it. Do not
send observations automatically or silently switch providers.
