/* Stand-in for the firmware's menu.h: only what the sound code references. */
#ifndef ELIXIR_SHIM_MENU_H
#define ELIXIR_SHIM_MENU_H
#include "Parameters.h"
extern uint8_t activeParameters[NUM_PARAMS];
#include "../harness_stubs.h"
#endif
