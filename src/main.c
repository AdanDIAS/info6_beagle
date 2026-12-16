/*
 * main.c — Point d'entrée de Test_Auto
 *
 * Programme Linux qui orchestre les coprocesseurs R5F et C7x.
 *
 * Options :
 *   -n <N>    Itérations    -a <amp>   Amplitude
 *   -w <omega> Pulsation    -p <phi>   Phase
 *   -s <N>    Samples       -t <ms>    Timeout
 *   -x        Kill firmware  -h        Aide
 */
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <string.h>
#include <math.h>

#include "auto_pipeline.h"

static void print_usage(const char * prog)
{
	printf("========================================\n");
	printf(" Test_Auto - BeagleY-AI R5F + C7x Auto \n");
	printf("========================================\n");
	printf("Usage: %s [options]\n", prog);
	printf("\nOptions:\n");
	printf("  -n <N>       Number of iterations (default: %d)\n", AUTO_DEFAULT_ITERATIONS);
	printf("  -a <amp>     Signal amplitude     (default: %.1f)\n", AUTO_DEFAULT_SIGNAL_AMP);
	printf("  -w <omega>   Signal pulsation     (default: %.4f)\n", AUTO_DEFAULT_SIGNAL_OMEGA);
	printf("  -p <phi>     Signal init phase    (default: %.1f)\n", AUTO_DEFAULT_SIGNAL_PHI);
	printf("  -s <N>       Samples to print     (default: %d)\n", AUTO_DEFAULT_PRINT_SAMPLES);
	printf("  -t <ms>      Timeout per step     (default: %d ms)\n", AUTO_DEFAULT_TIMEOUT_MS);
	printf("  -x           Kill firmware at exit (needs remoteproc reload)\n");
	printf("  -h           Show this help\n");
	printf("========================================\n");
}

int main(int argc, char * argv[])
{
	AutoConfig_t config;
	AutoPipeline_t pipeline;
	int ret, opt;

	/* Valeurs par défaut */
	auto_config_defaults(&config);

	/* Parser les arguments CLI avec getopt */
	while ((opt = getopt(argc, argv, "n:a:w:p:s:t:xh")) != -1) {
		switch (opt) {
		case 'n': config.num_iterations = atoi(optarg); break;
		case 'a': config.signal_amp = atof(optarg); break;
		case 'w': config.signal_omega = atof(optarg); break;
		case 'p': config.signal_phi = atof(optarg); break;
		case 's': config.print_samples = atoi(optarg); break;
		case 't': config.timeout_ms = atoi(optarg); break;
		case 'x': config.stop_cores = 1; break;
		case 'h': default: print_usage(argv[0]); exit(EXIT_SUCCESS);
		}
	}

	printf("========================================\n");
	printf(" Test_Auto - BeagleY-AI R5F + C7x Auto \n");
	printf(" Pipeline: R5F(signal) -> C7x(FIR)     \n");
	printf("========================================\n\n");

	/* 1. Init : ouvre /dev/mem, mappe les mémoires partagées R5F + C7x */
	ret = auto_pipeline_init(&pipeline, &config);
	if (ret != 0) { fprintf(stderr, "Pipeline init failed\n"); exit(EXIT_FAILURE); }

	/* 2. Start : amène les coprocesseurs en WAIT_CMD + écrit coefs FIR */
	ret = auto_pipeline_start(&pipeline);
	if (ret != 0) { auto_pipeline_exit(&pipeline); exit(EXIT_FAILURE); }

	/* 3. Run : boucle N itérations du pipeline */
	ret = auto_pipeline_run(&pipeline);

	/* 4. Stop : garde les coprocesseurs en vie (ou les tue avec -x) */
	auto_pipeline_stop(&pipeline);

	/* 5. Exit : ferme mmap et file descriptors */
	auto_pipeline_exit(&pipeline);

	printf("\n========================================\n");
	printf(" Test_Auto %s\n", (ret == 0) ? "PASSED" : "FAILED");
	printf("========================================\n");

	return (ret == 0) ? EXIT_SUCCESS : EXIT_FAILURE;
}
