# API Decisions (`fuzz_dr_wav.c`)

Notes on why each `dr_wav` API and buffer choice is in [`harness/fuzz_dr_wav.c`](harness/fuzz_dr_wav.c).

## Variables
- **`wav`**: `drwav` struct for the **reader** (filled by `drwav_init_memory_with_metadata`).
- **`numberOfChannels` / `framesToRead`**: `wav.channels` and `1024 / numberOfChannels` so decoded reads never exceed 1024 samples.
- **`bufferOut16` / `bufferOutFloat` / `bufferOut32`**: 1024-sample stack buffers for `s16`, `f32`, and `s32` decoded output.
- **`bufferOutNative`**: `drwav_uint64[1024]` (8192 bytes) for native-format output (fits up to 64-bit samples).
- **`bufferOutRaw`**: `drwav_uint8[4096]` for raw unparsed data-chunk bytes.
- **`framesRead`**: `drwav_uint64` count of native frames actually read by `drwav_read_pcm_frames` (reused for writing).
- **`format`**: `drwav_data_format` holding the container, format tag, channels, sample rate, and bit depth copied from `wav`.
- **`wavOut`**: separate `drwav` struct for the **writer**.
- **`pOutData` / `outSize`**: pointer and byte size of the output WAV buffer allocated in memory by `drwav_init_memory_write`.
- **`wavSeq`**: separate `drwav` struct for **sequential (streaming) mode**.
- **`framesToReadSeq`**: `1024 / wavSeq.channels` so `wavSeq` reads never overflow `bufferOut16`.
- **`wavVerify`**: separate `drwav` struct used to re-open and verify `pOutData`.
- **`pMeta`**: `drwav_metadata*` detached from `wav` via `drwav_take_ownership_of_metadata`.

## Init & Teardown
- **`drwav_init_memory_with_metadata(&wav, data, size, 0, NULL)`**
  - Reads from memory instead of disk (fast) while still testing RIFF, RF64, Wave64, AIFF/AIFF-C, and chunk parsing.
  - `_with_metadata` also hits metadata parsing/allocs (`LIST`, `labl`, `cue `, `smpl`, `bext`, etc.)—plain `drwav_init_memory` skips these.
  - `NULL` allocation callbacks = use standard `malloc`/`realloc`/`free` so ASan/LSan track every allocation.
- **`drwav_uninit(&wav)`**: Always called on init success so LSan catches any leaks.

## Frame-Count Bounding
```c
drwav_uint16 numberOfChannels = wav.channels;
drwav_uint64 framesToRead = 0;
if (numberOfChannels > 0 && numberOfChannels <= 1024) {
    framesToRead = 1024 / numberOfChannels;
}
```
- Caps total decoded samples at `1024` (`framesToRead * channels <= 1024`) so stack buffers never overflow on fuzzed channel counts, while still letting `0` or `> 1024` channels through init/uninit.

## Read & Seek Paths
Each read is followed by `drwav_seek_to_pcm_frame(&wav, 0)` to reset the cursor for the next reader and fuzz seeking (including ADPCM block seeks).

- **`drwav_read_pcm_frames_s16(..., bufferOut16)`** — Hits all `*_to_s16` converters and ADPCM decoders.
  - Wrapped in a bounded loop (`i < 64`, breaking on `== 0`) so multi-block formats and EOF transitions are covered without hanging on fake huge headers.
