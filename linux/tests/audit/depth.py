"""Compare the default Linux parser with explicit depth limits."""
import ctypes as c
import ctypes.util
import pathlib
import sys

lib = c.CDLL(ctypes.util.find_library("json-c"))
p, s, i = c.c_void_p, c.c_char_p, c.c_int
def bind(name, result, *args):
    f = getattr(lib, name)
    f.argtypes, f.restype = args, result
    return f

data = pathlib.Path(sys.argv[1]).read_bytes()
default = bind('json_tokener_parse',p,s)(data)
print("default",bool(default))
release = bind('json_object_put',i,p)
if default:
    release(default)
for limit in (32,64):
    tok = bind('json_tokener_new_ex',p,i)(limit)
    obj = bind('json_tokener_parse_ex',p,p,s,i)(tok,data,len(data))
    error = bind('json_tokener_get_error',i,p)(tok)
    print(limit,bind('json_tokener_error_desc',s,i)(error).decode())
    if obj:
        release(obj)
    bind('json_tokener_free',None,p)(tok)
