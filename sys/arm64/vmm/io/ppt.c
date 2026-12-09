/*-
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Copyright (c) 2011 NetApp, Inc.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY NETAPP, INC ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL NETAPP, INC OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

/*
 * XXX Copied from sys/amd64/vmm/io/ppt.c, but only on demand.
 *
 * Code that requires missing functionality is disabled using ifdefs.
 */

#include <sys/types.h>
#include <sys/bus.h>
#include <sys/errno.h>
#include <sys/kernel.h>
#include <sys/module.h>
#include <sys/param.h>
#include <sys/pciio.h>
#include <sys/queue.h>
#include <sys/systm.h>
#include <sys/lock.h>
#include <sys/sx.h>

#include <dev/pci/pcireg.h>
#include <dev/pci/pcivar.h>
#include <dev/vmm/vmm_vm.h>

#include <machine/vmm.h>

#include "ppt.h"

static struct sx ppt_mtx;
SX_SYSINIT(ppt_mtx, &ppt_mtx, "ppt_mtx");
#define	PPT_LOCK()		sx_xlock(&ppt_mtx)
#define	PPT_UNLOCK()		sx_xunlock(&ppt_mtx)
#define	PPT_ASSERT_LOCKED()	sx_assert(&ppt_mtx, SA_XLOCKED)

struct pptdev {
	device_t	dev;
	struct vm	*vm;			/* owner of this device */
	bool		resetting;		/* reset in progress */
	TAILQ_ENTRY(pptdev)	next;
};

static TAILQ_HEAD(, pptdev) pptdev_list = TAILQ_HEAD_INITIALIZER(pptdev_list);

static int
ppt_probe(device_t dev)
{
#ifdef TODO /* Silence unused warnings/errors */
	int bus, slot, func;
#endif
	struct pci_devinfo *dinfo;

	dinfo = (struct pci_devinfo *)device_get_ivars(dev);

#ifdef TODO /* Silence unused warnings/errors */
	bus = pci_get_bus(dev);
	slot = pci_get_slot(dev);
	func = pci_get_function(dev);
#endif

	/*
	 * To qualify as a pci passthrough device a device must:
	 * - be allowed by administrator to be used in this role
	 * - be an endpoint device
	 */
	if ((dinfo->cfg.hdrtype & PCIM_HDRTYPE) != PCIM_HDRTYPE_NORMAL)
		return (ENXIO);
#ifdef TODO /* Add some allowlist for pptdevs */
	else if (vmm_is_pptdev(bus, slot, func))
		return (0);
	else
		/*
		 * Returning BUS_PROBE_NOWILDCARD here matches devices that the
		 * SR-IOV infrastructure specified as "ppt" passthrough devices.
		 * All normal devices that did not have "ppt" specified as their
		 * driver will not be matched by this.
		 */
		return (BUS_PROBE_NOWILDCARD);
#else
	/*
	 * XXX This will claim any device which is probed by this driver. In
	 * particular, this will claim ALL pci devices if this driver is present
	 * at boot-time, so do NOT load vmm.ko at boot-time.
	 *
	 * x86 land uses a bunch of environment variables (pptdevs, pptdevs2,
	 * pptdevs3) as an allowlist, while perhaps a sysctl is the ideal
	 * solution going forward.
	 */
	return 0;
#endif
}

