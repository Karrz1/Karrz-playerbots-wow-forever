# Load Polestar's compiled guide Lua files in a sandboxed Lua runtime and dump the registered guides to JSON.
import sys, json, glob, os
from lupa import LuaRuntime
root = sys.argv[1]; out = sys.argv[2]
lua = LuaRuntime(unpack_returned_tuples=True)
lua.execute('''
guides = {}
local mt = {__index = function(t, k) return function(...) return nil end end}
Polestar = setmetatable({}, mt)
function Polestar.RegisterGuide(g, ...) guides[#guides+1] = g end
function Polestar.RegisterMapFrames(...) end
''')
files = sorted(glob.glob(os.path.join(root, 'Polestar_Guides*', 'Guides.lua')))
for f in files:
    src = open(f, encoding='utf-8').read()
    lua.execute(src)
    # each guide is registered inside a local register(); compiled files call it directly or via a hook
G = lua.globals().guides
def conv(o):
    if lupa_type(o) == 'table':
        keys = list(o.keys())
        if keys and all(isinstance(k, int) for k in keys) and sorted(keys) == list(range(1, len(keys) + 1)):
            return [conv(o[k]) for k in sorted(keys)]
        return {str(k): conv(v) for k, v in o.items()}
    return o
from lupa import lua_type as lupa_type
res = [conv(G[i]) for i in range(1, len(G) + 1)]
json.dump(res, open(out, 'w'), ensure_ascii=False)
print(len(files), 'files,', len(res), 'guides')
