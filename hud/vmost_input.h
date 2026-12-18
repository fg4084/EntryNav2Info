#ifndef ENTRYNAV2INFO_VMOST_INPUT_H
#define ENTRYNAV2INFO_VMOST_INPUT_H

/* Starts a detached reader for the iDrive controller's hard keys. The reader
 * only observes the OPTION key; it never sends anything to the controller. */
void en2_vmost_start(void);

/* Returns 1 once after an OPTION key press has been observed. */
int en2_vmost_take_option(void);

#endif
