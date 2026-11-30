/* Dwarf Walking profile for the shared renderer. */
#define BRIDGE_VERSION "0.2.10"
#define DRC_ACTIONS 0
#define DRC_VERSION BRIDGE_VERSION
#define DRC_LUA_OPEN luaopen_dwarf_step_native
#define DRC_SELFTEST_LABEL "dwarf-step-native"
#define DRC_BINDING_LABEL "dwarf-step"
#include "../../dwarf-render-core/native/render-core.c"