static int
ppt_attach(device_t dev)
{
	struct pptdev *ppt;
#ifdef TODO /* Silence unused warnings/errors */
	uint16_t cmd, cmd1;
	int error;
#else
	uint16_t cmd;
#endif

	ppt = device_get_softc(dev);

	PPT_LOCK();
#ifdef TODO /* Silence unused warnings/errors */
	cmd1 = cmd = pci_read_config(dev, PCIR_COMMAND, 2);
#else
	cmd = pci_read_config(dev, PCIR_COMMAND, 2);
#endif
	cmd &= ~(PCIM_CMD_PORTEN | PCIM_CMD_MEMEN | PCIM_CMD_BUSMASTEREN);
	pci_write_config(dev, PCIR_COMMAND, cmd, 2);
#ifdef TODO /* IOMMU support is required */
	error = iommu_remove_device(iommu_host_domain(), dev, pci_get_rid(dev));
	if (error != 0) {
		pci_write_config(dev, PCIR_COMMAND, cmd1, 2);
		PPT_UNLOCK();
		return (error);
	}
	num_pptdevs++;
#endif
	TAILQ_INSERT_TAIL(&pptdev_list, ppt, next);
	ppt->dev = dev;
	PPT_UNLOCK();

	if (bootverbose)
		device_printf(dev, "attached\n");

	return (0);
}

static int
ppt_detach(device_t dev)
{
	struct pptdev *ppt;
	int error;

	error = 0;
	ppt = device_get_softc(dev);

	PPT_LOCK();
	if (ppt->vm != NULL) {
		error = EBUSY;
		goto out;
	}
#ifdef TODO /* IOMMU support is required */
	if (iommu_host_domain() != NULL) {
		error = iommu_add_device(iommu_host_domain(), dev,
		    pci_get_rid(dev));
		if (error != 0)
			goto out;
	}
	num_pptdevs--;
#endif
	TAILQ_REMOVE(&pptdev_list, ppt, next);
out:
	PPT_UNLOCK();

	return (error);
}

static device_method_t ppt_methods[] = {
	/* Device interface */
	DEVMETHOD(device_probe,		ppt_probe),
	DEVMETHOD(device_attach,	ppt_attach),
	DEVMETHOD(device_detach,	ppt_detach),
	{0, 0}
};

DEFINE_CLASS_0(ppt, ppt_driver, ppt_methods, sizeof(struct pptdev));
DRIVER_MODULE(ppt, pci, ppt_driver, NULL, NULL);

static int
ppt_find(struct vm *vm, int domain, int bus, int slot, int func, struct pptdev **pptp)
{
	device_t dev;
	struct pptdev *ppt;
	int d, b, s, f;

	PPT_ASSERT_LOCKED();

	for (;;) {
		TAILQ_FOREACH(ppt, &pptdev_list, next) {
			dev = ppt->dev;
			d = pci_get_domain(dev);
			b = pci_get_bus(dev);
			s = pci_get_slot(dev);
			f = pci_get_function(dev);
			if (domain == d && bus == b && slot == s && func == f)
				break;
		}

		if (ppt == NULL)
			return (ENOENT);
		if (ppt->vm != vm)	/* Make sure we own this device. */
			return (EBUSY);
		if (!ppt->resetting)
			break;
		/*
		 * Once resetting is set, every exit from ppt_reset_device(),
		 * ppt_assign_device(), and ppt_unassign_device() reacquires
		 * ppt_mtx, clears resetting, and wakes us. The wait itself
		 * is bounded.
		 */
		sx_sleep(ppt, &ppt_mtx, 0, "pptrst", 0);
	}

	*pptp = ppt;
	return (0);
}

static void
ppt_pci_reset(device_t dev)
{

	if (pcie_flr(dev,
	     max(pcie_get_max_completion_timeout(dev) / 1000, 10), true))
		return;

	pci_power_reset(dev);
}

static uint16_t
ppt_bar_enables(struct pptdev *ppt)
{
	struct pci_map *pm;
	uint16_t cmd;

	cmd = 0;
	for (pm = pci_first_bar(ppt->dev); pm != NULL; pm = pci_next_bar(pm)) {
		if (PCI_BAR_IO(pm->pm_value))
			cmd |= PCIM_CMD_PORTEN;
		if (PCI_BAR_MEM(pm->pm_value))
			cmd |= PCIM_CMD_MEMEN;
	}
	return (cmd);
}

