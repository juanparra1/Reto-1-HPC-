/**
 * poisson_jacobi_pthreads.c
 * Compilación: gcc -O3 -pthread -o poisson_pthreads poisson_jacobi_pthreads.c -lm
 * Ejecución: ./poisson_pthreads <num_threads>
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <pthread.h>
#include <time.h>
#include <stdatomic.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define N 500000000
#define MAX_ITER 50000000
#define TOL 1e-10
#define L 1.0

// ============ BARRERA CUSTOM ============
typedef struct {
    pthread_mutex_t mutex;
    pthread_cond_t cond;
    int count;
    int trip_count;
} barrier_t;

void barrier_init(barrier_t *b, int count) {
    pthread_mutex_init(&b->mutex, NULL);
    pthread_cond_init(&b->cond, NULL);
    b->count = 0;
    b->trip_count = count;
}

void barrier_destroy(barrier_t *b) {
    pthread_mutex_destroy(&b->mutex);
    pthread_cond_destroy(&b->cond);
}

void barrier_wait(barrier_t *b) {
    pthread_mutex_lock(&b->mutex);
    b->count++;
    
    if (b->count >= b->trip_count) {
        b->count = 0;
        pthread_cond_broadcast(&b->cond);
        pthread_mutex_unlock(&b->mutex);
    } else {
        pthread_cond_wait(&b->cond, &b->mutex);
        pthread_mutex_unlock(&b->mutex);
    }
}
// =======================================

// Variables globales compartidas
double *u, *u_new, *f_vec;
double h, h2;
int num_threads;
atomic_int iter = 0;
atomic_int converged = 0;
double global_max_diff = 0.0;

barrier_t barrier;
pthread_mutex_t max_diff_mutex;
pthread_mutex_t print_mutex;

typedef struct {
    int thread_id;
    int start_idx;
    int end_idx;
} thread_data_t;

double f_func(double x) {
    return sin(M_PI * x);
}

double u_exact(double x) {
    return -sin(M_PI * x) / (M_PI * M_PI);
}

void* jacobi_thread(void* arg) {
    thread_data_t* data = (thread_data_t*)arg;
    int start = data->start_idx;
    int end = data->end_idx;
    
    double local_max_diff;
    int local_iter = 0;
    
    while (!atomic_load(&converged) && atomic_load(&iter) < MAX_ITER) {
        local_max_diff = 0.0;
        
        // Fase 1: Computar nueva iteración
        for (int i = start; i < end; i++) {
            u_new[i] = 0.5 * (u[i-1] + u[i+1] - h2 * f_vec[i]);
            
            double diff = fabs(u_new[i] - u[i]);
            if (diff > local_max_diff) local_max_diff = diff;
        }
        
        // Actualizar máximo global (reducción)
        pthread_mutex_lock(&max_diff_mutex);
        if (local_max_diff > global_max_diff) {
            global_max_diff = local_max_diff;
        }
        pthread_mutex_unlock(&max_diff_mutex);
        
        // Barrera 1: Esperar a que todos terminen de computar
        barrier_wait(&barrier);
        
        // Fase 2: Solo thread 0 verifica convergencia e incrementa iter
        if (data->thread_id == 0) {
            if (global_max_diff <= TOL) {
                atomic_store(&converged, 1);
            }
            
            // Intercambiar punteros globalmente
            double *temp = u;
            u = u_new;
            u_new = temp;
            
            // Reiniciar para siguiente iteración
            global_max_diff = 0.0;
            atomic_fetch_add(&iter, 1);
            local_iter++;
        }
        
        // Barrera 2: Esperar a que thread 0 termine de actualizar variables globales
        barrier_wait(&barrier);
    }
    
    pthread_exit(NULL);
}

int main(int argc, char* argv[]) {
    if (argc != 2) {
        printf("Uso: %s <num_threads>\n", argv[0]);
        printf("Ejemplo: %s 4\n", argv[0]);
        return 1;
    }
    
    num_threads = atoi(argv[1]);
    if (num_threads < 1 || num_threads > 64) {
        printf("Error: Número de threads debe estar entre 1 y 64\n");
        return 1;
    }
    
    h = L / (N + 1);
    h2 = h * h;
    
    u = (double*)calloc(N + 2, sizeof(double));
    u_new = (double*)calloc(N + 2, sizeof(double));
    f_vec = (double*)malloc((N + 2) * sizeof(double));
    
    if (!u || !u_new || !f_vec) {
        fprintf(stderr, "Error: No se pudo asignar memoria\n");
        return 1;
    }
    
    u[0] = u[N+1] = 0.0;
    u_new[0] = u_new[N+1] = 0.0;
    
    for (int i = 0; i <= N + 1; i++) {
        double x = i * h;
        f_vec[i] = f_func(x);
    }
    
    printf("╔══════════════════════════════════════════════════════════╗\n");
    printf("║   JACOBI PTHREADS - ECUACIÓN DE POISSON 1D              ║\n");
    printf("╠══════════════════════════════════════════════════════════╣\n");
    printf("║ N = %-10d puntos                                   ║\n", N);
    printf("║ Threads = %-3d                                          ║\n", num_threads);
    printf("║ h = %-10.6f                                       ║\n", h);
    printf("║ Tolerancia = %-10.2e                               ║\n", TOL);
    printf("╚══════════════════════════════════════════════════════════╝\n\n");
    
    // Calcular distribución de carga
    int base_chunk = N / num_threads;
    int remainder = N % num_threads;
    
    thread_data_t thread_data[num_threads];
    pthread_t threads[num_threads];
    
    int current_start = 1;
    printf("Distribución de carga:\n");
    for (int t = 0; t < num_threads; t++) {
        thread_data[t].thread_id = t;
        thread_data[t].start_idx = current_start;
        
        int chunk = base_chunk + (t < remainder ? 1 : 0);
        thread_data[t].end_idx = current_start + chunk;
        
        printf("  Thread %2d: índices [%6d, %6d) → %6d elementos\n", 
               t, current_start, current_start + chunk, chunk);
        current_start += chunk;
    }
    printf("\n");
    
    barrier_init(&barrier, num_threads);
    pthread_mutex_init(&max_diff_mutex, NULL);
    pthread_mutex_init(&print_mutex, NULL);
    
    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
    
    // Crear threads
    for (int t = 0; t < num_threads; t++) {
        int rc = pthread_create(&threads[t], NULL, jacobi_thread, &thread_data[t]);
        if (rc) {
            fprintf(stderr, "Error: return code from pthread_create() is %d\n", rc);
            return 1;
        }
    }
    
    // Esperar threads
    for (int t = 0; t < num_threads; t++) {
        pthread_join(threads[t], NULL);
    }
    
    clock_gettime(CLOCK_MONOTONIC, &end);
    double time_spent = (end.tv_sec - start.tv_sec) + 
                        (end.tv_nsec - start.tv_nsec) / 1e9;
    
    // Calcular error máximo
    double max_error = 0.0;
    for (int i = 1; i <= N; i++) {
        double x = i * h;
        double error = fabs(u[i] - u_exact(x));
        if (error > max_error) max_error = error;
    }
    
    int final_iter = atomic_load(&iter);
    double throughput = (2.0 * N * final_iter) / (time_spent * 1e6);
    
    printf("═══════════════════════════════════════════════════════════\n");
    printf("                  RESULTADOS PTHREADS (%d threads)          \n", num_threads);
    printf("═══════════════════════════════════════════════════════════\n");
    printf("  Iteraciones realizadas:    %d\n", final_iter);
    printf("  Error máximo (vs exacta):   %.6e\n", max_error);
    printf("  Tiempo de ejecución:        %.6f segundos\n", time_spent);
    printf("  Throughput:                 %.2f Mupdates/seg\n", throughput);
    printf("  Speedup esperado (teórico): %.2fx\n", (double)num_threads);
    printf("═══════════════════════════════════════════════════════════\n");
    
    barrier_destroy(&barrier);
    pthread_mutex_destroy(&max_diff_mutex);
    pthread_mutex_destroy(&print_mutex);
    free(u);
    free(u_new);
    free(f_vec);
    
    return 0;
}