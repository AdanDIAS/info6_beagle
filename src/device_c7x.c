/*
 * device_c7x.c
 *
 * Device interface for C7x DSP coprocessor (auto mode)
 * Adapted from Test_C7X for unified pipeline usage
 */
#include <stdlib.h>
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <errno.h>
#include <string.h>

#include "device_c7x.h"

static void c7x_perror(const char *msg);

void device_c7x_init(Device_c7x_t * dev)
{
	if (dev == NULL) {
		return;
	}

	// Ouvrir le fichier de mémoire
	dev->fd = open(DEV_MEM_FILE_C7X, O_RDWR | O_SYNC);
	if (dev->fd < 0) {
		c7x_perror("Failed to open /dev/mem for C7x");
		exit(EXIT_FAILURE);
	}

	dev->size = MEM_LEN_C7X;
	dev->addr = MEM_ADDR_C7X;

	// Mapper la mémoire partagée
	printf("[AUTO] MMAP C7X : addr = 0x%08x - size = 0x%lx \n", dev->addr, dev->size);
	dev->mmap = mmap((void*) NULL,  dev->size, PROT_READ | PROT_WRITE,
			MAP_SHARED | MAP_NORESERVE, dev->fd, dev->addr);
	if (dev->mmap == MAP_FAILED) {
		c7x_perror("mmap c7x failed");
		close(dev->fd);
		exit(EXIT_FAILURE);
	}

	dev->offset = SHARED_MEM_C7X_ADDR - MEM_ADDR_C7X;

	dev->shared_mem = (Shared_Data_C7x_t*) (dev->mmap + dev->offset);

	printf("[AUTO] Shared Mem C7X = %p (offset 0x%08x)\n", dev->shared_mem, dev->offset);
	printf("   C7X Version Major 0x%02x\n", dev->shared_mem->version_major);
	printf("   C7X Version Minor 0x%02x\n", dev->shared_mem->version_minor);
	printf("   C7X Version Patch 0x%02x\n", dev->shared_mem->version_patch);
	printf("   C7X Canary :  0x%08x\n", dev->shared_mem->canary);
}

void device_c7x_exit(Device_c7x_t * dev) {
	if (dev == NULL) {
		return;
	}

	// Nettoyer
	munmap(dev->mmap, dev->size);
	close(dev->fd);
}

void device_c7x_set_cmd(Device_c7x_t * dev, uint32_t cmd)
{
	if (dev == NULL) {
		return;
	}

	dev->shared_mem->ctrl.cmd = cmd;
}

uint32_t device_c7x_get_state(Device_c7x_t * dev)
{
	if (dev == NULL) {
		return 0xFFFFFFFF;
	}

	return dev->shared_mem->status.state;
}

uint32_t device_c7x_get_result(Device_c7x_t * dev)
{
	if (dev == NULL) {
		return 0xFFFFFFFF;
	}

	return dev->shared_mem->status.result;
}

uint32_t device_c7x_get_error(Device_c7x_t * dev)
{
	if (dev == NULL) {
		return 0xFFFFFFFF;
	}

	return dev->shared_mem->status.error;
}

void device_c7x_write_coef(Device_c7x_t * dev, float * coef, size_t nbr_coef)
{
	if (dev == NULL || coef == NULL) {
		return;
	}

	if (nbr_coef > dev->shared_mem->fir.nbrs) {
		printf("[AUTO] Error Write FIR Coef : Out of range\n");
		return;
	}

	for(int i = 0; i < nbr_coef; i++) {
		dev->shared_mem->fir.coef[i] = coef[i];
	}
}

void device_c7x_write_data(Device_c7x_t * dev, float * data, size_t nbr_data)
{
	if (dev == NULL || data == NULL) {
		return;
	}

	if (nbr_data > dev->shared_mem->buffer_in.nbrs) {
		printf("[AUTO] Error Write Data : Out of range\n");
		return;
	}

	for(int i = 0; i < nbr_data; i++) {
		dev->shared_mem->buffer_in.data[i] = data[i];
	}
}

float * device_c7x_get_buffer_in(Device_c7x_t * dev)
{
	if (dev == NULL) {
		return NULL;
	}
	return dev->shared_mem->buffer_in.data;
}

float * device_c7x_get_buffer_out(Device_c7x_t * dev)
{
	if (dev == NULL) {
		return NULL;
	}
	return dev->shared_mem->buffer_out.data;
}

uint32_t device_c7x_get_buffer_nbrs(Device_c7x_t * dev)
{
	if (dev == NULL) {
		return 0;
	}
	return dev->shared_mem->buffer_out.nbrs;
}

void device_c7x_print_data_in(Device_c7x_t * dev, int nbr)
{
	if (dev == NULL) {
		return;
	}

	for(int i = 0; i < nbr; i++) {
		printf("%f ", dev->shared_mem->buffer_in.data[i]);
		if ((i+1) % 8 == 0) {
			printf("\n");
		}
	}
}

void device_c7x_print_data_out(Device_c7x_t * dev, int nbr)
{
	if (dev == NULL) {
		return;
	}

	for(int i = 0; i < nbr; i++) {
		printf("%f ", dev->shared_mem->buffer_out.data[i]);
		if ((i+1) % 8 == 0) {
			printf("\n");
		}
	}
}

static void c7x_perror(const char *msg) {
    fprintf(stderr, "%s: %s\n", msg, strerror(errno));
}
