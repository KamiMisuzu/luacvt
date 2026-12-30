#include "lcrt.h"

/* Default host hook. Link a replacement lcrt_host_init to bind embedding APIs. */
void lcrt_host_init(LcrtState* S) {
    (void)S;
}
