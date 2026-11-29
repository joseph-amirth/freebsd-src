#ifndef _IO_PPT_H_
#define	_IO_PPT_H_

/*
 * The following functions should never be called directly.
 * Use 'vm_assign_pptdev()' and 'vm_unassign_pptdev()' instead.
 */
int	ppt_assign_device(struct vm *vm, int bus, int slot, int func);
int	ppt_unassign_device(struct vm *vm, int bus, int slot, int func);
int	ppt_unassign_all(struct vm *vm);

#endif
