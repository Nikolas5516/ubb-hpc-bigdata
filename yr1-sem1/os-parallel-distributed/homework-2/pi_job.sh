#!/bin/bash
# SGE batch script for the MPI pi benchmark.
# Submit with the desired node count, e.g.:
#     qsub -pe orte 1 pi_job.sh
#     qsub -pe orte 2 pi_job.sh
#     qsub -pe orte 3 pi_job.sh
# The -pe orte N request gives the job N slots; with 1 slot per node and the
# orte PE's $fill_up allocation rule, N slots == N compute nodes.
#
#$ -N pi_sge
#$ -cwd
#$ -j y
#$ -V
# Under SGE tight integration (control_slaves TRUE, OpenMPI built --with-sge),
# mpirun needs no -np / --host: it uses exactly the nodes the scheduler assigns.
mpirun ./pi 2000000000