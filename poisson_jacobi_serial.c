/**
 * poisson_jacobi_serial.c
 * Compilación: gcc -O3 -o poisson_serial poisson_jacobi_serial.c -lm
 * Ejecución: ./poisson_serial
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <time.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define N 500000000
#define MAX_ITER 50000000
#define TOL 1e-10
#define L 1.0

double f(double x) {
    return sin(M_PI * x);
}

double u_exact(double x) {
    return -sin(M_PI * x) / (M_PI * M_PI);
}

int main() {
    double h = L / (N + 1);
    double h2 = h * h;
    
    double *u = (double*)calloc(N + 2, sizeof(double));
    double *u_new = (double*)calloc(N + 2, sizeof(double));
    double *f_vec = (double*)malloc((N + 2) * sizeof(double));
    
    if (!u || !u_new || !f_vec) {
        fprintf(stderr, "Error: No se pudo asignar memoria\n");
        return 1;
    }
    
    u[0] = u[N+1] = 0.0;
    u_new[0] = u_new[N+1] = 0.0;
    
    for (int i = 0; i <= N + 1; i++) {
        double x = i * h;
        f_vec[i] = f(x);
    }
    
    printf("╔══════════════════════════════════════════════════════════╗\n");
    printf("║     JACOBI SERIAL - ECUACIÓN DE POISSON 1D              ║\n");
    printf("╠══════════════════════════════════════════════════════════╣\n");
    printf("║ N = %-10d puntos                                   ║\n", N);
    printf("║ h = %-10.6f                                       ║\n", h);
    printf("║ Tolerancia = %-10.2e                               ║\n", TOL);
    printf("║ Máx. iteraciones = %-5d                             ║\n", MAX_ITER);
    printf("╚══════════════════════════════════════════════════════════╝\n\n");
    
    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
    
    int iter = 0;
    double max_diff = 0.0;
    
    do {
        max_diff = 0.0;
        
        for (int i = 1; i <= N; i++) {
            u_new[i] = 0.5 * (u[i-1] + u[i+1] - h2 * f_vec[i]);
            
            double diff = fabs(u_new[i] - u[i]);
            if (diff > max_diff) max_diff = diff;
        }
        
        // Intercambiar punteros
        double *temp = u;
        u = u_new;
        u_new = temp;
        
        iter++;
        
    } while (max_diff > TOL && iter < MAX_ITER);
    
    clock_gettime(CLOCK_MONOTONIC, &end);
    double time_spent = (end.tv_sec - start.tv_sec) + 
                        (end.tv_nsec - start.tv_nsec) / 1e9;
    
    // Calcular error máximo vs solución exacta
    double max_error = 0.0;
    for (int i = 1; i <= N; i++) {
        double x = i * h;
        double error = fabs(u[i] - u_exact(x));
        if (error > max_error) max_error = error;
    }
    
    // Calcular throughput
    double throughput = (2.0 * N * iter) / (time_spent * 1e6);
    
    printf("═══════════════════════════════════════════════════════════\n");
    printf("                    RESULTADOS SERIAL                      \n");
    printf("═══════════════════════════════════════════════════════════\n");
    printf("  Iteraciones realizadas:    %d\n", iter);
    printf("  Diferencia máxima final:    %.6e\n", max_diff);
    printf("  Error máximo (vs exacta):   %.6e\n", max_error);
    printf("  Tiempo de ejecución:        %.6f segundos\n", time_spent);
    printf("  Throughput:                 %.2f Mupdates/seg\n", throughput);
    printf("═══════════════════════════════════════════════════════════\n");
    
    free(u);
    free(u_new);
    free(f_vec);
    
    return 0;
}