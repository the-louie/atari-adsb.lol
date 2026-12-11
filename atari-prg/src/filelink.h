/* A test feed through two files next to the program, for emulators whose
 * serial port cannot reach the ESP32 simulator (Hatari for Windows cannot
 * open a COM port). esp32sim.py --file-in ESP32.IN --file-out ESP32.OUT
 * appends frames to ESP32.IN and follows ESP32.OUT. The program uses it
 * when ESP32.IN exists at start; real hardware never has that file. */
#ifndef FILELINK_H
#define FILELINK_H

int filelink_present(void);                    /* ESP32.IN exists */
int filelink_open(void);                       /* 0 ok */
int filelink_read(unsigned char *buf, int max);
void filelink_write(const unsigned char *buf, int n);
void filelink_close(void);

#endif
