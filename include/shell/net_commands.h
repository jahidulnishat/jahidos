/* net_commands.h - shell commands for the network: ifconfig dhcp ping host arp */
#ifndef SHELL_NET_COMMANDS_H
#define SHELL_NET_COMMANDS_H

void cmd_ifconfig(int argc, char **argv);
void cmd_dhcp(int argc, char **argv);
void cmd_ping(int argc, char **argv);
void cmd_host(int argc, char **argv);
void cmd_arp(int argc, char **argv);

#endif
