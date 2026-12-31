#ifndef MATTER_NET_H
#define MATTER_NET_H

/* The Matter stack's network, over lwIP: its two UDP ports and the interface's
 * IPv6 addresses. The host tests run this same file. */

#include <stdbool.h>

/* Once lwIP's default interface is up. False if lwIP has no room. */
bool matter_net_init(void);

/* Tells the stack when the interface's IPv6 addresses have changed. */
void matter_net_poll(void);

#endif