- **`drwav_read_pcm_frames_f32(..., bufferOutFloat)`** — Hits `*_to_f32` float math. Uses `float` (no `drwav_float` typedef exists).
- **`drwav_read_pcm_frames_s32(..., bufferOut32)`** — Hits `*_to_s32` scaling/shifting (good for catching signed overflows under UBSan).
- **`drwav_read_pcm_frames(..., bufferOutNative)`** — Reads native uncompressed frames; uniquely hits byte-swapping (`drwav__bswap_samples`) and AIFF 8-bit signed-to-unsigned conversion.
  - Uses `drwav_uint64[1024]` (8192 bytes) and computes `nativeFramesToRead = sizeof(bufferOutNative) / nativeBytesPerFrame` (matching `dr_wav`'s `bitsPerSample` / `blockAlign` frame-size logic) so fuzzed headers with `bitsPerSample > 64` or large `blockAlign` can't overflow `bufferOutNative`.
  - Not `NULL`, because `NULL` skips byte-swapping and AIFF conversion.
- **`drwav_read_raw(..., sizeof(bufferOutRaw), bufferOutRaw)`** — Lowest-level byte reader (also works on compressed formats).
  - Bounded with `sizeof(bufferOutRaw)` (`4096`) since it takes bytes, not frames.
  - Not `NULL`, because `NULL` takes the seek/discard branch instead of `onRead`.

## Writer / Round-Trip Fuzzing
- **Idea:** Read a fuzzed file, then save those same settings and decoded audio back out to memory. Fuzzed headers automatically drive weird formats, channels, and containers through the writer.
- **Placement:** Once at the end (before `drwav_uninit(&wav)`), not after every read.
- **Why `bufferOutNative`:** Already in the input file's original format/bit depth, so it matches `format` without extra conversion.
- **Why `NULL` callbacks:** Standard `malloc`/`free` lets ASan/LSan inspect `wavOut` allocations.
- **What `pOutData` is & why `drwav_free(pOutData, NULL)`:** `pOutData` is the generated WAV file in memory (`outSize` bytes). `drwav_uninit(&wavOut)` patches header sizes but leaves `pOutData` allocated for the caller, so we must free it to avoid leaking every run.
- **Flow:**
  1. Save `framesRead` from `drwav_read_pcm_frames` and copy `wav` settings (`container`, `format`, `channels`, `sampleRate`, `bitsPerSample`) into `drwav_data_format`.
  2. Init memory writer: `drwav_init_memory_write(&wavOut, &pOutData, &outSize, &format, NULL)` (if false, skip).
  3. Write frames: cap `framesToWrite` by `sizeof(bufferOutNative) / ((channels * bitsPerSample + 7) / 8)` so `drwav_write_pcm_frames` (which uses `channels * bitsPerSample / 8` rather than `blockAlign`) never reads past `bufferOutNative`.
  4. Finalize writer: `drwav_uninit(&wavOut)` (patches header sizes).
  5. Re-open output: `drwav_init_memory(&wavVerify, pOutData, outSize, NULL)` → `drwav_uninit(&wavVerify)` (no metadata since `wavOut` didn't write any; also covers non-metadata init).
  6. Free output: `drwav_free(pOutData, NULL)`.

## Sequential Mode (`DRWAV_SEQUENTIAL`)
- **Why:** Tests the one-way streaming parser path (used when backward seeking isn't allowed).
- **Setup:** Uses a separate `drwav wavSeq` with the same `data`, `size`, and reuses `bufferOut16` (`drwav_init_memory_with_metadata(..., DRWAV_SEQUENTIAL, NULL)` → `drwav_read_pcm_frames_s16` → `drwav_uninit(&wavSeq)`).
- **Why its own `framesToReadSeq`:** Normal mode scans past `data`, whereas `DRWAV_SEQUENTIAL` stops at `data` (and skips metadata). On mutated files with chunks after `data`, `wavSeq.channels` can differ from `wav.channels`, so reusing `framesToRead` can overflow `bufferOut16`.
- **No seeking:** `drwav_seek_to_pcm_frame` is intentionally skipped on `wavSeq`.

## Metadata Ownership
- **Why:** Tests detaching metadata so it outlives `wav` without double-frees or leaks.
- **Flow:**
  1. `pMeta = drwav_take_ownership_of_metadata(&wav)` — returns `wav.pMetadata` and sets `wav.pMetadata = NULL`.
  2. `drwav_uninit(&wav)` — closes `wav` without freeing `pMeta`.
  3. `drwav_free(pMeta, NULL)` — frees `pMeta` via the default allocator.

## One-Shot Shortcut (`drwav_open_memory_and_read_pcm_frames_s16`) — Commented Out
- **What it does:** Opens, allocates a heap buffer for the entire file's claimed `totalPCMFrameCount * channels * 2`, decodes to `s16`, and closes `drwav` internally (returning `channelsOut`, `sampleRateOut`, `totalFramesOut` as out-parameters).
- **Why commented out:** Generates noisy multi-GB OOMs on mutated headers (see **Harness Bugs Fixed & Lessons Learned** below), while `s16` decoding and `drwav_init_memory` are already covered by the `s16` loop and `wavVerify`.

## Harness Bugs Fixed & Lessons Learned
- **`wavSeq` buffer overflow (fixed):** Reusing `wav`'s `framesToRead` for `wavSeq` caused stack-buffer-overflows because `wavSeq` stops at `data` while `wav` reads chunks after `data`, leading to different channel counts on mutated files. Fixed by computing `framesToReadSeq = 1024 / wavSeq.channels`.
- **Shortcut OOMs & why guards still failed:**
  - Unlike our normal reads (which use fixed `1024`-sample stack buffers), the shortcut trusts the header's `totalPCMFrameCount * channels * 2` for `malloc` without checking `dataSize`.
  - Why this isn't a memory-corruption crash: `dr_wav` checks for integer overflow and handles `malloc == NULL` cleanly—libFuzzer just aborts at `-rss_limit_mb=2048`. (It's a low-severity DoS pattern in an "allocate whole file" helper, unlike CVE-2026-11316 in `init_with_metadata`.)
  - Why `wav.totalPCMFrameCount <= 65536` failed: huge `channels` still caused multi-GB allocations, and `totalPCMFrameCount * channels` can wrap around 64-bit unsigned ints (use `totalPCMFrameCount <= 65536 / channels` instead).
  - Why even `wav.totalPCMFrameCount <= 65536 / wav.channels` failed: `wav` uses `drwav_init_memory_with_metadata`, whereas the shortcut internally uses `drwav_init_memory` (no metadata)—different parsing paths can yield different frame counts on the same mutated file.

## End-to-End Harness Flow Summary
1. **Open:** Parse `data`/`size` in memory with metadata (`drwav_init_memory_with_metadata`); exit early if invalid.
2. **Bound:** Compute `framesToRead = 1024 / wav.channels` (if `1..1024` channels).
3. **Read (looped `s16`):** Read up to 64 chunks of `s16` to hit multi-block decoding and EOF, then seek back to `0`.
4. **Streaming:** Test `DRWAV_SEQUENTIAL` mode (`wavSeq`) with its own `framesToReadSeq`, reusing `bufferOut16`.
5. **Other Read Formats:** Test `f32`, `s32`, `raw`, and native `drwav_read_pcm_frames` (capturing `framesRead`), resetting the cursor to `0` between reads.
6. **Round-Trip Write & Verify:** Write `framesRead` native frames to a memory WAV (`wavOut`), finalize it, re-open `pOutData` with `drwav_init_memory` (`wavVerify`), and free `pOutData`.
7. **Metadata Cleanup:** Detach metadata (`pMeta`), close `wav` (`drwav_uninit`), and free `pMeta`.
