/*
 * pi.c - Parallel computation of pi by numerical integration (MPI).
 *
 * Computes pi as the integral of 4/(1+x^2) over [0,1], using the midpoint
 * rule with n sub-intervals. Each MPI process sums a strided subset of the
 * intervals; MPI_Reduce combines the partial sums on rank 0. The wall-clock
 * time of the parallel region (measured with MPI_Wtime) is what we benchmark.
 *
 * Build:  mpicc -o pi pi.c
 * Run:    mpirun -np <P> ./pi [n]     (n defaults to 2e8; we benchmark with 2e9)
 */
#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>

int main(int argc, char **argv) {
    long n = (argc > 1) ? atol(argv[1]) : 200000000L, i;
    int rank, size;
    double h, x, sum = 0.0, pi, t;

    MPI_Init(&argc, &argv);
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);

    h = 1.0 / n;
    MPI_Barrier(MPI_COMM_WORLD);      /* sync before timing */
    t = MPI_Wtime();

    for (i = rank; i < n; i += size) {
        x = h * (i + 0.5);
        sum += 4.0 / (1.0 + x * x);
    }
    sum *= h;

    MPI_Reduce(&sum, &pi, 1, MPI_DOUBLE, MPI_SUM, 0, MPI_COMM_WORLD);
    t = MPI_Wtime() - t;

    if (rank == 0)
        printf("np=%d  n=%ld  pi=%.12f  time=%.4f s\n", size, n, pi, t);

    MPI_Finalize();
    return 0;
}