/*
 * device_c7x.h — Interface mémoire partagée du DSP C7x
 *
 * Le C7x est un DSP (Digital Signal Processor) du SoC TI J722S.
 * Il applique un filtre FIR sur un buffer de données.
 *
 * Communication via mémoire partagée DDR :
 *   - Linux écrit dans ctrl.cmd    → commande pour le C7x
 *   - Linux lit status.state       → état du C7x (READY, WORKING, FINISH...)
 *   - Linux écrit fir.coef[]       → coefficients du filtre FIR
 *   - Linux écrit buffer_in.data[] → données d'entrée à filtrer
 *   - Linux lit buffer_out.data[]  → résultat filtré
 *
 * Adresses mémoire :
 *   MEM_ADDR_C7X (0xA3100000) = base de la zone mmap
 *   SHARED_MEM_C7X_ADDR (0xA3F00000) = adresse de la structure partagée
 */
#pragma once

#include <stdint.h>
#include <common/shared_data_c7x.h>

/* Zone mémoire à mapper avec mmap */
#define MEM_ADDR_C7X 0xA3100000
#define MEM_LEN_C7X (15*1024*1024)

/* Adresse de la structure partagée dans la DDR */
#define SHARED_MEM_C7X_ADDR 0xa3f00000
#define SHARED_MEM_C7X_SIZE 0x100000

#define DEV_MEM_FILE_C7X "/dev/mem"

/*
 * Structure device C7x.
 * Contient le fd, le mmap, et le pointeur vers la mémoire partagée.
 */
struct DEVICE_C7X {
	int fd;                        /* File descriptor de /dev/mem */
	size_t size;                   /* Taille de la zone mappée */
	uint32_t addr;                 /* Adresse physique de base */
	uint8_t * mmap;                /* Pointeur mmap retourné par le système */
	uint32_t offset;               /* Offset entre mmap et shared_mem */
	Shared_Data_C7x_t * shared_mem; /* Pointeur vers la structure partagée */
};
typedef struct DEVICE_C7X Device_c7x_t;

/* Ouvre /dev/mem et mappe la mémoire partagée du C7x */
void device_c7x_init(Device_c7x_t * dev);

/* Ferme le mmap et le file descriptor */
void device_c7x_exit(Device_c7x_t * dev);

/* Écrit une commande dans ctrl.cmd (CMD_START, CMD_RUN_FIR, etc.) */
void device_c7x_set_cmd(Device_c7x_t * dev, uint32_t cmd);

/* Lit l'état courant du C7x (READY, WAIT_CMD, WORKING, FINISH, STOPPED) */
uint32_t device_c7x_get_state(Device_c7x_t * dev);

/* Lit le champ result du status */
uint32_t device_c7x_get_result(Device_c7x_t * dev);

/* Lit le code d'erreur */
uint32_t device_c7x_get_error(Device_c7x_t * dev);

/* Écrit les coefficients du filtre FIR dans la mémoire partagée */
void device_c7x_write_coef(Device_c7x_t * dev, float * coef, size_t nbr_coef);

/* Écrit les données d'entrée dans buffer_in */
void device_c7x_write_data(Device_c7x_t * dev, float * data, size_t nbr_data);

/* Accesseurs directs aux buffers */
float * device_c7x_get_buffer_in(Device_c7x_t * dev);
float * device_c7x_get_buffer_out(Device_c7x_t * dev);
uint32_t device_c7x_get_buffer_nbrs(Device_c7x_t * dev);

/* Affiche les N premiers échantillons des buffers */
void device_c7x_print_data_in(Device_c7x_t * dev, int nbr);
void device_c7x_print_data_out(Device_c7x_t * dev, int nbr);
