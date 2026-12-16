# Replay highlights

Create → Highlights is a local persistent journal of OBS replay-buffer saves.
Enable and start the replay buffer using OBS as usual. Save replay requests
one native save only when the buffer is active. It does not start a recording
or the replay buffer itself. The UI waits for OBS completion, not an assumed
success from dispatch. After ten seconds without completion, it allows
another explicit request; no automatic retry.

Every OBS replay-saved event is eligible, including native hotkeys and the
Soma button. The actual reported path must be absolute and point to a
nonempty local file at event time. The journal does not attribute a clip
to a particular request or claim that it contains only the current scene.
The newest 128 completed events are held in memory and saved atomically
to the plugin configuration file highlights-v1.json. Select an entry, add a
note, and click Set note. Export clip manifest creates a new JSON file
with observed UTC timestamps, paths, byte counts and notes; it refuses
existing destinations and does not move, transcode or delete media.
Notes and clip paths survive reopening OBS. Copy selected clip path
places the local path on the clipboard. Missing media remains listed,
marked [Missing] on load or row update. A competing instance or damaged
journal falls back to session-only collection without replacing the
existing file. Export manually if the journal reports a write failure. This is a local editing
handoff, not automatic highlight recognition, clip trimming or publishing.

## Conversational montage planning

In Chat, use **Attach → Saved highlights** to attach up to eight checked
clips, or the latest eight if none are checked. The local model sees
attachment-local IDs, filenames, operator notes, save times and availability,
not the footage, paths or transcripts. A montage proposal must contain two
to eight distinct available IDs in the requested order. **Save montage…**
requires explicit confirmation and a new destination; the local renderer
revalidates the frozen clip identities and stream compatibility.
No automatic export, content analysis, trimming or re-encoding.

## Qualification (2026-12-07)

RED: focused test could not compile before the widget existed.
GREEN: widget test passed explicit active-only save, pending request guard,
completed-file validation, note/export, existing clip preservation and
128-entry bound. Full rebuilt Soma CTest: 26/26 passed, 38.19 s.
Actual isolated OBS 32.2.0 frontend with native Soma module, software GL
and CPU x264 recording: 6/6 checks, inactive control, actual replay
start, button save, native external save, completed file listing and
annotation. Two MKV files (5167 and 7743 bytes), both ffprobe H.264
320x240. OBS reported zero outstanding allocations at shutdown.
Initial host probe timed out on the native No Sources dialog; fixed
the disposable fixture by adding a color source. The test launches
replay only in its network-isolated scratch host; live OBS untouched.

Reproduce:
```sh
QT_QPA_PLATFORM=offscreen ctest --test-dir build_x86_64 --output-on-failure
scripts/verify-highlights-host.sh build_x86_64/live-latent-lab-soma.so
```

Evidence: /tmp/soma-highlights-ctest.log,
/tmp/soma-highlights-host.gVCHh9/host.log and its two sample clips.
The manifest test uses a small local file fixture, while the host test
uses actual encoder output. No GPU performance, real production profile,
long-running retention, or cross-platform qualification.


### Persistent journal follow-up

2026-12-07: focused regression passed persistence, note restoration,
competing writer protection (including an artificially aged lock),
missing media retention and corrupt-file preservation. The native
frontend module was built and exercised twice against the same
disposable OBS profile: the initial six replay checks passed, and a
second launch restored both paths and the annotation without starting
replay. Both MKVs were verified with ffprobe. Initial shutdown reported
zero outstanding allocations, the restart shutdown reported one; its
origin is not established. Logs /tmp/soma-highlight-persist-host.log
and /tmp/soma-highlights-host.1pk6kS/{host,reopen}.log.
The final explicit no-age-expiration lock setting was covered by the
focused widget test; the aged-lock case already passed before that
setting because the live PID was recognized. The native restart test
preceded this explicit lock setting. Other concurrent Soma work was
present in the native build and was not included in this commit.

### Assemble checked clips

Tick two to 32 completed replays and choose Assemble checked clips.
Select a new MKV destination. The checked clips are joined in journal
order, independently of the selected annotation row. The selection is
a session draft, not part of the persisted clip journal. Local FFmpeg
and ffprobe are discovered on demand; no model, new encoder or network
service is required.

The asynchronous worker probes each local MKV/MP4 input, requires
matching supported video/audio stream signatures (including codec
extradata hashes, dimensions, frame rate, time base, pixel/color
metadata and audio layout), and refuses duplicate, missing, unsupported
or incompatible inputs. Supported families are H.264/HEVC/AV1 and
AAC/Opus, with one video and up to six audio streams. The qualified
combination below is H.264/AAC in MKV. This is a strict compatibility
gate, not a general-purpose media validator. It rejects mismatches
rather than silently transcode. Source size and modification time are
checked before and after assembly; this is not a full content hash.

FFmpeg performs stream-copy concat into a temporary directory on the
chosen destination volume, with local-file-only protocol and bounded
probe/assembly deadlines. The free-space estimate is not a reservation.
Only a successful, nonempty result is renamed to a previously nonexistent
destination; failure or Cancel removes the temporary directory. Existing
output files and original clips are never overwritten. The result is
not automatically added to the replay journal or published. This creates
a hard-cut montage of entire clips, not an editable NLE timeline, trim
editor, transition generator or automatic highlight detector.

Qualification 2026-12-07: test-first failures for absent selection and
assembly APIs. Focused widget tests and rebuilt 26/26 CTests passed.
Independent real media integration passed apostrophe/space filenames,
source SHA256 preservation, mismatched resolution refusal, duplicate
and missing input refusal, existing-output refusal, cancellation and
concurrent-start refusal. Actual joined output decoded with FFmpeg.
Native isolated OBS test captured two actual x264/AAC replay MKVs,
selected both checkboxes, clicked Assemble, accepted the actual file
dialog and produced a third playable MKV. All seven initial checks
and both restart checks passed. Source durations 2.433 + 4.566 seconds
produced 6.999 seconds. First native test timed out while the probe
failed to accept the save dialog; corrected the probe to use the Qt
filename field and Save button. Initial successful shutdown reported
zero outstanding allocations; reopening reported one, origin unknown.
No live production profile, HEVC/AV1, MP4, multi-track, hardware encoding
or cross-platform qualification. Concurrent unrelated Copilot work was
not included in this commit.

Reproduce:
```sh
scripts/verify-highlight-montage.sh build_x86_64/soma-highlight-montage-test
scripts/verify-highlights-host.sh build_x86_64/live-latent-lab-soma.so
```

Evidence: /tmp/soma-highlight-montage-ctest.log,
/tmp/soma-highlight-montage-final.log,
/tmp/soma-highlights-host.iWhHxa/{host,reopen}.log and its three clips.
