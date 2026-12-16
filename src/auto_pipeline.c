/*
 * auto_pipeline.c
 *
 * Cœur du programme Test_Auto.
 * Orchestre automatiquement les deux coprocesseurs de la BeagleY-AI :
 *   - R5F : génère un signal sinusoïdal
 *   - C7x : applique un filtre FIR sur ce signal
 *
 * Le pipeline par itération :
 *   1. Linux configure le signal R5F (amplitude, omega, phi)
 *   2. R5F génère sin(ω·t + φ) dans son buffer
 *   3. Linux copie le buffer R5F → buffer_in du C7x
 *   4. C7x applique le filtre FIR → résultat dans buffer_out
 *   5. Linux lit et affiche le résultat filtré
 *
 * La communication se fait via mémoire partagée (mmap sur /dev/mem).
 * Linux écrit des commandes dans ctrl.cmd et poll l'état dans status.state.
 */
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <time.h>

#include "auto_pipeline.h"

/* ================================================================== */
/*  Fonctions internes (helpers)                                       */
/* ================================================================== */

/*
 * Typedef pour un pointeur de fonction qui lit l'état d'un coprocesseur.
 * Permet d'utiliser la même fonction de polling pour R5F et C7x.
 * Concrètement : device_r5f_get_state() ou device_c7x_get_state()
 */
typedef uint32_t (*get_state_fn)(void * dev);

/*
 * wait_for_state() — Fonction générique de polling avec timeout.
 *
 * Attend qu'un coprocesseur atteigne un état donné.
 * Poll en boucle l'état via le function pointer get_state,
 * avec un usleep entre chaque lecture pour ne pas saturer le bus.
 *
 * Paramètres :
 *   p           : contexte du pipeline (pour lire timeout et poll_interval)
 *   name        : nom du coprocesseur pour les logs ("R5F" ou "C7x")
 *   dev         : pointeur vers la structure device (Device_r5f_t* ou Device_c7x_t*)
 *   get_state   : function pointer pour lire l'état (device_r5f_get_state ou device_c7x_get_state)
 *   expected    : l'état qu'on attend (ex: STATE_R5F_FINISH)
 *   error_state : l'état d'erreur du coprocesseur (ex: STATE_R5F_ERROR)
 *
 * Retour :
 *    0 = état atteint
 *   -1 = état d'erreur détecté
 *   -2 = timeout dépassé
 */
static int wait_for_state(AutoPipeline_t * p, const char * name,
                          void * dev, get_state_fn get_state,
                          uint32_t expected, uint32_t error_state)
{
	struct timespec ts_start, ts_now;
	clock_gettime(CLOCK_MONOTONIC, &ts_start);

	while (1) {
		uint32_t state = get_state(dev);

		/* État attendu atteint → succès */
		if (state == expected) return 0;

		/* État d'erreur détecté → abandon */
		if (state == error_state) {
			fprintf(stderr, "[AUTO] %s error (state=0x%08x)\n", name, state);
			return -1;
		}

		/* Vérifier le timeout */
		clock_gettime(CLOCK_MONOTONIC, &ts_now);
		long ms = (ts_now.tv_sec - ts_start.tv_sec) * 1000
		        + (ts_now.tv_nsec - ts_start.tv_nsec) / 1000000;
		if (ms > p->config.timeout_ms) {
			fprintf(stderr, "[AUTO] Timeout %s: expected 0x%08x, got 0x%08x\n",
					name, expected, state);
			return -2;
		}

		/* Petite pause avant de re-poll (évite de saturer le bus mémoire) */
		usleep(p->config.poll_interval_us);
	}
}

/* Raccourci pour attendre un état du R5F */
static int wait_r5f(AutoPipeline_t * p, uint32_t expected)
{
	return wait_for_state(p, "R5F", &p->dev_r5f,
	                      (get_state_fn)device_r5f_get_state,
	                      expected, STATE_R5F_ERROR);
}

/* Raccourci pour attendre un état du C7x */
static int wait_c7x(AutoPipeline_t * p, uint32_t expected)
{
	return wait_for_state(p, "C7x", &p->dev_c7x,
	                      (get_state_fn)device_c7x_get_state,
	                      expected, STATE_C7X_ERROR);
}

