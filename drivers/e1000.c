/* e1000.c - driver for the Intel 82540EM network card ("e1000").
 *
 * The card is found on the PCI bus (8086:100E). Its registers are memory
 * (BAR 0), which we map into the kernel's MMIO window. Packets move by
 * DMA through two rings of "descriptors" in RAM:
 *
 *   receive ring:  we give the card empty 2 KB buffers. When a frame
 *                  arrives, the card copies it into the next buffer, sets
 *                  the descriptor's DD ("descriptor done") bit and raises
 *                  an interrupt. We take the frame and give the buffer back
 *                  by moving the tail register (RDT) past it.
 *   transmit ring: we copy a frame into the next buffer, fill in its
 *                  descriptor and move the tail (TDT); the card sends it
 *                  and sets DD when that slot may be used again.
 *
 * The card only sees PHYSICAL addresses: rings and buffers come straight
 * from the page frame allocator (physically contiguous), and the CPU
 * reaches them through P2V().
 */
#include "drivers/e1000.h"
#include "drivers/pci.h"
#include "arch/paging.h"
#include "arch/irq.h"
#include "mm/pmm.h"
#include "kernel/sync.h"
#include "lib/string.h"
#include "lib/kprintf.h"

/* registers (byte offsets in BAR 0) */
#define REG_CTRL   0x0000
#define REG_STATUS 0x0008
#define REG_EERD   0x0014       /* EEPROM read */
#define REG_ICR    0x00C0       /* interrupt cause (reading clears it) */
#define REG_IMS    0x00D0       /* interrupt mask set */
#define REG_IMC    0x00D8       /* interrupt mask clear */
#define REG_RCTL   0x0100
#define REG_TCTL   0x0400
#define REG_TIPG   0x0410
#define REG_RDBAL  0x2800
#define REG_RDBAH  0x2804
#define REG_RDLEN  0x2808
#define REG_RDH    0x2810
#define REG_RDT    0x2818
#define REG_TDBAL  0x3800
#define REG_TDBAH  0x3804
#define REG_TDLEN  0x3808
#define REG_TDH    0x3810
#define REG_TDT    0x3818
#define REG_MTA    0x5200       /* multicast table, 128 entries */
#define REG_RAL    0x5400       /* receive address (our MAC) */
#define REG_RAH    0x5404

#define CTRL_ASDE  (1u << 5)    /* auto speed detection */
#define CTRL_SLU   (1u << 6)    /* set link up */
#define CTRL_RST   (1u << 26)
#define RCTL_EN    (1u << 1)
#define RCTL_BAM   (1u << 15)   /* accept broadcast frames */
#define RCTL_SECRC (1u << 26)   /* strip the CRC */
#define TCTL_EN    (1u << 1)
#define TCTL_PSP   (1u << 3)    /* pad short packets */
#define INT_LSC    (1u << 2)    /* link status changed */
#define INT_RXDMT0 (1u << 4)    /* receive ring almost empty */
#define INT_RXO    (1u << 6)    /* receiver overrun */
#define INT_RXT0   (1u << 7)    /* frame received */

#define DESC_DD    0x01         /* status: descriptor done */
#define DESC_EOP   0x02         /* status: end of packet */
#define CMD_EOP    0x01
#define CMD_IFCS   0x02         /* insert the CRC */
#define CMD_RS     0x08         /* report status (set DD when sent) */

#define RX_COUNT   32
#define TX_COUNT   8
#define BUF_SIZE   2048

struct rx_desc { uint64_t addr; uint16_t length, checksum; uint8_t status, errors; uint16_t special; } __attribute__((packed));
struct tx_desc { uint64_t addr; uint16_t length; uint8_t cso, cmd, status, css; uint16_t special; } __attribute__((packed));

static volatile uint8_t *regs;
static struct rx_desc *rx_ring;
static struct tx_desc *tx_ring;
static uint32_t rx_buf_phys, tx_buf_phys;
static uint32_t rx_next, tx_next;
static uint8_t mac[6];
static int present;
static uint32_t rx_count, tx_count;
static void (*rx_callback)(void);
static struct mutex tx_lock = MUTEX_INIT("e1000 tx");

static uint32_t rd(uint32_t reg)             { return *(volatile uint32_t *)(regs + reg); }
static void     wr(uint32_t reg, uint32_t v) { *(volatile uint32_t *)(regs + reg) = v; }

static void e1000_irq(struct registers *r) {
    (void)r;
    uint32_t cause = rd(REG_ICR);                /* reading acknowledges it */
    if ((cause & (INT_RXT0 | INT_RXO | INT_RXDMT0)) && rx_callback) rx_callback();
}

