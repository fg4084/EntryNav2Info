#ifndef ENTRYNAV2INFO_VMOST_INPUT_H
#define ENTRYNAV2INFO_VMOST_INPUT_H

typedef struct En2Volume {
    int value;
    int min;
    int max;
} En2Volume;

/* Starts a detached reader for the iDrive controller's hard keys and the
 * AudioMaster volume status. It only sends read-only Get requests. */
void en2_vmost_start(void);

/* Returns 1 once after an OPTION key press has been observed. */
int en2_vmost_take_option(void);

/* Returns 1 when a new front-screen volume level has been reported. */
int en2_vmost_take_volume(En2Volume* out);

#endif
