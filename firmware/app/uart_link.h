/* uart_link.h - USART1 link to the ESP32-S3 actuator board (115200 8N1)
 *
 *   STM32 PB6 (USART1_TX, AF7)  ->  ESP32-S3 GPIO18 (RX)
 *   STM32 PB7 (USART1_RX, AF7)  <-  ESP32-S3 GPIO17 (TX)  (optional, unused)
 *   GND                         ---  GND
 *
 * 3.3 V logic: take the J13/J14 jumper caps OFF and wire to the PB6/PB7 header
 * pins.  Never wire the ESP32 to the UART1/3/4 D-sub (RS-232 levels).
 *
 * Lines sent (ASCII, end with \r\n):
 *   $S,<fan 0-3>,<dir 0=CW 1=CCW>,<light>,<curtain>,<motor>,<emergency>*<XX>
 *        state frame, on every change and every LINK_HEARTBEAT_MS.
 *        XX = XOR of all characters between '$' and '*', two hex digits.
 *   #...  log text (detections, levels).  The ESP32 ignores these; open the
 *        ESP32's USB serial monitor or tap PB6 to read them.
 */
#ifndef UART_LINK_H
#define UART_LINK_H

#include "app_ui.h"

void link_init(void);
void link_send_state(const room_t *r);
void link_log(const char *s);              /* sends "#" + s + "\r\n" */

#endif
