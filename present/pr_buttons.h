/* gridcore present: the device buttons. The platform
 * maps keys to these (platform/gp.h); the UI code reads only these. */
#ifndef PR_BUTTONS_H
#define PR_BUTTONS_H

enum {
    GP_UP, GP_DOWN, GP_LEFT, GP_RIGHT, GP_A, GP_B, GP_X, GP_Y,
    GP_L1, GP_R1, GP_L2, GP_R2, GP_SELECT, GP_START, GP_MENU,
    GP_BUTTON_COUNT
};

#endif
