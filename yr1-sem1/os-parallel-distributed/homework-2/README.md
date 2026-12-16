# Homework 2 — MPI Benchmark on the Virtualized ROCKS Cluster

Benchmark of an MPI program on the virtualized **ROCKS 6.2** cluster from Homework 1
(one frontend + three compute nodes, each 1 vCPU), run with a **varying number of
compute nodes**, in two ways: **manually** with `mpirun` and **through the job
scheduler** (Sun Grid Engine / `qsub`).

Course: *OS for Parallel and Distributed Systems* (MSc HPC & Big Data, UBB Cluj).

## The benchmark program

`pi.c` computes **π** by numerical integration of `4 / (1 + x²)` over `[0, 1]` with the
midpoint rule over `n` sub-intervals. Each MPI process sums a **strided** subset of the
intervals (`for i = rank; i < n; i += size`), then `MPI_Reduce` combines the partial
sums on rank 0. The timed region (via `MPI_Wtime`, after an `MPI_Barrier`) is the
parallel computation. It is a clean compute-bound kernel with negligible memory traffic,
so it is well suited to showing parallel speedup.

- **Workload:** `n = 2 × 10⁹` intervals (passed as an argument), chosen so one node runs
  for ~30 s — long enough that timing noise is small.
- **Result sanity check:** every run prints `pi = 3.141592653590`, confirming correctness
  regardless of process count.

## Prerequisite — making the scheduler work

The scheduler half required real work first: on this Rocks instance SGE was **installed
but not operational** — the compute nodes had never been registered as execution hosts
(`qhost` showed only `global`, `qconf -sel` reported "no execution host defined"). The
following was configured to bring it up (see *Scheduler setup* below for commands):

1. **qmaster** started and enabled at boot (`chkconfig sgemaster.cluster on`).
2. **Name-resolution fix.** The qmaster is known to SGE as `cluster.local`, which on the
   compute nodes resolved to the frontend's **public** (hotspot) IP — unreachable from
   the private network, so the exec daemons could not reach the qmaster. Repointed the
   nodes' `/etc/hosts` entry for `cluster.local` to the fixed **private** IP `10.1.1.1`.
3. **Admin + submit hosts** registered for each node (`qconf -ah` / `qconf -as`).
4. **Exec daemons** installed on each node with `install_execd`, using a **local** spool
   dir (`/var/spool/sge`) because the shared filesystem is root-squashed.
5. **Queue infrastructure** created — the `@allhosts` host group and the `all.q` cluster
   queue were missing from the base install.
6. **Parallel environment** `orte` attached to `all.q` so MPI jobs can claim slots.

After this: `qhost` lists all three nodes, and `qstat -f` shows healthy
`all.q@compute-0-x.local` instances (1 slot each, 3 total).

## Method

- **One program, one workload** (`n = 2e9`), run at **1, 2, and 3 compute nodes**.
- Each node is a single-vCPU VM, so **1 MPI process per node** → requesting N processes
  uses N nodes.
- **Manual mode:** `mpirun -np N --host compute-0-0[,compute-0-1[,compute-0-2]] ./pi 2000000000`
- **Scheduler mode:** `qsub -pe orte N pi_job.sh` — SGE allocates N nodes and `mpirun`
  (tight integration) runs on exactly those nodes.
- **Metrics:** `T₁` (one node) is the serial baseline. **Speedup** = `T₁ / Tₙ`,
  **efficiency** = speedup / N. Ideal speedup is N× (efficiency 100%).

## Results

### Manual mode (`mpirun`)

| Compute nodes | Time (s) | Speedup | Efficiency |
|:---:|:---:|:---:|:---:|
| 1 | 28.88 | 1.00× | 100% |
| 2 | 12.88 | 2.24× | 112% |
| 3 | 8.90 | 3.25× | 108% |

### Scheduler mode (`qsub` → SGE)

| Compute nodes | Time (s) | Speedup | Efficiency |
|:---:|:---:|:---:|:---:|
| 1 | 29.84 | 1.00× | 100% |
| 2 | 13.80 | 2.16× | 108% |
| 3 | 9.94 | 3.00× | 100% |

![Speedup and execution-time comparison](speedup.png)

## Analysis

**1. Strong scaling.** Both modes scale well: ~2× faster on two nodes and ~3× on three.
Execution time drops from ~29 s to ~9 s as the work is spread across the private cluster
network. This is the core result the assignment asks for.

**2. Manual vs. scheduler overhead (per job).** The scheduler's *reported* compute time
is consistently **~1 s slower** than the manual run at every node count (29.84 vs 28.88,
13.80 vs 12.88, 9.94 vs 8.90). This fixed cost is SGE's job setup/launch and bookkeeping.
As a fraction it grows as the job gets shorter (~3% at one node, ~12% at three), which is
the expected behaviour of a fixed per-job overhead against a shrinking runtime.

**3. Slightly superlinear manual speedup.** Manual efficiency exceeds 100% (3.25× on
three nodes, above the theoretical 3× maximum). This is **not** true algorithmic
superlinearity — the problem is compute-bound with a tiny memory footprint, so there is
no cache effect to exploit. It is a **virtualization artifact**: the single-node run
(repeated three times: 28.88 / 29.36 / 29.33 s, so not a fluke) runs at a slightly lower
per-iteration rate than the multi-node runs, most plausibly due to host CPU
frequency-scaling and VM scheduling on the shared 12-core host. Notably, the scheduler
run lands almost exactly on the ideal line (3.00× on three nodes) because its ~1 s
overhead roughly cancels the superlinear quirk.

