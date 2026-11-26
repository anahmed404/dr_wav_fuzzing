# dr_wav Fuzzing Project

Coverage-guided fuzzing harness (libFuzzer + ASan + UBSan) for [`dr_wav.h`](https://github.com/mackron/dr_libs/blob/master/dr_wav.h).

## Structure

- `harness/fuzz_dr_wav.c`: libFuzzer harness (`drwav_init_memory_with_metadata` + `drwav_read_pcm_frames_s16` + `drwav_uninit`)
- `scripts/build_worktree.sh`: builds against pre-fix commit `f910efa` (`39ba1ae~1`, prior to CVE-2026-11316 fix)
- `scripts/build_upstream.sh`: builds against `upstream/HEAD` (`e381981`)
- `dictionaries/wav.dict`: RIFF, RF64, Wave64, AIFF, and metadata chunk tags (`cue `, `smpl`, `LIST`, `labl`, `bext`, etc.)
- `seeds/`: 15 trimmed audio seeds covering RIFF WAV, Wave64 (`.w64`), AIFF/AIFF-C, PCM (16/20-bit), IEEE float (32/64-bit), MS-ADPCM, IMA-ADPCM, and A-law

## Building & Running

```bash
mkdir -p corpus crashes

# Build both targets
./scripts/build_worktree.sh
./scripts/build_upstream.sh

# Fuzz pre-fix worktree
./build/fuzz_dr_wav_worktree ./corpus ./seeds \
  -dict=./dictionaries/wav.dict -max_len=65536 -artifact_prefix=crashes/

# Fuzz upstream HEAD
./build/fuzz_dr_wav_upstream ./corpus ./seeds \
  -dict=./dictionaries/wav.dict -max_len=65536 -artifact_prefix=crashes/
```

## Pre-Fix Harness Validation

Before fuzzing `HEAD`, the harness was validated against pre-fix commit `f910efa` (`39ba1ae~1`). Within ~1 minute of fuzzing, libFuzzer discovered a malformed `LIST`/`labl` metadata input (`oom-25d36f6eb6e1943a76e499bc9c6d028963cb804a`) that triggered a **3.32 GB** unbounded allocation (`malloc(3321823383)`) in `drwav__metadata_alloc` (`dr_wav.h:2175`).

Replaying the same artifact against `upstream/HEAD` (`e381981`) completed cleanly in **5 ms** with no errors, confirming that the harness reaches `dr_wav`'s metadata parser and detects real bugs resolved upstream.
