/* The sound manager owns the streams. IOMan owns path references and module lifetimes. */
static Q9IOMAN_Status sound_open(void *ctx, const char *name, Q9IOMAN_u16 mode, Q9IOMAN_u16 *path)
{
    struct state *s = ctx;
    if (s->creating || mode != 2 || s->opening_mode != 2)
        return Q9IOMAN_E_WRONG_MODE;
    unsigned group=s->caller?s->caller->terminal:0;
    struct audio_open request = {name, group, group ? s->consoles[group-1].gain : 100};
    int n = q9a_driver_call(&s->sound, AUDIO_OPEN, (uintptr_t)&request, sizeof request);
    if (n >= 0)
        *path = n;
    return status(s, n);
}
static Q9IOMAN_Status sound_close(void *ctx, Q9IOMAN_u16 path)
{
    struct state *s = ctx;
    return status(s, q9a_driver_call(&s->sound, AUDIO_CLOSE, path, 0));
}
static Q9IOMAN_Status sound_operate(void *ctx, Q9IOMAN_u16 path, Q9IOMAN_Operation op,
                                    Q9IOMAN_u32 count, Q9IOMAN_u32 arg1, Q9IOMAN_u32 arg2,
                                    Q9IOMAN_Result *result)
{
    struct state *s = ctx;
    (void)arg2;
    int n;
    if (op == Q9IOMAN_OP_WRITE) {
        struct q9a_output_span data = {s->buffer, count};
        n = q9a_driver_call(&s->sound, Q9D_WRITE, path, (uintptr_t)&data);
    } else if (op == Q9IOMAN_OP_GET_STATUS || op == Q9IOMAN_OP_SET_STATUS) {
        struct audio_param p = {count, arg1};
        n = q9a_driver_call(&s->sound, op == Q9IOMAN_OP_GET_STATUS ? AUDIO_GET : AUDIO_SET, path,
                            (uintptr_t)&p);
    } else
        return status(s, -208);
    if (n >= 0)
        result->value = result->transferred = (uint32_t)n;
    return status(s, n);
}
static int sound_attach(struct state *s, const char *name, const struct q9a_module_view *v)
{
    const uint8_t *c = v->image + v->entry;
    char manager[32], mixer[32], sink[32];
    if (s->sound.entry || v->size < 164 || v->name >= v->size - 4 || q9a_read16(c + 14) != 4 ||
        q9a_read16(c + 24) != 2 || q9a_read32(c + 40) != 1 || q9a_read32(c + 44) != 72 ||
        !q9a_desc_name(manager, v->image, q9a_read32(c + 16), v->entry + 72, v->name) ||
        !q9a_desc_name(sink, v->image, q9a_read32(c + 20), v->entry + 72, v->name) ||
        !q9a_desc_name(mixer, v->image, q9a_read32(c + 48), v->entry + 72, v->name))
        return -205;
    struct q9a_driver_instance fm;
    struct audio_links links;
    int n = native_module(s, manager, 13, 0, 0, 0, &fm);
    if (!n)
        n = native_module(s, mixer, 14, 0, 1, 0, &links.mixer);
    if (!n)
        n = native_module(s, sink, 14, 0, 1, 0, &links.sink);
    if (n)
        return n;
    if (q9a_driver_call(&fm, Q9D_START, (uintptr_t)&links, sizeof links))
        return -205;
    for (unsigned i = 0; (s->sound_name[i] = name[i]); i++) {
    }
    s->sound_backend.open = sound_open;
    s->sound_backend.operate = sound_operate;
    s->sound_backend.close = sound_close;
    if (q9ioman_register_backend(&s->manager, s->sound_name, &s->sound_backend, s))
        return -207;
    s->sound = fm;
    return 0;
}
