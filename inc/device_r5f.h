/*
 * device_r5f.h — Interface mémoire partagée du Cortex-R5F
 *
 * Le R5F est un MCU temps réel du SoC TI J722S.
 * Il génère un signal sinusoïdal : f(t) = amp × sin(ω·t + φ)
 *
 * Communication via mémoire partagée DDR :
 *   - Linux écrit dans ctrl.cmd      → commande pour le R5F
 *   - Linux lit status.state         → état du R5F
 *   - Linux écrit signal (amp,ω,φ)   → paramètres du sinus
 *   - Linux lit buffer.data[]        → signal généré par le R5F
 *
 * Adresses mémoire :
 *   MEM_ADDR_R5F (0xA2100000) = base de la zone mmap
 *   SHARED_MEM_R5F_ADDR (0xA2F00000) = adresse de la structure partagée
 */
#pragma once

#include <stdint.h>
#include <common/shared_data_r5f.h>

/* Zone mémoire à mapper avec mmap */
#define MEM_ADDR_R5F 0xA2100000
#define MEM_LEN_R5F (15*1024*1024)

/* Adresse de la structure partagée dans la DDR */
#define SHARED_MEM_R5F_ADDR 0xa2f00000
#define SHARED_MEM_R5F_SIZE 0x100000

#define DEV_MEM_FILE_R5F "/dev/mem"

/*
 * Structure device R5F.
 * Contient le fd, le mmap, et le pointeur vers la mémoire partagée.
 */
struct DEVICE_R5F {
	int fd;                         /* File descriptor de /dev/mem */
	size_t size_r5f;                /* Taille de la zone mappée */
	uint32_t addr_r5f;              /* Adresse physique de base */
	uint8_t * mmap_r5f;             /* Pointeur mmap */
	uint32_t offset_r5f;            /* Offset entre mmap et shared_mem */
	Shared_Data_R5f_t * shared_mem_r5f; /* Pointeur vers la structure partagée */
};
typedef struct DEVICE_R5F Device_r5f_t;

/* Ouvre /dev/mem et mappe la mémoire partagée du R5F */
void device_r5f_init(Device_r5f_t * dev);

/* Ferme le mmap et le file descriptor */
void device_r5f_exit(Device_r5f_t * dev);

/* Écrit une commande dans ctrl.cmd (CMD_START, CMD_FILL_BUF, etc.) */
void device_r5f_set_cmd(Device_r5f_t * dev, uint32_t cmd);

/* Lit l'état courant du R5F */
uint32_t device_r5f_get_state(Device_r5f_t * dev);

/* Lit le champ result et error du status */
uint32_t device_r5f_get_result(Device_r5f_t * dev);
uint32_t device_r5f_get_error(Device_r5f_t * dev);

/* Configure les paramètres du signal : amp × sin(omega × t + phi) */
void device_r5f_set_signal(Device_r5f_t * dev, float amp, float omega, float phi);

/* Accesseurs directs au buffer de données */
float * device_r5f_get_buffer_data(Device_r5f_t * dev);
uint32_t device_r5f_get_buffer_nbrs(Device_r5f_t * dev);

/* Affiche les N premiers échantillons du buffer */
void device_r5f_print_data(Device_r5f_t * dev, int nbr);
