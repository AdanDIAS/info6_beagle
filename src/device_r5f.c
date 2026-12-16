/*
 * device_r5f.c
 *
 * Device interface for Cortex-R5F coprocessor (auto mode)
 * Adapted from Test_R5F for unified pipeline usage
 */
#include <stdlib.h>
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <errno.h>
#include <string.h>

#include "device_r5f.h"

static void r5f_perror(const char *msg);

void device_r5f_init(Device_r5f_t * dev)
{
	if (dev == NULL) {
		return;
	}

	// Ouvrir le fichier de mémoire
	dev->fd = open(DEV_MEM_FILE_R5F, O_RDWR | O_SYNC);
	if (dev->fd < 0) {
		r5f_perror("Failed to open /dev/mem for R5F");
		exit(EXIT_FAILURE);
	}

	dev->size_r5f = MEM_LEN_R5F;
	dev->addr_r5f = MEM_ADDR_R5F;

	// Mapper la mémoire partagée
	printf("[AUTO] MMAP R5F : addr = 0x%08x - size = 0x%lx \n", dev->addr_r5f, dev->size_r5f);
	dev->mmap_r5f = mmap((void*) NULL,  dev->size_r5f, PROT_READ | PROT_WRITE,
			MAP_SHARED | MAP_NORESERVE, dev->fd, dev->addr_r5f);
	if (dev->mmap_r5f == MAP_FAILED) {
		r5f_perror("mmap r5f failed");
		close(dev->fd);
		exit(EXIT_FAILURE);
	}

	dev->offset_r5f = SHARED_MEM_R5F_ADDR - MEM_ADDR_R5F;

	dev->shared_mem_r5f = (Shared_Data_R5f_t*) (dev->mmap_r5f + dev->offset_r5f);

	printf("[AUTO] Shared Mem R5F = %p (offset 0x%08x)\n", dev->shared_mem_r5f, dev->offset_r5f);
	printf("   R5F Version Major 0x%02x\n", dev->shared_mem_r5f->version_major);
	printf("   R5F Version Minor 0x%02x\n", dev->shared_mem_r5f->version_minor);
	printf("   R5F Version Patch 0x%02x\n", dev->shared_mem_r5f->version_patch);
	printf("   R5F Canary :  0x%08x\n", dev->shared_mem_r5f->canary);
}

void device_r5f_exit(Device_r5f_t * dev) {
	if (dev == NULL) {
		return;
	}

	// Nettoyer
	munmap(dev->mmap_r5f, dev->size_r5f);
	close(dev->fd);
}

void device_r5f_set_cmd(Device_r5f_t * dev, uint32_t cmd)
{
	if (dev == NULL) {
		return;
	}

	dev->shared_mem_r5f->ctrl.cmd = cmd;
}

uint32_t device_r5f_get_state(Device_r5f_t * dev)
{
	if (dev == NULL) {
		return 0xFFFFFFFF;
	}

	return dev->shared_mem_r5f->status.state;
}

uint32_t device_r5f_get_result(Device_r5f_t * dev)
{
	if (dev == NULL) {
		return 0xFFFFFFFF;
	}

	return dev->shared_mem_r5f->status.result;
}

uint32_t device_r5f_get_error(Device_r5f_t * dev)
{
	if (dev == NULL) {
		return 0xFFFFFFFF;
	}

	return dev->shared_mem_r5f->status.error;
}

void device_r5f_set_signal(Device_r5f_t * dev, float amp, float omega, float phi)
{
	if (dev == NULL) {
		return;
	}

	dev->shared_mem_r5f->signal.amp = amp;
	dev->shared_mem_r5f->signal.omega = omega;
	dev->shared_mem_r5f->signal.phi = phi;
}

float * device_r5f_get_buffer_data(Device_r5f_t * dev)
{
	if (dev == NULL) {
		return NULL;
	}
	return dev->shared_mem_r5f->buffer.data;
}

uint32_t device_r5f_get_buffer_nbrs(Device_r5f_t * dev)
{
	if (dev == NULL) {
		return 0;
	}
	return dev->shared_mem_r5f->buffer.nbrs;
}

void device_r5f_print_data(Device_r5f_t * dev, int nbr)
{
	if (dev == NULL) {
		return;
	}

	for(int i = 0; i < nbr; i++) {
		printf("%f ", dev->shared_mem_r5f->buffer.data[i]);
		if ((i+1) % 8 == 0) {
			printf("\n");
		}
	}
}

static void r5f_perror(const char *msg) {
    fprintf(stderr, "%s: %s\n", msg, strerror(errno));
}
