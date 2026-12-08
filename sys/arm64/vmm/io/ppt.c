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
	TAILQ_ENTRY(pptdev)	next;
};

static TAILQ_HEAD(, pptdev) pptdev_list = TAILQ_HEAD_INITIALIZER(pptdev_list);

static int
ppt_probe(device_t dev)
{
	int bus, slot, func;
	struct pci_devinfo *dinfo;

	dinfo = (struct pci_devinfo *)device_get_ivars(dev);

	/*
	 * To qualify as a pci passthrough device a device must:
	 * - be allowed by administrator to be used in this role
	 * - be an endpoint device
	 */
	if ((dinfo->cfg.hdrtype & PCIM_HDRTYPE) != PCIM_HDRTYPE_NORMAL)
		return (ENXIO);

	bus = pci_get_bus(dev);
	slot = pci_get_slot(dev);
	func = pci_get_function(dev);

	/* Hardcode for testing on QEMU */
	if (bus == 0 && slot == 2 && func == 0) {
		return 0;
	}

	/* Hardcode for testing on rock 5T */
	if (bus == 26 && slot == 0 && func == 0) {
		return 0;
	}
	if (bus == 26 && slot == 0 && func == 1) {
		return 0;
	}
	if (bus == 26 && slot == 0 && func == 2) {
		return 0;
	}
	if (bus == 26 && slot == 0 && func == 3) {
		return 0;
	}

	return ENXIO;
}

static int
ppt_attach(device_t dev)
{
	struct pptdev *ppt;
	uint16_t cmd;

	ppt = device_get_softc(dev);

	PPT_LOCK();
	cmd = pci_read_config(dev, PCIR_COMMAND, 2);
	cmd &= ~(PCIM_CMD_PORTEN | PCIM_CMD_MEMEN | PCIM_CMD_BUSMASTEREN);
	pci_write_config(dev, PCIR_COMMAND, cmd, 2);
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

	ppt = device_get_softc(dev);

	PPT_LOCK();
	if (ppt->vm != NULL) {
		error = EBUSY;
		goto out;
	}
	TAILQ_REMOVE(&pptdev_list, ppt, next);
	error = 0;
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

		break;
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
		goto out;

	pci_save_state(ppt->dev);
	ppt_pci_reset(ppt->dev);
	pci_restore_state(ppt->dev);

	ppt->vm = vm;
	cmd = pci_read_config(ppt->dev, PCIR_COMMAND, 2);
	cmd |= ppt_bar_enables(ppt); /* Keep bus mastering off */
	pci_write_config(ppt->dev, PCIR_COMMAND, cmd, 2);
out:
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

	pci_save_state(ppt->dev);
	ppt_pci_reset(ppt->dev);
	pci_restore_state(ppt->dev);
	ppt->vm = NULL;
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

	if (numvec != 0) {
		error = EINVAL;
	}

out:
	PPT_UNLOCK();
	return error;
}
