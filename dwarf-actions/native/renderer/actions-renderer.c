/* Dwarf Actions profile for the shared renderer. */
#define RENDERER_VERSION "0.8.1"
/* Use the gait-capable core in both modes. DF selects zero lean and real time. */
#define DRC_ACTIONS 0
#define DRC_VERSION RENDERER_VERSION
#define DRC_LUA_OPEN luaopen_dwarf_actions_renderer
#define DRC_SELFTEST_LABEL "Dwarf Actions renderer"
#define DRC_BINDING_LABEL "Dwarf Actions"
#include "../../../dwarf-render-core/native/render-core.c"
