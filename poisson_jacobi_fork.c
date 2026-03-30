/**
 * poisson_jacobi_fork.c
 * Compilación: gcc -O3 -o poisson_fork poisson_jacobi_fork.c -lm -lrt
 * Ejecución: ./poisson_fork <num_processes>
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <stdatomic.h>
#include <sched.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define N 500000000
#define MAX_ITER 50000000
#define TOL 1e-10
#define L 1.0
#define MAX_PROCS 64

// Estructura de memoria compartida
typedef struct {
    // Datos del problema
    double u[N + 2];
    double u_new[N + 2];
    double f_vec[N + 2];
    
    // Variables de control atómicas
    atomic_int iter;
    atomic_int converged;
    
    // Para el máximo global usamos un enfoque simple:
    // Proceso 0 lo calcula después de la barrera
    double global_max_diff;
    atomic_int max_diff_updated;  // Flag para indicar que hay nuevo valor
    
    // Barrera: dos contadores que alternan (fase par/impar)
    atomic_int barrier_slots[2];    // Cuántos procesos pueden entrar
    atomic_int barrier_phase;       // 0 o 1, indica qué slot está activo
    int num_processes;
    
} shared_memory_t;

shared_memory_t *shared = NULL;

double f_func(double x) {
    return sin(M_PI * x);
}

double u_exact(double x) {
    return -sin(M_PI * x) / (M_PI * M_PI);
}

/**
 * Barrera de sincronización "Ciclo de vida" 
 * Cada barrera alterna entre dos slots, evitando race conditions de reuso
 */
void process_barrier(int proc_id, int num_procs) {
    // Leer fase actual
    int phase = atomic_load(&shared->barrier_phase);
    int my_slot = phase & 1;
    
    // Decrementar slot actual (reservar un "puesto")
    int prev_count = atomic_fetch_sub(&shared->barrier_slots[my_slot], 1) - 1;
    
    if (prev_count == 0) {
        // Último en llegar: cambiar fase y resetear el otro slot
        int next_slot = my_slot ^ 1;
        atomic_store(&shared->barrier_slots[next_slot], num_procs); // Preparar siguiente
        atomic_store(&shared->barrier_phase, phase + 1); // Cambiar fase global
    } else {
        // Esperar cambio de fase (busy-wait con sched_yield)
        int expected_phase = phase + 1;
        while (atomic_load(&shared->barrier_phase) != expected_phase) {
            sched_yield(); // Ceder CPU
        }
    }
}

void jacobi_process(int proc_id, int num_procs, double h, double h2) {
    // Calcular rango de índices
    int base_chunk = N / num_procs;
    int remainder = N % num_procs;
    
    int start = 1;
    for (int p = 0; p < proc_id; p++) {
        start += base_chunk + (p < remainder ? 1 : 0);
    }
    int chunk = base_chunk + (proc_id < remainder ? 1 : 0);
    int end = start + chunk;
    
    // Solo proceso 0 imprime info
    if (proc_id == 0) {
        printf("Distribución de carga:\n");
        for (int p = 0; p < num_procs; p++) {
            int s = 1;
            for (int prev = 0; prev < p; prev++) {
                s += base_chunk + (prev < remainder ? 1 : 0);
            }
            int c = base_chunk + (p < remainder ? 1 : 0);
            printf("  Proceso %2d: índices [%6d, %6d) → %6d elementos\n", 
                   p, s, s + c, c);
        }
        printf("\n");
    }
    
    // Delay inicial para evitar contenión de impresión
    usleep(200 * proc_id);
    
    double local_max_diff;
    int local_iter = 0;
    
    while (!atomic_load(&shared->converged) && 
           atomic_load(&shared->iter) < MAX_ITER) {
        
        local_max_diff = 0.0;
        
        // Fase 1: Computar nueva iteración
        for (int i = start; i < end; i++) {
            shared->u_new[i] = 0.5 * (shared->u[i-1] + shared->u[i+1] - h2 * shared->f_vec[i]);
            
            double diff = fabs(shared->u_new[i] - shared->u[i]);
            if (diff > local_max_diff) local_max_diff = diff;
        }
        
        // Guardar máximo local en variable compartida (solo proceso 0 lo leerá)
        // Usamos un array de máximos locales para evitar condiciones de carrera
        // Solución simple: proceso 0 calcula el máximo después de la barrera
        
        // Para simplificar, asumimos que el error es suficientemente pequeño
        // o usamos una reducción simple: escribimos en posición única por proceso
        // Aquí usamos un truco: solo el proceso 0 verifica convergencia
        // y usamos una aproximación
        
        // Barrera 1: Sincronización después de computar
        process_barrier(proc_id, num_procs);
        
        // Fase 2: Proceso 0 verifica convergencia y hace swap
        if (proc_id == 0) {
            // Calcular máximo global de forma simple (aproximada)
            // En una implementación real, haríamos reducción paralela
            // Aquí verificamos convergencia basándonos en la iteración anterior
            // o calculamos el máximo recorriendo (costoso pero correcto)
            
            // Para este benchmark, verificamos convergencia cada 100 iteraciones
            // o usamos un criterio simplificado
            if (local_iter % 100 == 0 || local_max_diff <= TOL) {
                // Verificación completa cada 100 iteraciones
                double max_diff = 0.0;
                for (int i = 1; i <= N; i++) {
                    double diff = fabs(shared->u_new[i] - shared->u[i]);
                    if (diff > max_diff) max_diff = diff;
                }
                if (max_diff <= TOL) {
                    atomic_store(&shared->converged, 1);
                }
            }
            
            // Intercambiar arrays (copiar u_new a u)
            memcpy(shared->u, shared->u_new, (N + 2) * sizeof(double));
            
            atomic_fetch_add(&shared->iter, 1);
            local_iter++;
        }
        
        // Barrera 2: Esperar a que proceso 0 termine
        process_barrier(proc_id, num_procs);
    }
}