**4. Scheduler dispatch latency vs. computation.** A separate and more striking
observation: the wall-clock time for the queue to drain (`qstat` to empty for all three
jobs) is ~2 minutes and is **largely independent of the workload** — halving `n`, or even
cutting it to a quarter, barely changes it, even though each job's *reported* compute time
halves correctly. The reason is that SGE makes scheduling decisions on a **fixed timer**
(default `schedule_interval` ≈ 15 s) and only re-evaluates the queue each cycle. With only
3 slots total, the three jobs cannot all run at once: the `np=3` job needs all three nodes
so it runs alone, and `np=1` + `np=2` (1 + 2 slots) then run together — so the queue
drains over **several scheduling cycles**, and that fixed per-cycle latency, not the
computation, dominates the total time. For short jobs the scheduler's latency dwarfs the
actual work; for long production jobs it is negligible. (It is tunable via the scheduler's
`schedule_interval` and `flush_submit_sec` / `flush_finish_sec` settings, but the default
is deliberately relaxed.)

**Conclusion.** The MPI program scales near-linearly on the virtualized cluster. Manual
`mpirun` is faster because it launches **instantly**, while the SGE scheduler adds cost of
two kinds — a small per-job launch overhead (~1 s) and, more significantly, a dispatch
latency set by its polling interval — in exchange for **queuing, resource allocation and
fair sharing** among users. That is the standard trade-off between running jobs by hand
and running them through a batch system: the scheduler's overhead is the price of
unattended, multi-user resource management, and it only matters for very short jobs.

## Reproduce

On the frontend, as the `student` user (files live in the NFS-shared `/home/student`,
so every node sees the binary):

```bash
module load rocks-openmpi
mpicc -o pi pi.c

# --- Manual mode ---
mpirun -np 1 --host compute-0-0 ./pi 2000000000
mpirun -np 2 --host compute-0-0,compute-0-1 ./pi 2000000000
mpirun -np 3 --host compute-0-0,compute-0-1,compute-0-2 ./pi 2000000000
#   (no spaces in the --host list)

# --- Scheduler mode ---
source /opt/gridengine/default/common/settings.sh   # qsub on PATH
rm -f pi_sge.o* pi_sge.po*          # start from a clean set of output files
qsub -pe orte 1 pi_job.sh
qsub -pe orte 2 pi_job.sh
qsub -pe orte 3 pi_job.sh
qstat                 # watch until EMPTY before reading results
cat pi_sge.o*         # each block prints its own np= and time=
```

## Scheduler setup (commands, for reference)

Run once on the frontend as **root** (with `source /opt/gridengine/default/common/settings.sh`):

```bash
chkconfig sgemaster.cluster on                       # qmaster auto-start
service sgemaster.cluster start

# name fix: compute nodes must resolve the qmaster (cluster.local) to the private IP
rocks run host compute "sed -i '/cluster\.local/ s/^[0-9][0-9.]*/10.1.1.1/' /etc/hosts"

# trust the nodes
for h in compute-0-0 compute-0-1 compute-0-2; do qconf -ah $h; qconf -as $h; done

# queue infrastructure (was missing)
printf 'group_name @allhosts\nhostlist compute-0-0.local compute-0-1.local compute-0-2.local\n' > /tmp/ah.conf
qconf -Ahgrp /tmp/ah.conf
export EDITOR=/bin/true
qconf -aq all.q
qconf -aattr queue hostlist @allhosts all.q
qconf -aattr queue pe_list  orte      all.q
```

Then on **each** compute node (`ssh compute-0-x`, then `cd /opt/gridengine && ./install_execd`):
accept defaults, choose a **local** spool dir `/var/spool/sge`, start execd, add the
default queue instance.

Verify: `qhost` (all three nodes listed) and `qstat -f` (healthy `all.q@compute-0-x`).

## Troubleshooting (issues hit during this homework)

- **`qhost` shows only `global`, `qconf -sel` says "no execution host defined"** — the
  nodes were never registered; run `install_execd` on each (above).
- **Exec daemon can't reach qmaster / NFS `No route to host`** — `cluster.local` resolves
  to the public/hotspot IP on the nodes; repoint `/etc/hosts` to `10.1.1.1`.
- **`install_execd` ends with "host group @allhosts does not exist / all.q does not
  exist"** — create the queue infrastructure first (above), then re-run.
- **`cat pi_sge.o*` shows only some runs, or many stale ones** — each `qsub` writes a
  **new** `pi_sge.o<jobid>` file and they **accumulate** (they never overwrite). Only read
  them **after `qstat` is empty** (otherwise jobs haven't finished writing), and run
  `rm -f pi_sge.o* pi_sge.po*` before a fresh set. The `.po` files are the parallel-
  environment logs — normally empty, safe to ignore.
- **Batch job prints "no access to tty (Bad file descriptor)"** — harmless; it's just
  bash noting it runs non-interactively. The real output follows.

## Repository layout

```
yr1-sem1/os-parallel-distributed/homework-2/
├── README.md        this report
├── pi.c             the MPI benchmark program
├── pi_job.sh        the SGE batch submit script
├── speedup.png      execution-time and speedup chart (manual vs scheduler)
└── screenshots/
    ├── 01-qhost-qstat.png      SGE up: qhost + qstat -f with all 3 nodes
    ├── 02-manual-runs.png      mpirun at 1 / 2 / 3 nodes with times
    └── 03-qsub-runs.png        qsub jobs + cat pi_sge.o* with times
```