int
ppt_assign_device(struct vm *vm, int domain, int bus, int slot, int func)
{
	struct pptdev *ppt;
	int error;
	uint16_t cmd;

	PPT_LOCK();
	/* Passing NULL requires the device to be unowned. */
	error = ppt_find(NULL, domain, bus, slot, func, &ppt);
	if (error != 0)
		goto out_locked;

	ppt->resetting = true;
	ppt->vm = vm;

	/* Release the lock to allow for longer reset cycles */
	PPT_UNLOCK();
	pci_save_state(ppt->dev);
	ppt_pci_reset(ppt->dev);
	pci_restore_state(ppt->dev);
	PPT_LOCK();

#ifdef TODO /* IOMMU support is required */
	error = iommu_add_device(vm_iommu_domain(vm), ppt->dev,
	    pci_get_rid(ppt->dev));
	if (error != 0)
		goto out_reset;
#endif
	cmd = pci_read_config(ppt->dev, PCIR_COMMAND, 2);
#ifdef TODO /* Requires IOMMU support */
	cmd |= PCIM_CMD_BUSMASTEREN | ppt_bar_enables(ppt);
#else
	cmd |= ppt_bar_enables(ppt); /* Keep bus mastering off */
#endif
	pci_write_config(ppt->dev, PCIR_COMMAND, cmd, 2);
#ifdef TODO /* Dead code */
out_reset:
	if (error != 0)
		ppt->vm = NULL;
#endif
	ppt->resetting = false;
	wakeup(ppt);
out_locked:
	PPT_UNLOCK();
	return (error);
}

int
ppt_unassign_device(struct vm *vm, int domain, int bus, int slot, int func)
{
	struct pptdev *ppt;
	int error;
	uint16_t cmd;

	PPT_LOCK();
	error = ppt_find(vm, domain, bus, slot, func, &ppt);
	if (error != 0)
		goto out;

	cmd = pci_read_config(ppt->dev, PCIR_COMMAND, 2);
	cmd &= ~(PCIM_CMD_PORTEN | PCIM_CMD_MEMEN | PCIM_CMD_BUSMASTEREN);
	pci_write_config(ppt->dev, PCIR_COMMAND, cmd, 2);
	ppt->resetting = true;

	/* Release the lock to allow for longer reset/teardown cycles */
	PPT_UNLOCK();
	pci_save_state(ppt->dev);
	ppt_pci_reset(ppt->dev);
	pci_restore_state(ppt->dev);
#ifdef TODO /* MMIO and MSI support required */
	ppt_unmap_all_mmio(vm, ppt);
	ppt_teardown_msi(ppt);
	ppt_teardown_msix(ppt);
#endif
	PPT_LOCK();

#ifdef TODO /* IOMMU support required */
	error = iommu_remove_device(vm_iommu_domain(vm), ppt->dev,
	    pci_get_rid(ppt->dev));
#endif
	ppt->vm = NULL;
	ppt->resetting = false;
	wakeup(ppt);
out:
	PPT_UNLOCK();
	return (error);
}

int
ppt_unassign_all(struct vm *vm)
{
	struct pptdev *ppt;
	int domain, bus, slot, func;
	device_t dev;

	TAILQ_FOREACH(ppt, &pptdev_list, next) {
		if (ppt->vm == vm) {
			dev = ppt->dev;
			domain = pci_get_domain(dev);
			bus = pci_get_bus(dev);
			slot = pci_get_slot(dev);
			func = pci_get_function(dev);
			vm_unassign_pptdev(vm, domain, bus, slot, func);
		}
	}

	return (0);
}

int
ppt_setup_msi(struct vm *vm, int domain, int bus, int slot, int func,
	      uint64_t addr, uint64_t msg, int numvec)
{
	int error;
	struct pptdev *ppt;

	PPT_LOCK();
	error = ppt_find(vm, domain, bus, slot, func, &ppt);
	if (error)
		goto out;

	/*
	 * XXX A great deal more happens in the x86 driver but that is omitted
	 * for the sake of brevity.
	 */
	if (numvec != 0) {
		error = ENOSYS;
	}

out:
	PPT_UNLOCK();
	return error;
}
