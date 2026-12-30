/* NodeDOS kernel ABI — version 0 (bootstrap).
 *
 * This header is the contract between the kernel, user programs and the
 * browser host. It will grow into syscall ABI v1 after the architecture
 * review; every change must bump NODEDOS_ABI_VERSION.
 */
#ifndef NODEDOS_H
#define NODEDOS_H

#define NODEDOS_ABI_VERSION 0
#define NODEDOS_VERSION_MAJOR 0
#define NODEDOS_VERSION_MINOR 3
#define NODEDOS_VERSION_PATCH 0

/* Host imports: implemented by the browser shell (host.js).
 * The kernel must never assume more than these primitives. */
__attribute__((import_module("host"), import_name("term_write")))
void host_term_write(const char *ptr, unsigned int len);

__attribute__((import_module("host"), import_name("clock_ms")))
double host_clock_ms(void);

__attribute__((import_module("host"), import_name("reboot")))
void host_reboot(void);

__attribute__((import_module("host"), import_name("poweroff")))
void host_poweroff(void);

/* Kernel exports: called by the host. */
__attribute__((export_name("kernel_boot"))) int kernel_boot(void);
__attribute__((export_name("kernel_abi_version"))) int kernel_abi_version(void);
__attribute__((export_name("kernel_input_byte"))) void kernel_input_byte(int c);

#endif /* NODEDOS_H */
