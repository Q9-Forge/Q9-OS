#ifndef Q9_SOUND_H
#define Q9_SOUND_H
/* Stream settings are scalar arguments to I$SetStt. All PCM is signed LE16. */
#define Q9A_SS_SND_FORMAT 0x5346u
#define Q9A_SS_SND_VOLUME 0x5356u
#define Q9A_SS_SND_CLEAR 0x5343u
#define Q9A_SS_SND_PENDING 0x5350u
#define Q9A_SS_SND_SPACE 0x5353u
#define Q9A_SND_FORMAT(hz, channels) ((hz) | ((channels) << 16))
#define Q9A_SND_RATE 48000u
#endif
