#!/bin/bash

# Script de benchmarking para Jacobi 1D
# Uso: chmod +x script.sh && ./script.sh

set -e  # Salir si hay errores

echo "╔══════════════════════════════════════════════════════════════╗"
echo "║     BENCHMARKING: JACOBI 1D - SERIAL vs PTHREADS vs FORK    ║"
echo "╚══════════════════════════════════════════════════════════════╝"
echo ""

# Compilación
echo "Compilando programas..."
echo "----------------------------------------"

if ! gcc -O3 -o poisson_serial poisson_jacobi_serial.c -lm 2>/dev/null; then
    echo "Error compilando serial"
    exit 1
fi
echo "Serial compilado"

if ! gcc -O3 -pthread -o poisson_pthreads poisson_jacobi_pthreads.c -lm 2>/dev/null; then
    echo "Error compilando pthreads"
    exit 1
fi
echo "Pthreads compilado"

if ! gcc -O3 -o poisson_fork poisson_jacobi_fork.c -lm -lrt 2>/dev/null; then
    echo "Error compilando fork"
    exit 1
fi
echo "Fork compilado"

echo ""

# Configuración
RUNS=10
THREADS_LIST=(1 2 4 8 16)
OUTPUT="resultados_benchmark.csv"

# Crear archivo CSV con headers
echo "tipo,workers,tiempo_seg,iteraciones,throughput_mupds,speedup,eficiencia" > $OUTPUT

echo "Configuración:"
echo "   - Ejecuciones por configuración: $RUNS"
echo "   - Workers a probar: ${THREADS_LIST[*]}"
echo "   - Archivo de salida: $OUTPUT"
echo ""

# ============================================
# BENCHMARK SERIAL (referencia)
# ============================================
echo "═══════════════════════════════════════════════════════════════"
echo "  EJECUTANDO VERSIÓN SERIAL (referencia)"
echo "═══════════════════════════════════════════════════════════════"

serial_time=0
serial_iter=0
serial_throughput=0

for i in $(seq 1 $RUNS); do
    echo -n "   Run $i/$RUNS... "
    
    # Capturar salida
    out=$(./poisson_serial 2>&1)
    
    # Extraer métricas
    time=$(echo "$out" | grep "Tiempo de ejecución" | awk '{print $4}')
    iter=$(echo "$out" | grep "Iteraciones realizadas" | awk '{print $4}')
    throughput=$(echo "$out" | grep "Throughput" | awk '{print $2}')
    
    if [ -z "$time" ] || [ "$time" == "0" ]; then
        echo " Error leyendo tiempo"
        continue
    fi
    
    echo "  ${time}s"
    
    serial_time=$(awk "BEGIN {print $serial_time + $time}")
    serial_iter=$iter
    serial_throughput=$(awk "BEGIN {print $serial_throughput + $throughput}")
done

serial_time=$(awk "BEGIN {printf \"%.6f\", $serial_time / $RUNS}")
serial_throughput=$(awk "BEGIN {printf \"%.2f\", $serial_throughput / $RUNS}")

echo ""
echo "Resultado Serial Promedio ($RUNS runs):"
echo "   Tiempo: ${serial_time}s | Iteraciones: $serial_iter | Throughput: ${serial_throughput} Mupds/s"
echo ""

# Guardar en CSV
echo "serial,1,$serial_time,$serial_iter,$serial_throughput,1.0,1.0" >> $OUTPUT

# ============================================
# BENCHMARK PTHREADS
# ============================================
echo "═══════════════════════════════════════════════════════════════"
echo "  EJECUTANDO VERSIÓN PTHREADS"
echo "═══════════════════════════════════════════════════════════════"

