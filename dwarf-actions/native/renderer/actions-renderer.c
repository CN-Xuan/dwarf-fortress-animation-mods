/* Dwarf Actions profile for the shared renderer. */
#define RENDERER_VERSION "0.6.4"
#define DRC_ACTIONS 1
#define DRC_VERSION RENDERER_VERSION
#define DRC_LUA_OPEN luaopen_dwarf_actions_renderer
#define DRC_SELFTEST_LABEL "Dwarf Actions renderer"
#define DRC_BINDING_LABEL "Dwarf Actions"
#include "../../../dwarf-render-core/native/render-core.c"