/*
 * ensure_ready() — Amène un coprocesseur à l'état WAIT_CMD.
 *
 * Gère tous les cas possibles au démarrage :
 *   - WAIT_CMD  → déjà prêt (relancement), on ne fait rien
 *   - READY     → premier démarrage, on envoie CMD_START
 *   - STOPPED   → firmware mort (0xDEADDEAD), erreur + message remoteproc
 *   - Autre     → état inconnu, on tente CMD_START quand même
 *
 * C'est cette fonction qui permet de relancer Test_Auto plusieurs fois
 * sans avoir à recharger les firmwares.
 */
static int ensure_ready(AutoPipeline_t * p, const char * name,
                        uint32_t cur_state, uint32_t state_ready,
                        uint32_t state_wait_cmd, uint32_t state_stopped,
                        void (*set_cmd)(void*, uint32_t), void * dev,
                        uint32_t cmd_start,
                        int (*wait_fn)(AutoPipeline_t*, uint32_t))
{
	printf("[AUTO] %s state: 0x%08x\n", name, cur_state);

	/* Cas 1 : déjà en WAIT_CMD (relancement) → rien à faire */
	if (cur_state == state_wait_cmd) {
		printf("[AUTO] %s already ready, reusing\n", name);
		return 0;
	}

	/* Cas 2 : firmware arrêté (DEAD) → impossible de continuer */
	if (cur_state == state_stopped) {
		fprintf(stderr, "[AUTO] %s firmware STOPPED (0xDEADDEAD) — reload via remoteproc\n", name);
		return -3;
	}

	/* Cas 3 : READY ou inconnu → envoyer CMD_START et attendre WAIT_CMD */
	if (cur_state != state_ready)
		printf("[AUTO] %s unknown state, trying START...\n", name);

	printf("[AUTO] >> %s: CMD_START\n", name);
	set_cmd(dev, cmd_start);  /* Écrit la commande dans la mémoire partagée */

	int ret = wait_fn(p, state_wait_cmd);  /* Poll jusqu'à WAIT_CMD ou timeout */
	if (ret != 0) {
		fprintf(stderr, "[AUTO] %s start failed (ret=%d)\n", name, ret);
		return ret;
	}
	printf("[AUTO] << %s: WAIT_CMD (ready)\n", name);
	return 0;
}

/*
 * pipeline_iteration() — Exécute une itération complète du pipeline.
 *
 * C'est ici que tout le travail se passe :
 *   R5F génère le signal → Linux transfère → C7x filtre → affichage
 */
static int pipeline_iteration(AutoPipeline_t * p, int iter)
{
	int ret;
	int n = p->config.print_samples;  /* Nombre d'échantillons à afficher */

	printf("\n===== Iteration %d / %d =====\n", iter + 1, p->config.num_iterations);

	/*
	 * Étape 1 : Configurer le signal du R5F
	 * On écrit amp, omega, phi dans la mémoire partagée du R5F.
	 * La phase (phi) augmente à chaque itération pour voir le signal évoluer.
	 */
	float phi = p->config.signal_phi + iter * 0.5f;
	device_r5f_set_signal(&p->dev_r5f,
			p->config.signal_amp, p->config.signal_omega, phi);

	/*
	 * Étape 2 : Demander au R5F de remplir son buffer
	 * On écrit CMD_FILL_BUF dans ctrl.cmd, puis on attend
	 * que le R5F passe en état FINISH (= buffer rempli avec sin()).
	 */
	device_r5f_set_cmd(&p->dev_r5f, CMD_R5F_FILL_BUF);
	ret = wait_r5f(p, STATE_R5F_FINISH);
	if (ret) return ret;

	/* Afficher les premiers échantillons du signal généré */
	printf("[AUTO] R5F signal (%d samples): ", n);
	device_r5f_print_data(&p->dev_r5f, n);
	printf("\n");

	/*
	 * Étape 3 : Transférer les données R5F → C7x
	 * On lit le buffer du R5F et on le copie dans le buffer_in du C7x.
	 * Tout passe par la mémoire partagée mappée via /dev/mem.
	 */
	float * r5f_data = device_r5f_get_buffer_data(&p->dev_r5f);
	uint32_t nbrs = device_r5f_get_buffer_nbrs(&p->dev_r5f);
	device_c7x_write_data(&p->dev_c7x, r5f_data, nbrs);

	/*
	 * Étape 4 : Acquitter le R5F (READ_OK)
	 * On dit au R5F qu'on a lu ses données. Il repasse en WAIT_CMD,
	 * prêt pour la prochaine commande.
	 */
	device_r5f_set_cmd(&p->dev_r5f, CMD_R5F_READ_OK);
	ret = wait_r5f(p, STATE_R5F_WAIT_CMD);
	if (ret) return ret;

	/*
	 * Étape 5 : Demander au C7x d'appliquer le filtre FIR
	 * Le C7x lit buffer_in, applique les coefficients FIR,
	 * et écrit le résultat dans buffer_out.
	 */
	device_c7x_set_cmd(&p->dev_c7x, CMD_C7X_RUN_FIR);
	ret = wait_c7x(p, STATE_C7X_FINISH);
	if (ret) return ret;

	/* Afficher les premiers échantillons du signal filtré */
	printf("[AUTO] C7x filtered (%d samples): ", n);
	device_c7x_print_data_out(&p->dev_c7x, n);
	printf("\n");

	/*
	 * Étape 6 : Acquitter le C7x (READ_OK)
	 * On dit au C7x qu'on a lu ses résultats. Il repasse en WAIT_CMD.
	 */
	device_c7x_set_cmd(&p->dev_c7x, CMD_C7X_READ_OK);
	ret = wait_c7x(p, STATE_C7X_WAIT_CMD);
	if (ret) return ret;

	printf("[AUTO] Iteration %d OK\n", iter + 1);
	return 0;
}

