/* SPDX-License-Identifier: BSD-2-Clause */
/* Read-only C3xxx/C62x lab collector. No register write or arbitrary offset API. */
#include <sys/types.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/pciio.h>
#include <vm/vm.h>
#include <machine/vm.h>
#include <err.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

struct entry { const char *name; uint32_t offset; };
static const struct entry regs[] = {
    {"tx_config", 0x000}, {"rx_config", 0x020},
    {"tx_head", 0x0c0}, {"rx_head", 0x0e0},
    {"tx_tail", 0x100}, {"rx_tail", 0x120},
    {"int_srcsel0", 0x174}, {"int_srcsel1", 0x178},
    {"int_col_en", 0x17c}, {"int_col_ctl", 0x180},
    {"ring_srv_arb_en", 0x19c}
};

int
main(int argc, char **argv)
{
    struct pci_io pi;
    struct pci_bar_io bar;
    struct pci_bar_mmap map;
    unsigned long bus;
    char *end;
    int fd;
    uint32_t device_id;

    if (argc != 2)
        errx(1, "usage: qat_csr_readonly decimal-pci-bus (domain 0, device 0, function 0)");
    bus = strtoul(argv[1], &end, 10);
    if (*argv[1] == '\0' || *end != '\0' || bus > 255)
        errx(1, "invalid bus");
    memset(&pi, 0, sizeof(pi));
    pi.pi_sel.pc_bus = bus;
    pi.pi_width = 4;
    fd = open("/dev/pci", O_RDWR);
    if (fd < 0)
        err(1, "open /dev/pci");
    if (ioctl(fd, PCIOCREAD, &pi) < 0)
        err(1, "read PCI identification");
    device_id = pi.pi_data;
    if (device_id != 0x19e28086U && device_id != 0x37c88086U)
        errx(1, "not an allowlisted C3xxx/C62x PF");
    memset(&bar, 0, sizeof(bar));
    bar.pbi_sel = pi.pi_sel;
    bar.pbi_reg = 0x20;
    if (ioctl(fd, PCIOCGETBAR, &bar) < 0)
        err(1, "query ETR BAR");
    if (!bar.pbi_enabled || bar.pbi_length != 262144 || (bar.pbi_base & 1))
        errx(1, "unexpected or disabled ETR BAR");
    memset(&map, 0, sizeof(map));
    map.pbm_sel = pi.pi_sel;
    map.pbm_reg = 0x20;
    map.pbm_memattr = VM_MEMATTR_DEVICE;
    /* flags=0: read-only, no resource activation, no register writes. */
    if (ioctl(fd, PCIOCBARMMAP, &map) < 0)
        err(1, "read-only BAR mapping");
    close(fd);
    if (map.pbm_bar_length != bar.pbi_length || map.pbm_bar_off < 0 ||
        (size_t)map.pbm_bar_off + 0x21a0 > map.pbm_map_length)
        errx(1, "unexpected mapped BAR bounds");
    printf("{\"pci_bus\":%lu,\"pci_id\":\"%08x\",\"bar_config_offset\":32,"
        "\"access_width\":4,\"read_only_mapping\":true,\"banks\":[", bus, device_id);
    for (unsigned int banknum = 1; banknum <= 2; banknum++) {
        printf("%s{\"bank\":%u,\"registers\":{", banknum == 1 ? "" : ",", banknum);
        for (size_t i = 0; i < sizeof(regs) / sizeof(regs[0]); i++) {
            uintptr_t addr = (uintptr_t)map.pbm_map_base + map.pbm_bar_off +
                banknum * 0x1000 + regs[i].offset;
            uint32_t value = *(volatile const uint32_t *)addr;
            printf("%s\"%s\":%u", i == 0 ? "" : ",", regs[i].name, value);
        }
        printf("}}");
    }
    printf("]}\n");
    if (munmap(map.pbm_map_base, map.pbm_map_length) < 0)
        err(1, "unmap");
    return 0;
}