/* Physically contiguous memory for the card, zeroed. Returns the physical address. */
static uint32_t dma_alloc(uint32_t bytes) {
    uint32_t frames = (bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    uint32_t phys = pmm_alloc_frames(frames);
    if (phys) memset(P2V(phys), 0, frames * PAGE_SIZE);
    return phys;
}

static void read_mac(void) {
    uint32_t lo = rd(REG_RAL), hi = rd(REG_RAH);
    if (lo) {                                    /* QEMU (and the BIOS) fill RAL/RAH */
        for (int i = 0; i < 4; i++) mac[i] = (uint8_t)(lo >> (8 * i));
        mac[4] = (uint8_t)hi; mac[5] = (uint8_t)(hi >> 8);
        return;
    }
    for (uint32_t i = 0; i < 3; i++) {           /* else ask the EEPROM, one word at a time */
        wr(REG_EERD, (i << 8) | 1);
        uint32_t v;
        int tries = 100000;
        while (!((v = rd(REG_EERD)) & (1 << 4)) && --tries) { }
        mac[i * 2] = (uint8_t)(v >> 16);
        mac[i * 2 + 1] = (uint8_t)(v >> 24);
    }
}

int e1000_init(void) {
    struct pci_device d;
    if (!pci_find(0x8086, 0x100E, &d)) return 0;
    pci_enable_bus_master(&d);
    regs = paging_map_mmio(pci_bar(&d, 0), 128 * 1024);
    if (!regs) return 0;

    wr(REG_IMC, 0xFFFFFFFF);                     /* no interrupts while we set up */
    wr(REG_CTRL, rd(REG_CTRL) | CTRL_RST);       /* reset the card */
    for (volatile int i = 0; i < 100000; i++) { }
    wr(REG_IMC, 0xFFFFFFFF);
    wr(REG_CTRL, (rd(REG_CTRL) | CTRL_SLU | CTRL_ASDE) & ~CTRL_RST);
    read_mac();
    wr(REG_RAL, (uint32_t)mac[0] | mac[1] << 8 | mac[2] << 16 | (uint32_t)mac[3] << 24);
    wr(REG_RAH, (uint32_t)mac[4] | mac[5] << 8 | (1u << 31));   /* bit 31: address valid */
    for (int i = 0; i < 128; i++) wr(REG_MTA + 4 * i, 0);

    /* receive ring + buffers */
    uint32_t rx_ring_phys = dma_alloc(RX_COUNT * sizeof(struct rx_desc));
    rx_buf_phys = dma_alloc(RX_COUNT * BUF_SIZE);
    uint32_t tx_ring_phys = dma_alloc(TX_COUNT * sizeof(struct tx_desc));
    tx_buf_phys = dma_alloc(TX_COUNT * BUF_SIZE);
    if (!rx_ring_phys || !rx_buf_phys || !tx_ring_phys || !tx_buf_phys) return 0;
    rx_ring = P2V(rx_ring_phys);
    tx_ring = P2V(tx_ring_phys);
    for (int i = 0; i < RX_COUNT; i++) rx_ring[i].addr = rx_buf_phys + (uint32_t)i * BUF_SIZE;
    wr(REG_RDBAL, rx_ring_phys);
    wr(REG_RDBAH, 0);
    wr(REG_RDLEN, RX_COUNT * sizeof(struct rx_desc));
    wr(REG_RDH, 0);
    wr(REG_RDT, RX_COUNT - 1);                   /* all buffers but one belong to the card */
    wr(REG_RCTL, RCTL_EN | RCTL_BAM | RCTL_SECRC);   /* buffer size 2048 = BSIZE 00 */

    /* transmit ring */
    for (int i = 0; i < TX_COUNT; i++) {
        tx_ring[i].addr = tx_buf_phys + (uint32_t)i * BUF_SIZE;
        tx_ring[i].status = DESC_DD;             /* free */
    }
    wr(REG_TDBAL, tx_ring_phys);
    wr(REG_TDBAH, 0);
    wr(REG_TDLEN, TX_COUNT * sizeof(struct tx_desc));
    wr(REG_TDH, 0);
    wr(REG_TDT, 0);
    wr(REG_TIPG, 0x0060200A);                    /* standard inter-packet gaps */
    wr(REG_TCTL, TCTL_EN | TCTL_PSP | (0x0F << 4) | (0x40 << 12));   /* collision settings */

    /* interrupts: the PCI "interrupt line" tells which IRQ the card uses */
    uint8_t irq = (uint8_t)pci_read(d.bus, d.slot, d.func, 0x3C);
    if (irq < 16) irq_install_handler(irq, e1000_irq);
    rd(REG_ICR);
    wr(REG_IMS, INT_RXT0 | INT_RXO | INT_RXDMT0 | INT_LSC);
    present = 1;
    return 1;
}

int e1000_present(void) { return present; }
const uint8_t *e1000_mac(void) { return mac; }
void e1000_set_rx_callback(void (*fn)(void)) { rx_callback = fn; }
void e1000_stats(uint32_t *rx, uint32_t *tx) { *rx = rx_count; *tx = tx_count; }

int e1000_send(const void *frame, uint32_t len) {
    if (!present || len > ETH_FRAME_MAX) return -1;
    mutex_lock(&tx_lock);
    struct tx_desc *d = &tx_ring[tx_next];
    for (int tries = 0; !(d->status & DESC_DD); tries++) {     /* slot still being sent */
        if (tries > 1000000) { mutex_unlock(&tx_lock); return -1; }
    }
    memcpy(P2V(tx_buf_phys + tx_next * BUF_SIZE), frame, len);
    d->length = (uint16_t)len;
    d->cmd = CMD_EOP | CMD_IFCS | CMD_RS;
    d->status = 0;
    tx_next = (tx_next + 1) % TX_COUNT;
    wr(REG_TDT, tx_next);                        /* "send up to here" */
    tx_count++;
    mutex_unlock(&tx_lock);
    return 0;
}

/* Only the network task calls this, so no lock is needed */
int e1000_receive(void *buf, uint32_t max) {
    if (!present) return 0;
    struct rx_desc *d = &rx_ring[rx_next];
    if (!(d->status & DESC_DD)) return 0;
    uint32_t len = d->length;
    int ok = (d->status & DESC_EOP) && len <= max;   /* we never get frames spread over buffers */
    if (ok) memcpy(buf, P2V(rx_buf_phys + rx_next * BUF_SIZE), len);
    d->status = 0;
    wr(REG_RDT, rx_next);                        /* give this buffer back to the card */
    rx_next = (rx_next + 1) % RX_COUNT;
    if (ok) rx_count++;
    return ok ? (int)len : -1;
}
