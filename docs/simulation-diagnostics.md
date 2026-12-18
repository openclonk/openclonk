# Simulation checks and performance baseline

Build the headless server with optimizations enabled. Run these commands from the repository root.

## Reproduce a divergence

```sh
python tools/ci_scenarios.py --digest-interval=1000 --write-values=checks.txt build
python tools/ci_scenarios.py --digest-interval=1 build WorldWrap.ocs
python tools/ci_compare_values.py linux.txt windows.txt
python tools/ci_state_digest.py build
```

The first command runs each test twice with seed 1. CI uses the same interval.
The server option `--state-digest=N` samples after every N advanced frames and
on the final frame with `--quit-after-frames` or `--quit-on-gameover`.
Each checkpoint scans both terrain layers, so reserve per-frame checks for
reproducing a failure. The first differing sample bounds when a difference was
observed. A transient divergence between samples can be missed.

The runner checks for missing samples and compares each subsystem separately.
Its output file retains the legacy scenario sync value and adds entries such as
`WorldWrap.ocs@1000/motion`. Compare files produced at the same interval.
The sensitivity test moves one rock vertically by one pixel, checks that the
legacy value stays equal and verifies that the motion digest changes.

| Digest | Inputs |
| --- | --- |
| objects | Live objects in execution order, numbers, definition names, ownership, energy, construction, containment, selected action fields and targets |
| motion | Object numbers, fixed-point positions, rotations and velocities |
| players | Player numbers, wealth, elimination, cursor and ordered crew |
| terrain | Width, height and foreground and background pixel indices in row order |
| rng | Next two outputs of a copy of the synchronized generator |

These diagnostics leave network packets and recordings unchanged. Matching
samples cannot establish full world equality. Inactive objects, arbitrary
script properties, effects, queued commands, material definitions and the
internal state of moving particles are among the omissions.

## Benchmark

```sh
python tools/benchmark_engine.py build --runs 5 --output build/baseline.json
```

Use the same machine, build flags and power settings for comparisons. The
runner discards one warmup, runs serially with seed 1, checks the workloads
and saves raw samples and medians. Hash sampling is disabled. Wall times are
diagnostic and have no pass threshold. The two scenarios run in separate
processes. Their measurements should not be added together.

### Initial Windows baseline

AMD Ryzen AI Max+ 395, MSVC 19.51, x64 RelWithDebInfo, LTO disabled, five
measured runs. ProfileSlice checksum 930527.

| Workload | Median ms | Range ms |
| --- | ---: | ---: |
| ProfileSlice game initialization, time inside C4Game::Init | 608 | 581-631 |
| ProfileSlice simulation, 1,800 frames including script profiling | 1,445 | 1,429-1,466 |
| 250,000 C4Script arithmetic iterations | 10 | 9-10 |
| 100 terrain draw and clear cycles over 320 by 200 pixels | 82 | 81-85 |
| 10,000 radius queries among 2,000 rocks | 24 | 24-25 |
| Synchronous removal of 2,000 rocks including reference cleanup | 35 | 35-37 |

The microbenchmarks include script dispatch and use millisecond resolution.
Removal excludes deferred destruction. Initialization excludes process startup
and earlier application setup. The runner uses a local test player, which can
produce a different checksum from a playerless ProfileSlice run.