/* ================================================================== */
/*  API publique                                                       */
/* ================================================================== */

/*
 * auto_config_defaults() — Remplit la config avec des valeurs par défaut.
 * Appelé dans main() avant de parser les arguments CLI.
 */
void auto_config_defaults(AutoConfig_t * config)
{
	if (config == NULL) return;

	config->num_iterations   = AUTO_DEFAULT_ITERATIONS;
	config->signal_amp       = AUTO_DEFAULT_SIGNAL_AMP;
	config->signal_omega     = AUTO_DEFAULT_SIGNAL_OMEGA;
	config->signal_phi       = AUTO_DEFAULT_SIGNAL_PHI;
	config->poll_interval_us = AUTO_DEFAULT_POLL_US;
	config->timeout_ms       = AUTO_DEFAULT_TIMEOUT_MS;
	config->print_samples    = AUTO_DEFAULT_PRINT_SAMPLES;
	config->stop_cores       = 0;  /* Ne pas tuer les firmwares par défaut */

	/* Coefficients FIR passe-bas par défaut */
	float coef[NBR_COEF_FIR] = {0.8f, 0.5f, 0.3f, 0.1f, 0.0f, 0.0f, 0.0f, 0.0f};
	memcpy(config->fir_coef, coef, sizeof(coef));
}

/*
 * auto_pipeline_init() — Initialise le pipeline.
 *
 * 1. Copie la configuration
 * 2. Ouvre /dev/mem et mappe la mémoire partagée pour R5F et C7x
 * 3. Affiche les infos de version et canary pour vérifier que les firmwares sont chargés
 */
int auto_pipeline_init(AutoPipeline_t * pipeline, AutoConfig_t * config)
{
	if (pipeline == NULL || config == NULL) return -1;

	memset(pipeline, 0, sizeof(AutoPipeline_t));
	memcpy(&pipeline->config, config, sizeof(AutoConfig_t));

	printf("========================================\n");
	printf("[AUTO] Pipeline Init\n");
	printf("  Iterations : %d\n", config->num_iterations);
	printf("  Signal     : amp=%.2f omega=%.4f phi=%.4f\n",
			config->signal_amp, config->signal_omega, config->signal_phi);
	printf("  FIR coefs  : ");
	for (int i = 0; i < NBR_COEF_FIR; i++) printf("%.2f ", config->fir_coef[i]);
	printf("\n========================================\n");

	/* Mapper la mémoire partagée du R5F (adresse 0xA2F00000) */
	printf("\n--- Init R5F ---\n");
	device_r5f_init(&pipeline->dev_r5f);

	/* Mapper la mémoire partagée du C7x (adresse 0xA3F00000) */
	printf("\n--- Init C7x ---\n");
	device_c7x_init(&pipeline->dev_c7x);

	return 0;
}

/*
 * auto_pipeline_start() — Démarre les deux coprocesseurs.
 *
 * Détecte l'état actuel de chaque coprocesseur et les amène
 * en WAIT_CMD (prêts à recevoir des commandes).
 * Écrit aussi les coefficients FIR dans la mémoire du C7x.
 */