for t in "${THREADS_LIST[@]}"; do
    echo ""
    echo "🔹 Threads: $t"
    total_time=0
    total_throughput=0
    iter_val=0
    
    for i in $(seq 1 $RUNS); do
        echo -n "   Run $i/$RUNS... "
        
        out=$(./poisson_pthreads $t 2>&1)
        
        time=$(echo "$out" | grep "Tiempo de ejecución" | awk '{print $4}')
        iter_val=$(echo "$out" | grep "Iteraciones realizadas" | awk '{print $4}')
        throughput=$(echo "$out" | grep "Throughput" | awk '{print $2}')
        
        if [ -z "$time" ] || [ "$time" == "0" ]; then
            echo "Error"
            time=0
            throughput=0
        else
            echo "  ${time}s"
        fi
        
        total_time=$(awk "BEGIN {print $total_time + $time}")
        total_throughput=$(awk "BEGIN {print $total_throughput + $throughput}")
    done
    
    avg_time=$(awk "BEGIN {printf \"%.6f\", $total_time / $RUNS}")
    avg_throughput=$(awk "BEGIN {printf \"%.2f\", $total_throughput / $RUNS}")
    
    if [ "$avg_time" != "0" ]; then
        speedup=$(awk "BEGIN {printf \"%.3f\", $serial_time / $avg_time}")
        efficiency=$(awk "BEGIN {printf \"%.3f\", ($serial_time / $avg_time) / $t}")
    else
        speedup="0.000"
        efficiency="0.000"
    fi
    
    echo "   Promedio: ${avg_time}s | Speedup: ${speedup}x | Eficiencia: ${efficiency}"
    echo "pthreads,$t,$avg_time,$iter_val,$avg_throughput,$speedup,$efficiency" >> $OUTPUT
done

# ============================================
# BENCHMARK FORK
# ============================================
echo ""
echo "═══════════════════════════════════════════════════════════════"
echo "  EJECUTANDO VERSIÓN FORK (PROCESOS)"
echo "═══════════════════════════════════════════════════════════════"

for p in "${THREADS_LIST[@]}"; do
    echo ""
    echo "🔹 Procesos: $p"
    total_time=0
    total_throughput=0
    iter_val=0
    
    for i in $(seq 1 $RUNS); do
        echo -n "   Run $i/$RUNS... "
        
        out=$(./poisson_fork $p 2>&1)
        
        time=$(echo "$out" | grep "Tiempo de ejecución" | awk '{print $4}')
        iter_val=$(echo "$out" | grep "Iteraciones realizadas" | awk '{print $4}')
        throughput=$(echo "$out" | grep "Throughput" | awk '{print $2}')
        
        if [ -z "$time" ] || [ "$time" == "0" ]; then
            echo " Error (posible deadlock o problema de sincronización)"
            time=0
            throughput=0
        else
            echo " ${time}s"
        fi
        
        total_time=$(awk "BEGIN {print $total_time + $time}")
        total_throughput=$(awk "BEGIN {print $total_throughput + $throughput}")
    done
    
    avg_time=$(awk "BEGIN {printf \"%.6f\", $total_time / $RUNS}")
    avg_throughput=$(awk "BEGIN {printf \"%.2f\", $total_throughput / $RUNS}")
    
    if [ "$avg_time" != "0" ]; then
        speedup=$(awk "BEGIN {printf \"%.3f\", $serial_time / $avg_time}")
        efficiency=$(awk "BEGIN {printf \"%.3f\", ($serial_time / $avg_time) / $p}")
    else
        speedup="0.000"
        efficiency="0.000"
    fi
    
    echo "   Promedio: ${avg_time}s | Speedup: ${speedup}x | Eficiencia: ${efficiency}"
    echo "fork,$p,$avg_time,$iter_val,$avg_throughput,$speedup,$efficiency" >> $OUTPUT
done

# ============================================
# RESUMEN FINAL
# ============================================
echo ""
echo "╔══════════════════════════════════════════════════════════════╗"
echo "║                    RESUMEN DE RESULTADOS                     ║"
echo "╚══════════════════════════════════════════════════════════════╝"
echo ""

echo "Archivo guardado: $OUTPUT"
echo ""
echo "Contenido del CSV:"
cat $OUTPUT | column -t -s,

echo ""
echo "═══════════════════════════════════════════════════════════════"
echo "  ANÁLISIS DE ESCALABILIDAD"
echo "═══════════════════════════════════════════════════════════════"

# Mostrar speedups
echo ""
echo "Speedup obtenido (vs Serial = ${serial_time}s):"
echo "Workers | Pthreads | Fork"
echo "--------|----------|------"

for t in "${THREADS_LIST[@]}"; do
    pthread_speedup=$(grep "pthreads,$t," $OUTPUT | cut -d',' -f6)
    fork_speedup=$(grep "fork,$t," $OUTPUT | cut -d',' -f6)
    printf "  %2d    |  %6s  | %6s\n" "$t" "$pthread_speedup" "$fork_speedup"
done

echo ""
echo "Benchmark completado exitosamente"