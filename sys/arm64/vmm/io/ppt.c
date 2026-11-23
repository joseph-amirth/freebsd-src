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

#include "ppt.h"

static struct sx ppt_mtx;
SX_SYSINIT(ppt_mtx, &ppt_mtx, "ppt_mtx");
#define	PPT_LOCK()		sx_xlock(&ppt_mtx)
#define	PPT_UNLOCK()		sx_xunlock(&ppt_mtx)
#define	PPT_ASSERT_LOCKED()	sx_assert(&ppt_mtx, SA_XLOCKED)

struct pptdev {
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

int
ppt_assign_device(struct vm *vm, int bus, int slot, int func)
{
	return ENOSYS;
}

int
ppt_unassign_device(struct vm *vm, int bus, int slot, int func)
{
	return ENOSYS;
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
