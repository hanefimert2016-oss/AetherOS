"""Falco: borrow immutable parser source spans; retain exact Function#toString.
Only the host registers memory whose lifetime extends until JS_FreeRuntime.
The input is read-only in the native worker. Unregistered eval/Function code
continues to own copies. This patch targets the pinned QuickJS-ng revision.
"""
from pathlib import Path
import sys

root = Path(sys.argv[1])
c = root / 'quickjs.c'
s = c.read_text()
if 'void JS_FalcoRegisterSource(' in s:
    raise SystemExit(0)

def rep(a, b, count=1):
    global s
    if s.count(a) != count:
        raise RuntimeError('Unexpected QuickJS source anchor: ' + a[:100])
    s = s.replace(a, b)

rep('    size_t malloc_gc_threshold;', '''    size_t malloc_gc_threshold;
    struct { uintptr_t start; size_t size; } falco_source_ranges[3];
    unsigned falco_source_count;''')
rep('    /* XXX: 5 bits available */', '''    uint8_t source_borrowed : 1;
    /* XXX: 4 bits available */''')
rep('    char *source;  /* raw source, utf-8 encoded */\n    int source_len;', '''    char *source;  /* raw source, utf-8 encoded */
    int source_len;
    bool source_borrowed;''')
rep('void JS_SetMemoryLimit(JSRuntime *rt, size_t limit)', '''/* Registered buffers must outlive the runtime and must not be modified. */
void JS_FalcoRegisterSource(JSRuntime *rt, const char *data, size_t size)
{
    if (!data || !size || rt->falco_source_count >= 3)
        return;
    unsigned i = rt->falco_source_count++;
    rt->falco_source_ranges[i].start = (uintptr_t)data;
    rt->falco_source_ranges[i].size = size;
}

static char *falco_function_source(JSContext *ctx, const char *p, size_t n, bool *borrowed)
{
    JSRuntime *rt = ctx->rt;
    uintptr_t v = (uintptr_t)p;
    *borrowed = false;
#ifndef ENABLE_DUMPS
    for (unsigned i = 0; i < rt->falco_source_count; i++) {
        uintptr_t start = rt->falco_source_ranges[i].start;
        size_t size = rt->falco_source_ranges[i].size;
        if (v >= start && v - start <= size && n <= size - (v - start)) {
            *borrowed = true;
            return (char *)p;
        }
    }
#endif
    return js_strndup(ctx, p, n);
}

void JS_SetMemoryLimit(JSRuntime *rt, size_t limit)''')
rep('    js_free(ctx, ctor_fd->source);','    if (!ctor_fd->source_borrowed) js_free(ctx, ctor_fd->source);')
rep('ctor_fd->source = js_strndup(ctx, (const char *)class_start_ptr, ctor_fd->source_len);','ctor_fd->source = falco_function_source(ctx, (const char *)class_start_ptr, ctor_fd->source_len, &ctor_fd->source_borrowed);')
rep('    js_free(ctx, fd->source);','    if (!fd->source_borrowed) js_free(ctx, fd->source);')
rep('    b->source_len = fd->source_len;','    b->source_len = fd->source_len;\n    b->source_borrowed = fd->source_borrowed;')
rep('    js_free_rt(rt, b->source);','    if (!b->source_borrowed) js_free_rt(rt, b->source);')
rep('fd->source = js_strndup(ctx, (const char *)ptr, fd->source_len);','fd->source = falco_function_source(ctx, (const char *)ptr, fd->source_len, &fd->source_borrowed);',2)
rep('    js_func_size += b->source_len + 1;','    if (!b->source_borrowed) js_func_size += b->source_len + 1;')
c.write_text(s)