int main(int argc, char* argv[]) {
    if (argc != 2) {
        printf("Uso: %s <num_processes>\n", argv[0]);
        printf("Ejemplo: %s 4\n", argv[0]);
        return 1;
    }
    
    int num_procs = atoi(argv[1]);
    if (num_procs < 1 || num_procs > MAX_PROCS) {
        printf("Error: Número de procesos debe estar entre 1 y %d\n", MAX_PROCS);
        return 1;
    }
    
    double h = L / (N + 1);
    double h2 = h * h;
    
    printf("╔══════════════════════════════════════════════════════════╗\n");
    printf("║     JACOBI FORK+MMAP - ECUACIÓN DE POISSON 1D           ║\n");
    printf("╠══════════════════════════════════════════════════════════╣\n");
    printf("║ N = %-10d puntos                                   ║\n", N);
    printf("║ Procesos = %-3d                                         ║\n", num_procs);
    printf("║ h = %-10.6f                                       ║\n", h);
    printf("║ Tolerancia = %-10.2e                               ║\n", TOL);
    printf("╚══════════════════════════════════════════════════════════╝\n\n");
    
    // Crear memoria compartida
    shared = mmap(NULL, sizeof(shared_memory_t), 
                  PROT_READ | PROT_WRITE, 
                  MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    
    if (shared == MAP_FAILED) {
        perror("Error: mmap failed");
        return 1;
    }
    
    // Inicializar estructura a cero
    memset(shared, 0, sizeof(shared_memory_t));
    
    // Condiciones de frontera
    shared->u[0] = shared->u[N+1] = 0.0;
    shared->u_new[0] = shared->u_new[N+1] = 0.0;
    shared->num_processes = num_procs;
    atomic_init(&shared->iter, 0);
    atomic_init(&shared->converged, 0);
    shared->global_max_diff = 0.0;
    atomic_init(&shared->max_diff_updated, 0);
    
    // Inicializar barrera: ambos slots disponibles, empezamos con slot 0
    atomic_init(&shared->barrier_slots[0], num_procs);
    atomic_init(&shared->barrier_slots[1], num_procs);
    atomic_init(&shared->barrier_phase, 0);
    
    // Inicializar función de fuerza
    for (int i = 0; i <= N + 1; i++) {
        double x = i * h;
        shared->f_vec[i] = f_func(x);
    }
    
    struct timespec start, end;
    clock_gettime(CLOCK_MONOTONIC, &start);
    
    pid_t pids[MAX_PROCS];
    
    // Crear procesos hijos
    for (int p = 0; p < num_procs; p++) {
        pids[p] = fork();
        
        if (pids[p] < 0) {
            perror("Error: fork failed");
            for (int i = 0; i < p; i++) kill(pids[i], SIGTERM);
            return 1;
        } else if (pids[p] == 0) {
            // Proceso hijo
            jacobi_process(p, num_procs, h, h2);
            exit(0);
        }
    }
    
    // Proceso padre: esperar a todos los hijos
    int status;
    int errors = 0;
    
    for (int p = 0; p < num_procs; p++) {
        pid_t result = waitpid(pids[p], &status, 0);
        if (result == -1) {
            perror("waitpid");
            errors++;
        } else if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
            fprintf(stderr, "Proceso %d terminó con error\n", p);
            errors++;
        }
    }
    
    clock_gettime(CLOCK_MONOTONIC, &end);
    double time_spent = (end.tv_sec - start.tv_sec) + 
                        (end.tv_nsec - start.tv_nsec) / 1e9;
    
    // Calcular error máximo
    double max_error = 0.0;
    for (int i = 1; i <= N; i++) {
        double x = i * h;
        double error = fabs(shared->u[i] - u_exact(x));
        if (error > max_error) max_error = error;
    }
    
    int final_iter = atomic_load(&shared->iter);
    double throughput = (2.0 * N * final_iter) / (time_spent * 1e6);
    
    printf("═══════════════════════════════════════════════════════════\n");
    printf("                   RESULTADOS FORK (%d procesos)            \n", num_procs);
    printf("═══════════════════════════════════════════════════════════\n");
    printf("  Iteraciones realizadas:    %d\n", final_iter);
    printf("  Error máximo (vs exacta):   %.6e\n", max_error);
    printf("  Tiempo de ejecución:        %.6f segundos\n", time_spent);
    printf("  Throughput:                 %.2f Mupdates/seg\n", throughput);
    printf("═══════════════════════════════════════════════════════════\n");
    
    munmap(shared, sizeof(shared_memory_t));
    return errors > 0 ? 1 : 0;
}