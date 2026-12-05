/* buzzer.h - buzzer on BUZZER_PORT/BUZZER_PIN (board_pins.h), PF6 by default.
 * Driven with a square wave from TIM10 CH1, so both passive (piezo/magnetic)
 * and active buzzers make a sound.
 */
#ifndef BUZZER_H
#define BUZZER_H

void buzzer_init(void);
void buzzer_set(int on);

#endif
