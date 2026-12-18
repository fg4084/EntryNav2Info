#ifndef ENTRYNAV2INFO_VMOST_INPUT_H
#define ENTRYNAV2INFO_VMOST_INPUT_H

/* Starts a detached reader for the iDrive controller's hard keys. The reader
 * observes OPTION and volume keys through read-only Get requests/filter copies;
 * it never sends anything that changes a vehicle or audio setting. */
void en2_vmost_start(void);

/* Returns 1 once after an OPTION key press has been observed. */
int en2_vmost_take_option(void);

/* Returns 1 after a centre-console / steering-wheel volume key or the audio
 * knob press has been seen. Used only to let the native iDrive volume bar show. */
int en2_vmost_take_volume_key(void);

#endif
