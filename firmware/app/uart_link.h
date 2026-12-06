#ifndef UART_LINK_H
#define UART_LINK_H

#include "app_ui.h"

void link_init(void);
void link_send_state(const room_t *r);
void link_log(const char *s);

#endif
