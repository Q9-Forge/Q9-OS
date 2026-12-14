#pragma once
#include <stdint.h>
#include "../../../driver/video/winman/window.h"
int zero_video_start(void);
unsigned zero_video_focus(void);
void zero_video_reset_input(void);
int zero_video_input(int c);
void zero_video_status(void);
void zero_video_put(unsigned char c);
void zero_video_poll(uint32_t now);
int zero_video_command(char *line);
void zero_serial_put(unsigned char c);
void zero_usb_poll(void);
