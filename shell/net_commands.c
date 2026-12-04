/* net_commands.c - shell commands for the network stack (net/) */
#include "shell/net_commands.h"
#include "net/net.h"
#include "net/arp.h"
#include "net/ipv4.h"
#include "net/dhcp.h"
#include "net/dns.h"
#include "drivers/e1000.h"
#include "drivers/keyboard.h"
#include "drivers/vga.h"
#include "kernel/task.h"
#include "lib/kprintf.h"
#include "lib/string.h"

static int need_net(void) {
    if (net_up()) return 1;
    kprintf("No network card (QEMU: -netdev user,id=net0 -device e1000,netdev=net0).\n");
    return 0;
}

static void show_ip(const char *label, uint32_t ip) {
    char s[16];
    net_format_ip(ip, s);
    kprintf("  %-9s %s\n", label, ip ? s : "-");
}

/* ifconfig                         show the settings
 * ifconfig <ip> <netmask> <gateway>  set them by hand */
void cmd_ifconfig(int argc, char **argv) {
    if (!need_net()) return;
    if (argc == 4) {
        uint32_t ip, mask, gw;
        if (!net_parse_ip(argv[1], &ip) || !net_parse_ip(argv[2], &mask) || !net_parse_ip(argv[3], &gw)) {
            kprintf("Usage: ifconfig [<ip> <netmask> <gateway>]\n");
            return;
        }
        net_cfg.ip = ip; net_cfg.netmask = mask; net_cfg.gateway = gw;
    }
    char mac[18];
    net_format_mac(net_cfg.mac, mac);
    uint32_t rx, tx;
    e1000_stats(&rx, &tx);
    kprintf("eth0: Intel e1000, MAC %s\n", mac);
    show_ip("address", net_cfg.ip);
    show_ip("netmask", net_cfg.netmask);
    show_ip("gateway", net_cfg.gateway);
    show_ip("dns", net_cfg.dns);
    kprintf("  packets   %u received, %u sent\n", rx, tx);
}

void cmd_dhcp(int argc, char **argv) {
    (void)argc; (void)argv;
    if (!need_net()) return;
    kprintf("Asking the DHCP server...\n");
    if (dhcp_configure(6000) < 0) { kprintf("No answer from a DHCP server.\n"); return; }
    cmd_ifconfig(1, argv);
}

/* ping <host> [count] */
void cmd_ping(int argc, char **argv) {
    if (argc < 2) { kprintf("Usage: ping <address or name> [count]\n"); return; }
    if (!need_net()) return;
    uint32_t ip;
    if (dns_resolve(argv[1], &ip) < 0) { kprintf("ping: cannot find '%s'\n", argv[1]); return; }
    int count = argc > 2 ? atoi(argv[2]) : 4;
    if (count < 1 || count > 100) count = 4;
    char s[16];
    net_format_ip(ip, s);
    kprintf("PING %s (%s): 32 bytes of data. Ctrl+C stops.\n", argv[1], s);
    int received = 0, sent = 0;
    for (int seq = 1; seq <= count; seq++) {
        uint32_t rtt;
        uint8_t ttl;
        sent++;
        int r = icmp_ping(ip, (uint16_t)seq, 2000, &rtt, &ttl);
        if (r == 0) {
            received++;
            kprintf("  reply from %s: seq=%d ttl=%u time%s%u ms\n", s, seq, ttl, rtt ? "=" : "<", rtt ? rtt : 10);
        } else if (r == -1) kprintf("  seq=%d: no reply (timeout)\n", seq);
        else { kprintf("  %s is unreachable (no route or no ARP answer)\n", s); break; }
        for (int t = 0; t < 50 && seq < count; t++) {           /* wait 1 s, watch for Ctrl+C */
            int c = kbd_poll();
            if (c == KEY_CTRL_C) { seq = count; break; }
            task_sleep_ms(20);
        }
    }
    kprintf("%d sent, %d received, %d%% lost\n", sent, received, sent ? (sent - received) * 100 / sent : 0);
}

void cmd_host(int argc, char **argv) {
    if (argc != 2) { kprintf("Usage: host <name>   (e.g. host example.com)\n"); return; }
    if (!need_net()) return;
    if (!net_cfg.dns) { kprintf("No DNS server (run dhcp first).\n"); return; }
    uint32_t ip;
    if (dns_resolve(argv[1], &ip) < 0) { kprintf("%s: not found (or no answer)\n", argv[1]); return; }
    char s[16];
    net_format_ip(ip, s);
    kprintf("%s has address %s\n", argv[1], s);
}

void cmd_arp(int argc, char **argv) {
    (void)argc; (void)argv;
    if (!need_net()) return;
    arp_print();
}
