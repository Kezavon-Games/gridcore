/* See gs_dump.h. */
#include "gs_dump.h"

#include <stdlib.h>
#include <string.h>

#include "gs_internal.h"
#include "lauxlib.h"

static const char *const DUMP[] = {
    "local out = {}\n"
    "for k, v in pairs(rawget(_G, 'Location') or {}) do\n"
    "  local ok, x, y = pcall(function() return v.x, v.y end)\n"
    "  if type(k) == 'string' and ok and type(x) == 'number' and type(y) == 'number' then\n"
    "    out[#out + 1] = 'LOC ' .. k .. ' ' .. x .. ' ' .. y .. '\\n'\n"
    "  end\n"
    "end\n"
    "table.sort(out)\n"
    "return table.concat(out), #out\n",

    "local out = {}\n"
    "local function num(v, f) local ok, x = pcall(function() return v[f] end)\n"
    "  if ok and type(x) == 'number' then return x end\n"
    "  if ok and type(x) == 'boolean' then return x and 1 or 0 end\n"
    "  return -1 end\n"
    "for k, v in pairs(rawget(_G, 'ANIMS') or {}) do\n"
    "  local ok, img = pcall(function() return v.Image end)\n"
    "  if type(k) == 'string' and ok and type(img) == 'string' and not img:find('%s') then\n"
    "    out[#out + 1] = table.concat({ 'ANIM', k, img, num(v, 'PosX'), num(v, 'PosY'), num(v, 'NumFrames'),\n"
    "      num(v, 'Height'), num(v, 'Time'), num(v, 'Loop') }, ' ') .. '\\n'\n"
    "  end\n"
    "end\n"
    "table.sort(out)\n"
    "return table.concat(out), #out\n",

    "local out, A = {}, rawget(_G, 'ANIMS') or {}\n"
    "for k, v in pairs(_G) do\n"
    "  if type(k) == 'string' and type(v) == 'table' then\n"
    "    local ok, img, hp, off = pcall(function() return v.Image, v.Health, v.ImageOffset end)\n"
    "    if ok and type(img) == 'string' and type(hp) == 'number' and rawget(A, img) then\n"
    "      out[#out + 1] = 'PAWN ' .. k .. ' ' .. img .. ' ' .. (type(off) == 'number' and off or 0) .. '\\n'\n"
    "    end\n"
    "  end\n"
    "end\n"
    "table.sort(out)\n"
    "return table.concat(out), #out\n",
};

char *gs_dump(GsScript *gs, int what, int *count)
{
    lua_State *L = gs_lua(gs);
    int top = lua_gettop(L);
    char *out = NULL;
    size_t n = 0;
    if (luaL_dostring(L, DUMP[what]) == 0 && lua_tostring(L, -2)) {
        const char *t = lua_tolstring(L, -2, &n);
        if (count)
            *count = (int)lua_tointeger(L, -1);
        out = malloc(n + 1);
        if (out)
            memcpy(out, t, n + 1);
    }
    lua_settop(L, top);
    return out;
}
