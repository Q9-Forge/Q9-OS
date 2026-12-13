#ifndef Q9_SOUND_H
#define Q9_SOUND_H
/* Stream settings are scalar arguments to I$SetStt. All PCM is signed LE16. */
#define Q9A_SS_SND_FORMAT 0x5346u
#define Q9A_SS_SND_MASTER 0x534du
#define Q9A_SS_SND_VOLUME 0x5356u
#define Q9A_SS_SND_CLEAR 0x5343u
#define Q9A_SS_SND_PENDING 0x5350u
#define Q9A_SS_SND_SPACE 0x5353u
/* OUTPUTS and CONNECTED return masks. OUTPUT selects a single bit, or
 * zero for automatic routing. Selection lasts until the last detach. */
#define Q9A_SS_SND_OUTPUTS 0x534fu
#define Q9A_SS_SND_CONNECTED 0x534au
#define Q9A_SS_SND_OUTPUT 0x5352u
#define Q9A_SND_HDMI 1u
#define Q9A_SND_PHONES 2u
#define Q9A_SND_SPEAKER 4u
#define Q9A_SND_LINEOUT 8u
#define Q9A_SND_FORMAT(hz, channels) ((hz) | ((channels) << 16))
#define Q9A_SND_RATE 48000u
#endif
