# Synapse inference ABI v1

Optional cooperative native interface for OBS plugins. On the OBS GUI/control
thread, find module ID `live-latent-lab-soma` using obs_get_module, resolve
`soma_inference_v1` via os_dlsym(obs_get_module_lib(module), ...), and invoke:

    bool soma_inference_v1(obs_data_t *request, obs_data_t *response);

Both objects are distinct, caller-owned, and remain owned by the caller.
Resolve on every invocation, never retain the function pointer. Do not call
during teardown, from audio/render threads, or in a headless host. No
callbacks or borrowed response storage cross the ABI.

All requests have integer version=1 and string op. Response has version=1,
enabled, state, ticket, text and error. False means unavailable/unsupported.
True means the operation was understood, not that generation succeeded.

| op | Additional input | state |
| --- | --- | --- |
| discover | none | ready or disabled |
| submit | prompt (max 32 KiB UTF-8) | pending + ticket, or rejected |
| read | ticket | pending, succeeded, failed, cancelled, unknown |
| cancel | ticket | cancelled or rejected |
| release | ticket | released or rejected |

A ticket is a random UUID bearer capability; never log it. No caller-supplied
model/port/key, no implied memory or perception context. Only the model
explicitly shared in Soma's Setup → Connections view is used. Sharing
requires a ready managed model or an explicit local model ID and API key;
it is session-only, disabled by default. Revocation cancels and
clears the pending result. Changing generation model/port/key revokes sharing.
Collection changes clear requests; shutdown disables service. The native
chat and external lane cannot run concurrently. A valid authorized peer
submission may retire a lower-priority automatic suggestion, but cannot
interrupt foreground inference. No queue; an unreleased
external result occupies its slot for up to 60 seconds after completion.
Cancel aborts local transport, not guaranteed server rollback. Consumers
should cancel and release during their own teardown, and handle unavailable
providers without silently switching models.

This is a cooperative in-process contract, not isolation from malicious
native plugins. No credentials, observation, or memory access is exposed.
Shared requests use a 1024-token output cap; manual generation has an
adjustable 1–2048 cap (default 256) and optional SSE streaming. Peer
responses remain non-streaming. Manual and peer requests share admission.
A managed model may be explicitly shared; stopping or losing its child
revokes that sharing. Both transports retain bounded deadlines.
Model-specific context budgeting is a future improvement.
