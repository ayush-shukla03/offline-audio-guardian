/* selftest.h - on-board golden-vector test (no microphone needed).
 * A: the network on each golden int8 input (from Data2_Tables), compared with
 *    the expected int8 output (+-1) and label.
 * B: if Data3_Clip is flashed, the full MFCC front end on that golden WAV,
 *    compared with its golden int8 input, then the network.
 */
#ifndef SELFTEST_H
#define SELFTEST_H

int selftest_run(void);          /* draws on the LCD, returns 1 if all passed */

#endif
