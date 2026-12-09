# 15-612 Project Report

## Important links

[Original project proposal](https://docs.google.com/presentation/d/1xS7QUXeggzGdSF89w8c4R2icj_1IsK3qPHlCSfHC8lE/edit?usp=sharing)

[Code](https://github.com/joseph-amirth/freebsd-src/tree/15-612-project-report)

## Objective

Add ARM64 support for PCI passthrough in the bhyve FreeBSD hypervisor, driving
a simple passed-through PCI device successfully from a guest.

## Results

- During PCI bus enumeration, FreeBSD guest recognizes a PCI serial port that
  has been passed through.

- FreeBSD guest attaches a driver to the passed-through PCI serial port, and is
  also able to drive it in polled mode and by using I/O address space (that is,
  without interrupts, and without MMIO).

- FreeBSD guest is able to write bytes to the passed-through PCI serial port.
  Additionally, with the help of a loopback connected to the other end of the
  serial port, it is also able to successfully receive the same bytes.

Loopback test working correctly:

```
root@selfbuilt:~ # stty -f /dev/cuau1.init raw -echo
root@selfbuilt:~ # cat /dev/cuau1 &
root@selfbuilt:~ # cat > /dev/cuau1
Hello world!!!
Hello world!!!
```

## Implementation

Below is a brief overview of the code that achieved the above results.

### ARM64 PPT driver

By copying from `sys/amd64/vmm/io/ppt.*` as required, an ARM64 PPT driver has
been implemented which is able to correctly manage bhyve virtual machines'
ownership of passed-through devices.

Output from `pciconf -l` showing the PPT driver attached to PCI devices:

```
root@rock5t-freebsd:~ # pciconf -l
nvme0@pci0:1:0:0:       class=0x010802 rev=0x01 hdr=0x00 vendor=0x10ec device=0x5765 subvendor=0x10ec subdevice=0x5765
ppt3@pci1:26:0:0:       class=0x070002 rev=0x00 hdr=0x00 vendor=0x125b device=0x9100 subvendor=0xa000 subdevice=0x1000
uart1@pci1:26:0:1:      class=0x070002 rev=0x00 hdr=0x00 vendor=0x125b device=0x9100 subvendor=0xa000 subdevice=0x1000
uart2@pci1:26:0:2:      class=0x070002 rev=0x00 hdr=0x00 vendor=0x125b device=0x9100 subvendor=0xa000 subdevice=0x1000
uart3@pci1:26:0:3:      class=0x070002 rev=0x00 hdr=0x00 vendor=0x125b device=0x9100 subvendor=0xa000 subdevice=0x1000
ppt0@pci2:51:0:0:       class=0x028000 rev=0x00 hdr=0x00 vendor=0x10ec device=0xb852 subvendor=0x1a3b subdevice=0x5480
ppt1@pci3:76:0:0:       class=0x020000 rev=0x05 hdr=0x00 vendor=0x10ec device=0x8125 subvendor=0x10ec subdevice=0x0123
ppt2@pci4:101:0:0:      class=0x020000 rev=0x05 hdr=0x00 vendor=0x10ec device=0x8125 subvendor=0x10ec subdevice=0x0123
```

Additionally, it is also able to correctly no-op when a guest asks for *zero*
MSIs (`ppt_setup_msi`), which is necessary even if the guest does not actually
intend to set up MSIs.

### Happy accident

An ASIX AX99100 PCIe serial port controller was used for testing, and the
FreeBSD guest driver worked despite not having support for direct MMIO or
interrupt injection support!

The reason it worked like so is because:

- The FreeBSD driver prefers I/O address space over memory address space with
  an I/O BAR being present on the device, and I/O address space is emulated in
  bhyve.

  ```
  uart1@pci0:0:2:0:       class=0x070002 rev=0x00 hdr=0x00 vendor=0x125b device=0x9100 subvendor=0xa000 subdevice=0x1000
      bar   [10] = type I/O Port, range 32, base 0xdf000080, size 8, enabled
      bar   [14] = type Memory, range 32, base 0xa0002000, size 4096, enabled
      bar   [24] = type Memory, range 32, base 0xa0003000, size 4096, enabled
  ```

- The FreeBSD driver uses MSI only if precisely 1 message is advertised, while
  this serial port advertises 8 MSIs.

  ```
  uart1@pci0:0:2:0:       class=0x070002 rev=0x00 hdr=0x00 vendor=0x125b device=0x9100 subvendor=0xa000 subdevice=0x1000
      cap 05[50] = MSI supports 8 messages, 64 bit 
      cap 01[78] = powerspec 3  supports D0 D1 D2 D3  current D0
      cap 10[80] = PCI-Express 2 legacy endpoint max data 128(512) RO NS
                   max read 512
                   link x1(x1) speed 2.5(2.5) ASPM disabled(L0s) ClockPM disabled
  ```

- bhyve explicitly disables legacy interrupts for all of its devices (emulated
  or passed-through), thus not allowing the FreeBSD guest driver to resort to
  legacy interrupts. Thus, the FreeBSD guest driver was forced to enter polled
  mode.

Whereas one might have expected to hack the guest driver in order to get it to
work in the absence of MMIO/interrupts, such hacks had already been made for
us! On the contrary, to test direct MMIO and interrupt delivery with the same
device, the guest driver will have to be modified.

### Disabling bus mastering

Bus mastering of the physical device is kept disabled even when a device is
assigned to a VM due to the absence of IOMMU support. It should ideally be
turned on as it is in the AMD64 PPT driver.

To ensure the guest is never able to see an enabled bus-mastering bit, this bit
is explicitly masked on reads of the command register, which are fully emulated
by bhyve.

### Specifying PCI domain of passed-through device

Previously, the PCI domain of passed-through devices was assumed to be 0. This
assumption pervades the bhyve user-space code and the AMD64 PPT driver.

I have updated the bhyve user-space code to remove this assumption and also
ensured that the new ARM64 PPT driver handled PCI domains properly from the
start.

I hope to get these and corresponding changes in the AMD64 PPT driver
upstreamed independent of the other parts of this implementation.

## Verification

### Required hardware

Below is a complete list of hardware required to follow this verification
procedure.

- ARM64 system with a GICv3.

  The Radxa Rock 5T is what I personally used.

- PCI serial port controller that FreeBSD can drive.

  SYBA 4 Port RS-232 DB9 Serial M.2 B+M Key Controller Card - SY-PEX15066
  ([Newegg](https://www.newegg.com/syba-model-sy-pex15066-rs-232-db9-serial-m-2-b-m-key-controller-card/p/N82E16815124191?item=9SIA3XWAXJ4314&utm_medium=ai_search&utm_campaign=ais_openai_product_feed&negg_topt=1015&utm_source=chatgpt.com&oppcref=e2c2d760-71df-4c9f-8142-1fa39c9a041a))
  worked for us with no issues, i.e., the appropriate FreeBSD driver is present
  in GENERIC, automatically attached to each port, and could be driven as
  either a TTY or a raw communication port for testing.

- On-board Ethernet chip or USB-to-Ethernet controller that FreeBSD can drive.

  This BENFEI USB 3.0 to Ethernet Adapter ([Amazon](https://a.co/d/0dYFcWtI))
  worked for us with no issues, i.e., the appropriate FreeBSD driver is present
  in GENERIC, automatically attached, and the internet could be connected to.

- Loopback tester for serial ports OR a null modem cable to connect the serial
  port via USB to another machine that can receive bytes.

### Required software

1. Obtain a bootable FreeBSD installation on the ARM64 system.

   I had success with booting a FreeBSD 16.0 CURRENT release image in ACPI mode
   on the Radxa Rock 5T using
   [edk2-rk3588](https://github.com/edk2-porting/edk2-rk3588/) for the
   firmware. Specifically, I used
   [this branch](https://github.com/edk2-porting/edk2-rk3588/pull/293), which
   additionally requires
   [this patch](https://github.com/edk2-porting/edk2-rk3588/pull/292) for the
   12GB Rock 5T variant.

1. Install the
   [`sysutils/u-boot-bhyve-arm64`](https://www.freshports.org/sysutils/u-boot-bhyve-arm64/)
   package to obtain the boot ROM necessary to run arm64 guests on bhyve.

   ```bash
   pkg install u-boot-bhyve-arm64
   ```

1. On the existing FreeBSD installation, build and install FreeBSD from source
   at
   [this branch](https://github.com/joseph-amirth/freebsd-src/tree/15-612-project-report)
   with the GENERIC config.

   Assuming the current working directory is `/usr/src`, the following commands
   may be executed to obtain and install the artifacts necessary for testing
   PCI passthrough:

   ```bash
   make -C usr.sbin/bhyve clean all
   make -C usr.sbin/bhyve install

   make -C lib/libvmmapi clean all
   make -C lib/libvmmapi install

   make buildkernel KERNCONF=GENERIC
   make installkernel KERNCONF=GENERIC INSTKERNNAME=testkernel
   ```

   > ⚠️ **Warning**
   >
   > I believe the pkgbase system that your FreeBSD installation is likely
   > based on does **not** like it when user-space components or kernel-space
   > components (the kernel itself or kernel modules) are built from source and
   > overwrite the ones that pkgbase has put in place and feels responsible
   > for. The INSTKERNNAME option gets around this for kernel-space components
   > by effectively adding another option for a kernel to boot instead of
   > overwriting the existing kernel. For the sake of convenience, I've ignored
   > this issue for the installation of bhyve and libvmmapi.so above. Ideally,
   > you should specify DESTDIR for the make.\*install commands and specify
   > LD_LIBRARY_PATH appropriately when running things installed to a directory
   > specified by DESTDIR.

1. Prepare a FreeBSD image that will be able to drive a PCI serial port. This
   can simply be a release image, or could be an image built from scratch.

### Testing

> ⚠️ **Warning**
>
> Ensure that vmm.ko is not loaded at boot-time! This will cause the PPT driver
> to attach to every single PCI device, thus rendering the entire PCI subsystem
> unusable by the host.

1. Load the vmm.ko kernel module:

   ```bash
   kldload vmm
   ```

1. Attach the PPT driver to the PCI device to be passed-through:

   ```bash
   devctl set driver -f pci1:26:0:0 ppt
   ```

   Use pciconf to find the right PCI selector (i.e. the string "pci1:26:0:0").
   Specifically, `pciconf -l`.

1. Put this into an executable script:

   ```bash
   #!/usr/bin/env bash

   bhyve -c 1 -m 1G -S -G w1234 \
         -s 0,hostbridge \
         -s 1,virtio-blk,./selfbuilt.img \
         -s 2,passthru,pci1:26:0:0 \
         -o console=stdio \
         -o bootrom=/usr/local/share/u-boot/u-boot-bhyve-arm64/u-boot.bin \
         vm0

   bhyvectl --destroy --vm=vm0 
   ```

   In words, the bhyve command above creates a VM with 1 virtual CPU, 1 GB of
   physical memory which is wired down (`-S`), with a PCI subsystem consisting
   of a hostbridge at 0/0/0, a virtio-backed block device at 0/1/0, and the
   passed-through device at 0/2/0. The VM is also provided an emulated serial
   port for its boot console, whose backend is the shell TTY's stdio. Finally,
   the path to the boot ROM installed with u-boot-bhyve-arm64 is specified.

   The options `-G w1234` indicates that a TCP GDB server is open at port 1234,
   with the `w` in particular indicating that a debugger needs to explicitly
   allow the guest to execute its first instruction.

   The `bhyvectl` command simply cleans up after the VM we created so that we
   can pass the same device through to VMs we might subsequently want to
   create.

1. Run the above script, and ensure it does not fail. It should simply be
   stuck.

1. On another TTY, use `kgdb /dev/null` to launch the kernel debugger without
   any symbols, and then have it attach to the running VM using
   `target remote :1234`.

   Now, enter `continue` to allow the guest to execute. However, I believe due
   to [this hack](https://reviews.freebsd.org/D46196), one needs to interrupt
   the guest, and then `continue` again in order for it to actually begin
   execution.

   Ensure the FreeBSD guest is able to successfully boot in multi-user mode. If
   your guest is an installer, then just try to boot into the live system.

   > ℹ️**Note**
   >
   > The reason we want kgdb to launch without loading any symbols is because
   > it attempts to read memory from the kernel it believes it is debugging,
   > but really, the kernel has not even been loaded into the guest's memory at
   > this point! This leads to some bewildering behavior like
   > `target remote :1234` getting stuck due to an infinite pointer chase that
   > I haven't figured out an explanation for (LLMs suggested stack unwinding).

1. Now that you are in the guest, use `pciconf -l` to locate the device that
   you passed through. Take care to also locate the right callout device in
   devfs corresponding to the passed-through device. You can use `tty` to
   identify the TTY dedicated to the boot console, and thus the corresponding
   callout port too (they use the same numbers, i.e. /dev/ttyu0 corresponds to
   /dev/cuau0\*).

   Assuming you are using a loopback for testing, executing the following
   commands should allow you to test if the guest is able to properly drive the
   serial port:

   ```bash
   $ stty -f /dev/cuauX.init raw -echo
   $ cat /dev/cuauX &
   $ cat > /dev/cuauX
   Hello World!
   Hello World!
   ```

   The duplicated "Hello World!" should have been received from the serial
   port!

## Next Steps

The immediate next steps would be:

- Add MMIO support by implementing and wiring up the `VM_MAP_PPTDEV_MMIO` and
  `VM_UNMAP_PPTDEV_MMIO` ioctls. The existing support in the AMD64 PPT driver
  (trace from `sys/amd64/vmm/vmm_dev_machdep.c`) does not seem to be
  architecture-dependant and can likely be copied and used as is.

  Testing this using a serial port will likely require modifying the FreeBSD
  UART PCI driver to prioritize using memory address space instead of I/O
  address space. See the implementation of `uart_bus_probe` in
  `sys/dev/uart/uart_core.c` (called from `uart_pci_attach` and devices which
  of I/O address space or memory address space is to be used for the device's
  registers).

- Add interrupt delivery support by completing the implementation of the
  `ppt_setup_msi` function in the ARM64 PPT driver. At a high-level, this
  should allocate MSIs from the physical device, set up a host interrupt
  handler to service the physical MSIs, and likely invoke `vgic_inject_msi`
  (from `sys/arm64/vmm/io/vgic.h`) appropriately in the handler.

  Testing this using a serial port will also likely require modifying the
  FreeBSD UART PCI driver to *not* require that precisely 1 MSI be advertised,
  as is currently being done. Care should be taken to ensure that this is not
  problematic for the device or the driver, perhaps by testing the driver
  modifications on a host system to begin with.

Then, the following more non-trivial tasks can be tackled:

- Using the existing SMMUv3 driver, proper configuration of IOMMU domains and
  bus mastering can be done, and support for direct guest DMA can be added.

- Using the recently added GICv5 driver (and a system containing at least a
  GICv4.1), support for direct virtual interrupt injection can be added.

## References

- [The BSD HyperVisor In Depth](https://people.freebsd.org/~pjd/pubs/ebsdc2012/Dexter.pdf)
  (exposition from days of yore)
- https://wiki.freebsd.org/bhyve/pci_passthru
- [freebsd-virtualization Mailing List Archives](https://lists.freebsd.org/archives/freebsd-virtualization/)
- [freebsd-arm Mailing List Archives](https://lists.freebsd.org/archives/freebsd-arm/)
- [Learn the architecture - AArch64 virtualization Guide](https://support.arm.com/documentation/102142/0100)
- [Learn the architecture - Generic Interrupt Controller v3 and v4, Overview](https://support.arm.com/documentation/198123/0302)
- [Learn the architecture - Generic Interrupt Controller v3 and v4, LPIs](https://support.arm.com/documentation/102923/0100)
  (MSI/MSI-x)
- [Learn the architecture - Generic Interrupt Controller v3 and v4, Virtualization](https://support.arm.com/documentation/107627/0102)
- [Learn the architecture - SMMU Software Guide](https://support.arm.com/documentation/109242/0100)
- [PCI Local Bus Specification 2.2](https://ics.uci.edu/~iharris/ics216/pci/PCI_22.pdf)
- [Devicetree Spec v0.4](https://docs.google.com/gview?embedded=1&url=https%3A%2F%2Fgithub.com%2Fdevicetree-org%2Fdevicetree-specification%2Freleases%2Fdownload%2Fv0.4%2Fdevicetree-specification-v0.4.pdf)
- [Serial and UART Tutorial | FreeBSD Documentation Portal](https://docs.freebsd.org/en/articles/serial-uart/)
- Ian Wagner’s “Adventures in FreeBSD Bringup on an RK3588”
  ([Part 1](https://ianwwagner.com/adventures-in-freebsd-bringup-on-an-rk3588-part-1.html),
  [Part 2](https://ianwwagner.com/adventures-in-freebsd-bringup-on-an-rk3588-part-2.html))
- [Building Customized FreeBSD Images](https://klarasystems.com/articles/building-customized-freebsd-images/)