int auto_pipeline_start(AutoPipeline_t * pipeline)
{
	int ret;
	if (pipeline == NULL) return -1;

	printf("\n[AUTO] Starting coprocessors...\n");

	/* Amener le R5F en WAIT_CMD (gère READY, WAIT_CMD, STOPPED, etc.) */
	ret = ensure_ready(pipeline, "R5F",
	        device_r5f_get_state(&pipeline->dev_r5f),
	        STATE_R5F_READY, STATE_R5F_WAIT_CMD, STATE_R5F_STOPPED,
	        (void(*)(void*,uint32_t))device_r5f_set_cmd, &pipeline->dev_r5f,
	        CMD_R5F_START, wait_r5f);
	if (ret) return ret;

	/* Amener le C7x en WAIT_CMD */
	ret = ensure_ready(pipeline, "C7x",
	        device_c7x_get_state(&pipeline->dev_c7x),
	        STATE_C7X_READY, STATE_C7X_WAIT_CMD, STATE_C7X_STOPPED,
	        (void(*)(void*,uint32_t))device_c7x_set_cmd, &pipeline->dev_c7x,
	        CMD_C7X_START, wait_c7x);
	if (ret) return ret;

	/* Écrire les coefficients du filtre FIR dans la mémoire partagée C7x */
	printf("[AUTO] >> C7x: Write FIR coefficients\n");
	device_c7x_write_coef(&pipeline->dev_c7x,
			pipeline->config.fir_coef, NBR_COEF_FIR);

	printf("[AUTO] Both coprocessors ready\n");
	return 0;
}

/*
 * auto_pipeline_run() — Exécute N itérations du pipeline.
 *
 * Boucle sur pipeline_iteration() avec un petit délai entre chaque.
 * S'arrête dès qu'une itération échoue.
 */
int auto_pipeline_run(AutoPipeline_t * pipeline)
{
	if (pipeline == NULL) return -1;

	int ok = 0;
	printf("\n[AUTO] Running %d iterations\n", pipeline->config.num_iterations);

	for (int i = 0; i < pipeline->config.num_iterations; i++) {
		if (pipeline_iteration(pipeline, i) != 0) {
			fprintf(stderr, "[AUTO] Iteration %d failed, stopping\n", i + 1);
			break;
		}
		ok++;
		usleep(10000);  /* 10ms de pause entre itérations */
	}

	printf("\n[AUTO] Done: %d / %d OK\n", ok, pipeline->config.num_iterations);
	return (ok == pipeline->config.num_iterations) ? 0 : -1;
}

/*
 * auto_pipeline_stop() — Arrête (ou pas) les coprocesseurs.
 *
 * Par défaut (stop_cores=0) : on ne fait rien, les coprocesseurs
 * restent en WAIT_CMD pour le prochain lancement.
 *
 * Avec -x (stop_cores=1) : on envoie CMD_STOP_APP.
 * ATTENTION : ça tue le firmware ! Il faudra le recharger via remoteproc.
 */
int auto_pipeline_stop(AutoPipeline_t * pipeline)
{
	if (pipeline == NULL) return -1;

	if (pipeline->config.stop_cores) {
		/* Mode -x : tuer les firmwares */
		printf("\n[AUTO] Killing firmware (-x)...\n");
		device_r5f_set_cmd(&pipeline->dev_r5f, CMD_R5F_STOP_APP);
		device_c7x_set_cmd(&pipeline->dev_c7x, CMD_C7X_STOP_APP);
		usleep(100000);  /* Attendre 100ms que les firmwares traitent le stop */
		printf("[AUTO] R5F: 0x%08x  C7x: 0x%08x\n",
				device_r5f_get_state(&pipeline->dev_r5f),
				device_c7x_get_state(&pipeline->dev_c7x));
	} else {
		/* Mode normal : garder les firmwares en vie */
		printf("\n[AUTO] Coprocessors kept alive (use -x to kill)\n");
	}

	return 0;
}

/*
 * auto_pipeline_exit() — Libère les ressources.
 *
 * Ferme les mappings mémoire (munmap) et les file descriptors (/dev/mem).
 * À appeler toujours en dernier, même en cas d'erreur.
 */
void auto_pipeline_exit(AutoPipeline_t * pipeline)
{
	if (pipeline == NULL) return;
	device_r5f_exit(&pipeline->dev_r5f);
	device_c7x_exit(&pipeline->dev_c7x);
	printf("[AUTO] Resources released\n");
}
