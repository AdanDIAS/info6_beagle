/*
 * auto_pipeline.h
 *
 * Interface du pipeline automatique R5F + C7x.
 *
 * Définit :
 *   - AutoConfig_t   : paramètres du pipeline (signal, FIR, timeouts)
 *   - AutoPipeline_t : contexte contenant les deux devices + la config
 *   - Les fonctions du cycle de vie : init → start → run → stop → exit
 */
#pragma once

#include <stdint.h>

#include "device_c7x.h"
#include "device_r5f.h"

/* Valeurs par défaut de la configuration */
#define AUTO_DEFAULT_ITERATIONS     10
#define AUTO_DEFAULT_POLL_US        100      /* Intervalle de polling en µs */
#define AUTO_DEFAULT_TIMEOUT_MS     5000     /* Timeout par étape en ms */
#define AUTO_DEFAULT_PRINT_SAMPLES  16       /* Échantillons affichés */

#define AUTO_DEFAULT_SIGNAL_AMP     1.0f
#define AUTO_DEFAULT_SIGNAL_OMEGA   0.314159f  /* ≈ 2π/20 */
#define AUTO_DEFAULT_SIGNAL_PHI     0.0f

/*
 * Configuration du pipeline.
 * Modifiable via les arguments CLI (-n, -a, -w, etc.)
 */
struct AUTO_CONFIG {
	int num_iterations;           /* Nombre d'itérations du pipeline */
	float signal_amp;             /* Amplitude du signal R5F */
	float signal_omega;           /* Pulsation ω du signal R5F */
	float signal_phi;             /* Phase initiale φ du signal R5F */
	float fir_coef[NBR_COEF_FIR]; /* Coefficients du filtre FIR (8 coefs) */
	int poll_interval_us;         /* Intervalle de polling (µs) */
	int timeout_ms;               /* Timeout max par étape (ms) */
	int print_samples;            /* Nombre d'échantillons à afficher */
	int stop_cores;               /* Si 1 (-x), tue les firmwares en sortant */
};
typedef struct AUTO_CONFIG AutoConfig_t;

/*
 * Contexte du pipeline.
 * Contient les deux devices (R5F + C7x) et la configuration.
 */
struct AUTO_PIPELINE {
	Device_c7x_t dev_c7x;   /* Device C7x (mmap + pointeur mémoire partagée) */
	Device_r5f_t dev_r5f;   /* Device R5F (mmap + pointeur mémoire partagée) */
	AutoConfig_t config;     /* Configuration du pipeline */
};
typedef struct AUTO_PIPELINE AutoPipeline_t;

/* Remplit config avec les valeurs par défaut */
void auto_config_defaults(AutoConfig_t * config);

/* Ouvre /dev/mem et mappe les mémoires partagées R5F + C7x */
int auto_pipeline_init(AutoPipeline_t * pipeline, AutoConfig_t * config);

/* Amène les coprocesseurs en WAIT_CMD + écrit les coefs FIR */
int auto_pipeline_start(AutoPipeline_t * pipeline);

/* Exécute N itérations : R5F signal → transfert → C7x FIR → affichage */
int auto_pipeline_run(AutoPipeline_t * pipeline);

/* Garde les coprocesseurs en vie (ou les tue avec -x) */
int auto_pipeline_stop(AutoPipeline_t * pipeline);

/* Ferme les mmap et file descriptors */
void auto_pipeline_exit(AutoPipeline_t * pipeline);
